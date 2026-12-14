#ifndef PTC_NET_CONNECTION_POOL_H
#define PTC_NET_CONNECTION_POOL_H

#include "lan_api.h"

#define PTC_NET_IO_SIZE 4096u
#define PTC_NET_CONNECTION_TIMEOUT_NS INT64_C(10000000000)

typedef struct {
    void *(*open)(void *ctx, uint64_t *length);
    size_t (*read)(void *ctx, void *stream, void *out, size_t size);
    void (*close)(void *ctx, void *stream);
} PtcNetPageOps;

typedef enum {
    PTC_NET_CONNECTION_FREE,
    PTC_NET_CONNECTION_READ,
    PTC_NET_CONNECTION_WAIT,
    PTC_NET_CONNECTION_WRITE,
} PtcNetConnectionPhase;

typedef struct {
    PtcNetConnectionPhase phase;
    int64_t deadline_ns;
    int64_t next_query_ns;
    /* Streaming starts only after routing has finished consuming the request. */
    union {
        PtcNetHttpParser parser;
        uint8_t chunk[PTC_NET_IO_SIZE];
    };
    PtcNetResponse response;
    char header[640];
    size_t header_length;
    size_t header_sent;
    uint64_t body_length;
    uint64_t body_sent;
    void *stream;
    size_t chunk_length;
    size_t chunk_sent;
} PtcNetConnection;

typedef struct {
    PtcNetApi *api;
    const PtcNetPageOps *pages;
    void *page_ctx;
    PtcNetConnection slots[PTC_NET_MAX_CONNECTIONS];
} PtcNetConnectionPool;

void ptc_net_pool_init(PtcNetConnectionPool *pool, PtcNetApi *api, const PtcNetPageOps *pages, void *page_ctx);
int ptc_net_pool_accept(PtcNetConnectionPool *pool, int64_t now_ns);
void ptc_net_pool_close(PtcNetConnectionPool *pool, unsigned slot);
void ptc_net_pool_input(PtcNetConnectionPool *pool, unsigned slot, const void *data, size_t size, int64_t now_ns);
void ptc_net_pool_eof(PtcNetConnectionPool *pool, unsigned slot);
void ptc_net_pool_tick(PtcNetConnectionPool *pool, unsigned slot, int64_t now_ns);
/* Offer contiguous bytes and commit only the amount accepted by the socket. */
size_t ptc_net_pool_output(PtcNetConnectionPool *pool, unsigned slot, const void **out);
void ptc_net_pool_sent(PtcNetConnectionPool *pool, unsigned slot, size_t count);

#endif
