#ifndef PTC_NET_LAN_API_H
#define PTC_NET_LAN_API_H

#include "http_parser.h"
#include "snapshot_reader.h"

#define PTC_NET_PAGE_PATH "web/index.html.gz"
#define PTC_NET_RESPONSE_SIZE 16384u
#define PTC_NET_CSP "default-src 'self'; script-src 'self' 'unsafe-inline'; style-src 'self' 'unsafe-inline'; connect-src 'self'; img-src 'self' data:; base-uri 'none'; form-action 'none'; frame-ancestors 'none'"

typedef struct {
    /* Probe for a ready result without sleeping. The connection pool bounds
       any subsequent wait and polls get_result with the original request ID. */
    bool (*submit_and_wait)(void *ctx, const char *id, const char *json,
        PtcIpcSubmitStatus *submit, PtcIpcResultStatus *result, char *out, size_t size);
    bool (*get_result)(void *ctx, const char *id, PtcIpcResultStatus *result, char *out, size_t size);
    int64_t (*now_unix)(void *ctx);
    uint16_t (*current_day_index)(void *ctx);
    bool (*fill_random)(void *ctx, uint8_t *out, size_t size);
} PtcNetBackendOps;

typedef enum {
    PTC_NET_JSON,
    PTC_NET_STATIC_PAGE,
    PTC_NET_WAIT_ACTION,
    PTC_NET_WAIT_DASHBOARD,
} PtcNetResponseKind;

typedef struct {
    char body[PTC_NET_RESPONSE_SIZE];
    char request_id[80];
    PtcRequestType type;
    PtcNetResponseKind kind;
    unsigned status;
    int64_t retry_after;
    bool head_only;
    bool allow_post;
} PtcNetResponse;

enum {
    PTC_NET_CONFIG_REBIND = 1u,
    PTC_NET_CONFIG_REVOKED = 2u,
    PTC_NET_CONFIG_UNAVAILABLE = 4u,
    PTC_NET_CONFIG_PIN_REVOKED = 8u,
};

typedef struct {
    PtcStorage *storage;
    const char *app_root;
    const PtcNetBackendOps *ops;
    void *backend;
    PtcNetConfig config;
    PtcNetIdentity identity;
    PtcNetPinAuth pin_auth;
    PtcRemoteAuthState auth;
    bool identity_ready;
    bool pin_auth_ready;
    bool backend_ready;
    bool quiescing;
    PtcNetSnapshotScratch snapshot;
    char receipt[PTC_IPC_MAX_RESULT_SIZE + 1u];
} PtcNetApi;

void ptc_net_api_init(PtcNetApi *api, PtcStorage *storage, const char *app_root,
    const PtcNetBackendOps *ops, void *backend);
unsigned ptc_net_api_sync_config(PtcNetApi *api);
void ptc_net_api_route(PtcNetApi *api, const PtcNetHttpRequest *request, PtcNetResponse *response);
void ptc_net_api_poll_result(PtcNetApi *api, PtcNetResponse *response, bool expired);
void ptc_net_response_error(PtcNetResponse *response, unsigned status, PtcErrorCode code);
size_t ptc_net_response_headers(const PtcNetResponse *response, uint64_t length, char *out, size_t size);

#endif
