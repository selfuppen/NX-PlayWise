#include "connection_pool.h"

#include <stdlib.h>
#include <string.h>

#define RESULT_WAIT_NS INT64_C(750000000)
#define RESULT_POLL_NS INT64_C(100000000)

static int64_t after(int64_t now, int64_t delay)
{
    return now > INT64_MAX - delay ? INT64_MAX : now + delay;
}

void ptc_net_pool_init(PtcNetConnectionPool *pool, PtcNetApi *api, const PtcNetPageOps *pages, void *page_ctx)
{
    memset(pool, 0, sizeof(*pool));
    pool->api = api;
    pool->pages = pages;
    pool->page_ctx = page_ctx;
}

int ptc_net_pool_accept(PtcNetConnectionPool *pool, int64_t now_ns)
{
    unsigned i;
    for (i = 0; i < PTC_NET_MAX_CONNECTIONS; ++i) {
        PtcNetConnection *conn = &pool->slots[i];
        if (conn->phase != PTC_NET_CONNECTION_FREE) continue;
        ptc_net_http_init(&conn->parser);
        conn->heap_body = NULL;
        conn->request_id[0] = '\0';
        conn->request_type = PTC_REQUEST_UNKNOWN;
        conn->response_kind = PTC_NET_JSON;
        conn->phase = PTC_NET_CONNECTION_READ;
        conn->deadline_ns = after(now_ns, PTC_NET_CONNECTION_TIMEOUT_NS);
        return (int)i;
    }
    return -1;
}

void ptc_net_pool_close(PtcNetConnectionPool *pool, unsigned slot)
{
    PtcNetConnection *conn = &pool->slots[slot];
    if (conn->stream) pool->pages->close(pool->page_ctx, conn->stream);
    conn->stream = NULL;
    free(conn->heap_body);
    conn->heap_body = NULL;
    conn->phase = PTC_NET_CONNECTION_FREE;
}

static void begin_output(PtcNetConnectionPool *pool, unsigned slot, PtcNetResponse *r, int64_t now_ns)
{
    PtcNetConnection *conn = &pool->slots[slot];
    uint64_t length = 0;
    if (r->kind == PTC_NET_STATIC_PAGE) {
        if (pool->pages) conn->stream = pool->pages->open(pool->page_ctx, &length);
        if (!conn->stream) ptc_net_response_error(r, 503, PTC_ERR_STORAGE_READ_FAILED);
    }
    if (r->kind == PTC_NET_JSON) {
        size_t json_len = strlen(r->body);
        length = json_len;
        if (!r->head_only && json_len > 0) {
            if (json_len <= sizeof(conn->inline_body)) {
                memcpy(conn->inline_body, r->body, json_len);
            } else {
                conn->heap_body = (char *)malloc(json_len);
                if (!conn->heap_body) {
                    ptc_net_response_error(r, 503, PTC_ERR_STORAGE_READ_FAILED);
                    json_len = strlen(r->body);
                    length = json_len;
                    memcpy(conn->inline_body, r->body, json_len);
                } else {
                    memcpy(conn->heap_body, r->body, json_len);
                }
            }
        }
    }
    conn->response_kind = r->kind;
    conn->header_length = ptc_net_response_headers(r, length, conn->header, sizeof(conn->header));
    if (!conn->header_length) {
        ptc_net_pool_close(pool, slot);
        return;
    }
    conn->header_sent = 0;
    conn->body_length = r->head_only ? 0 : length;
    conn->body_sent = 0;
    conn->chunk_length = conn->chunk_sent = 0;
    conn->deadline_ns = after(now_ns, PTC_NET_CONNECTION_TIMEOUT_NS);
    conn->phase = PTC_NET_CONNECTION_WRITE;
}

void ptc_net_pool_input(PtcNetConnectionPool *pool, unsigned slot, const void *data, size_t size, int64_t now_ns)
{
    PtcNetConnection *conn = &pool->slots[slot];
    PtcNetResponse *r = &pool->scratch;
    PtcNetHttpParseResult state;
    if (conn->phase != PTC_NET_CONNECTION_READ) return;
    if (now_ns >= conn->deadline_ns) {
        ptc_net_pool_close(pool, slot);
        return;
    }
    state = ptc_net_http_feed(&conn->parser, data, size);
    if (state == PTC_NET_HTTP_NEED_MORE) return;
    memset(r, 0, sizeof(*r));
    if (state == PTC_NET_HTTP_COMPLETE) {
        ptc_net_api_route(pool->api, &conn->parser.request, r);
        if (r->kind == PTC_NET_WAIT_ACTION || r->kind == PTC_NET_WAIT_DASHBOARD) {
            memcpy(conn->request_id, r->request_id, sizeof(conn->request_id));
            conn->request_type = r->type;
            conn->response_kind = r->kind;
            conn->phase = PTC_NET_CONNECTION_WAIT;
            conn->deadline_ns = after(now_ns, RESULT_WAIT_NS);
            conn->next_query_ns = after(now_ns, RESULT_POLL_NS);
            return;
        }
    } else {
        r->retry_after = 0;
        r->allow_post = false;
        r->head_only = conn->parser.request.method && !strcmp(conn->parser.request.method, "HEAD");
        ptc_net_response_error(r, (unsigned)state, PTC_ERR_BAD_REQUEST);
    }
    begin_output(pool, slot, r, now_ns);
}

void ptc_net_pool_eof(PtcNetConnectionPool *pool, unsigned slot)
{
    PtcNetConnection *conn = &pool->slots[slot];
    if (conn->phase == PTC_NET_CONNECTION_READ &&
        ptc_net_http_eof(&conn->parser) != PTC_NET_HTTP_COMPLETE)
        ptc_net_pool_close(pool, slot);
}

void ptc_net_pool_tick(PtcNetConnectionPool *pool, unsigned slot, int64_t now_ns)
{
    PtcNetConnection *conn = &pool->slots[slot];
    bool expired = now_ns >= conn->deadline_ns;
    if (conn->phase == PTC_NET_CONNECTION_WAIT) {
        if (expired || now_ns >= conn->next_query_ns) {
            PtcNetResponse *r = &pool->scratch;
            memset(r, 0, sizeof(*r));
            memcpy(r->request_id, conn->request_id, sizeof(r->request_id));
            r->type = conn->request_type;
            r->kind = conn->response_kind;
            ptc_net_api_poll_result(pool->api, r, expired);
            conn->response_kind = r->kind;
            conn->next_query_ns = after(now_ns, RESULT_POLL_NS);
            if (r->kind == PTC_NET_JSON) begin_output(pool, slot, r, now_ns);
        }
    } else if (conn->phase != PTC_NET_CONNECTION_FREE && expired) ptc_net_pool_close(pool, slot);
}

size_t ptc_net_pool_output(PtcNetConnectionPool *pool, unsigned slot, const void **out)
{
    PtcNetConnection *conn = &pool->slots[slot];
    if (conn->phase != PTC_NET_CONNECTION_WRITE) return 0;
    if (conn->header_sent < conn->header_length) {
        *out = conn->header + conn->header_sent;
        return conn->header_length - conn->header_sent;
    }
    if (conn->body_sent == conn->body_length) return 0;
    if (conn->stream) {
        if (conn->chunk_sent == conn->chunk_length) {
            uint64_t remaining = conn->body_length - conn->body_sent;
            size_t want = remaining < sizeof(conn->chunk) ? (size_t)remaining : sizeof(conn->chunk);
            conn->chunk_sent = 0;
            conn->chunk_length = pool->pages->read(pool->page_ctx, conn->stream, conn->chunk, want);
            if (!conn->chunk_length || conn->chunk_length > want) {
                ptc_net_pool_close(pool, slot);
                return 0;
            }
        }
        *out = conn->chunk + conn->chunk_sent;
        return conn->chunk_length - conn->chunk_sent;
    }
    const char *body = conn->heap_body ? conn->heap_body : conn->inline_body;
    uint64_t remaining = conn->body_length - conn->body_sent;
    *out = body + conn->body_sent;
    return remaining > PTC_NET_IO_SIZE ? PTC_NET_IO_SIZE : (size_t)remaining;
}

void ptc_net_pool_sent(PtcNetConnectionPool *pool, unsigned slot, size_t count)
{
    PtcNetConnection *conn = &pool->slots[slot];
    if (conn->phase != PTC_NET_CONNECTION_WRITE) return;
    if (conn->header_sent < conn->header_length) conn->header_sent += count;
    else {
        conn->body_sent += count;
        if (conn->stream) conn->chunk_sent += count;
    }
    if (conn->header_sent == conn->header_length && conn->body_sent == conn->body_length)
        ptc_net_pool_close(pool, slot);
}
