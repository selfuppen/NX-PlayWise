#include "http_parser.h"

#include "../common/protocol/json_view.h"

static bool http_token(char ch)
{
    return (ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') ||
        decimal_digit(ch) || (ch && strchr("!#$%&'*+-.^_\x60|~", ch));
}

static bool equals_header(const char *name, const char *expected)
{
    for (; *name; ++name, ++expected) {
        char ch = *name;
        if (ch >= 'A' && ch <= 'Z') ch = (char)(ch + 'a' - 'A');
        if (ch != *expected) return false;
    }
    return !*expected;
}

static bool target_valid(const char *target)
{
    unsigned char previous = 0;
    if (target[0] != '/' || strlen(target) > PTC_REMOTE_HTTP_PATH_MAX_LEN) return false;
    while (*target) {
        unsigned char ch = (unsigned char)*target++;
        if (ch == '%') {
            int hi = json_hex_digit((unsigned char)target[0]);
            int lo = hi >= 0 ? json_hex_digit((unsigned char)target[1]) : -1;
            if (lo < 0) return false;
            ch = (unsigned char)(hi * 16 + lo);
            target += 2;
        }
        if (ch <= 0x20u || ch == 0x7fu || ch == '\\' || ch == '#' ||
            (ch == '.' && previous == '.')) return false;
        previous = ch;
    }
    return true;
}

static PtcNetHttpParseResult parse_headers(PtcNetHttpParser *p)
{
    PtcNetHttpRequest *r = &p->request;
    char *line = p->headers;
    char *end = strstr(line, "\r\n");
    char *target, *version, *it;
    bool content_length = false;
    bool body_too_large = false;
    bool supported;
    if (!end) return PTC_NET_HTTP_ERROR_BAD_REQUEST;
    *end = '\0';
    target = strchr(line, ' ');
    if (!target || target == line) return PTC_NET_HTTP_ERROR_BAD_REQUEST;
    *target++ = '\0';
    version = strchr(target, ' ');
    if (!version || strcmp(version + 1, "HTTP/1.1") != 0) return PTC_NET_HTTP_ERROR_BAD_REQUEST;
    *version = '\0';
    if (!target_valid(target)) return PTC_NET_HTTP_ERROR_BAD_REQUEST;
    for (it = line; *it; ++it) if (!http_token(*it)) return PTC_NET_HTTP_ERROR_BAD_REQUEST;
    r->method = line;
    r->path = target;
    supported = strcmp(r->method, "GET") == 0 || strcmp(r->method, "HEAD") == 0 ||
        strcmp(r->method, "POST") == 0;
    line = end + 2;
    while (*line != '\r') {
        char *value;
        const char **field = NULL;
        end = strstr(line, "\r\n");
        if (!end) return PTC_NET_HTTP_ERROR_BAD_REQUEST;
        *end = '\0';
        value = strchr(line, ':');
        if (!value || value == line) return PTC_NET_HTTP_ERROR_BAD_REQUEST;
        *value++ = '\0';
        for (it = line; *it; ++it) if (!http_token(*it)) return PTC_NET_HTTP_ERROR_BAD_REQUEST;
        while (*value == ' ') ++value;
        for (it = end; it > value && it[-1] == ' '; --it) it[-1] = '\0';

        if (equals_header(line, "transfer-encoding")) return PTC_NET_HTTP_ERROR_BAD_REQUEST;
        if (equals_header(line, "content-length")) {
            if (content_length || !*value) return PTC_NET_HTTP_ERROR_BAD_REQUEST;
            content_length = true;
            for (it = value; *it; ++it) {
                if (!decimal_digit(*it)) return PTC_NET_HTTP_ERROR_BAD_REQUEST;
                if (!body_too_large) {
                    r->body_len = r->body_len * 10u + (size_t)(*it - '0');
                    body_too_large = r->body_len > PTC_NET_HTTP_MAX_BODY_BYTES;
                }
            }
        } else if (equals_header(line, "content-type")) field = &r->content_type;
        else if (equals_header(line, "accept-encoding")) field = &r->accept_encoding;
        else if (equals_header(line, "x-playwise-session")) field = &r->session;
        else if (equals_header(line, "x-playwise-timestamp")) field = &r->timestamp;
        else if (equals_header(line, "x-playwise-nonce")) field = &r->nonce;
        else if (equals_header(line, "x-playwise-signature")) field = &r->signature;
        if (field) {
            if (*field) return PTC_NET_HTTP_ERROR_BAD_REQUEST;
            *field = value;
        }
        line = end + 2;
    }
    if (!supported) return PTC_NET_HTTP_ERROR_METHOD_NOT_ALLOWED;
    if (body_too_large) return PTC_NET_HTTP_ERROR_PAYLOAD_TOO_LARGE;
    return PTC_NET_HTTP_NEED_MORE;
}

void ptc_net_http_init(PtcNetHttpParser *p)
{
    p->request = (PtcNetHttpRequest){0};
    p->request.body = p->body;
    p->result = PTC_NET_HTTP_NEED_MORE;
    p->header_len = 0;
    p->body_used = 0;
    p->headers_complete = false;
}

PtcNetHttpParseResult ptc_net_http_feed(PtcNetHttpParser *p, const void *data, size_t size)
{
    const unsigned char *bytes = data;
    if (p->result != PTC_NET_HTTP_NEED_MORE) return p->result;
    while (!p->headers_complete && size) {
        unsigned char ch = *bytes++;
        char previous = p->header_len ? p->headers[p->header_len - 1u] : '\0';
        --size;
        if ((ch == '\n' && previous != '\r') || (previous == '\r' && ch != '\n') ||
            (ch < 0x20u && ch != '\r' && ch != '\n') || ch == 0x7fu)
            return p->result = PTC_NET_HTTP_ERROR_BAD_REQUEST;
        p->headers[p->header_len++] = (char)ch;
        if (p->header_len >= 4u && memcmp(p->headers + p->header_len - 4u, "\r\n\r\n", 4) == 0) {
            p->headers[p->header_len] = '\0';
            p->result = parse_headers(p);
            if (p->result != PTC_NET_HTTP_NEED_MORE) return p->result;
            p->headers_complete = true;
        } else if (p->header_len == PTC_NET_HTTP_MAX_HEADER_BYTES) {
            return p->result = PTC_NET_HTTP_ERROR_HEADERS_TOO_LARGE;
        }
    }
    if (!p->headers_complete) return p->result;
    if (size > p->request.body_len - p->body_used ||
        (size && memchr(bytes, '\0', size))) return p->result = PTC_NET_HTTP_ERROR_BAD_REQUEST;
    if (size) memcpy(p->body + p->body_used, bytes, size);
    p->body_used += size;
    if (p->body_used == p->request.body_len) {
        p->body[p->body_used] = '\0';
        p->result = PTC_NET_HTTP_COMPLETE;
    }
    return p->result;
}

PtcNetHttpParseResult ptc_net_http_eof(PtcNetHttpParser *p)
{
    if (p->result == PTC_NET_HTTP_NEED_MORE) p->result = PTC_NET_HTTP_ERROR_BAD_REQUEST;
    return p->result;
}
