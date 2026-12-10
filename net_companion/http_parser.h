#ifndef PTC_NET_HTTP_PARSER_H
#define PTC_NET_HTTP_PARSER_H

#include "../common/protocol/remote_auth.h"

#define PTC_NET_HTTP_MAX_HEADER_BYTES 4096u
#define PTC_NET_HTTP_MAX_BODY_BYTES 6144u
#define PTC_NET_MAX_CONNECTIONS 4u

typedef enum {
    PTC_NET_HTTP_NEED_MORE = 0,
    PTC_NET_HTTP_COMPLETE = 1,
    PTC_NET_HTTP_ERROR_BAD_REQUEST = 400,
    PTC_NET_HTTP_ERROR_METHOD_NOT_ALLOWED = 405,
    PTC_NET_HTTP_ERROR_PAYLOAD_TOO_LARGE = 413,
    PTC_NET_HTTP_ERROR_HEADERS_TOO_LARGE = 431,
} PtcNetHttpParseResult;

typedef struct {
    const char *method;
    const char *path;
    const char *content_type;
    const char *accept_encoding;
    const char *session;
    const char *timestamp;
    const char *nonce;
    const char *signature;
    const uint8_t *body;
    size_t body_len;
} PtcNetHttpRequest;

typedef struct {
    PtcNetHttpRequest request;
    PtcNetHttpParseResult result;
    size_t header_len;
    size_t body_used;
    bool headers_complete;
    char headers[PTC_NET_HTTP_MAX_HEADER_BYTES + 1u];
    uint8_t body[PTC_NET_HTTP_MAX_BODY_BYTES + 1u];
} PtcNetHttpParser;

void ptc_net_http_init(PtcNetHttpParser *parser);
PtcNetHttpParseResult ptc_net_http_feed(PtcNetHttpParser *parser, const void *data, size_t size);
PtcNetHttpParseResult ptc_net_http_eof(PtcNetHttpParser *parser);

#endif
