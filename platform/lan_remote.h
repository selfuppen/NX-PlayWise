#ifndef PTC_LAN_REMOTE_H
#define PTC_LAN_REMOTE_H

#include "storage.h"
#include "../common/security/credential_policy.h"
#include "../common/version.h"
#include "../common/protocol/ipc_protocol.h"

#define PTC_LAN_REMOTE_NET_CONTENT_DIR "sdmc:/atmosphere/contents/" PLAYWISE_NET_TITLE_ID
#define PTC_LAN_REMOTE_PRESET_COUNT 4

extern const uint16_t ptc_lan_remote_presets[PTC_LAN_REMOTE_PRESET_COUNT];

typedef struct {
    bool lan_enabled;
    uint16_t lan_port;
    uint32_t key_epoch;
    bool config_valid;
    char device_id[PTC_DEVICE_ID_MAX_LEN + 1];
    bool has_remote_secret;
    bool nsp_installed;
    bool boot2_enabled;
    bool web_bundle_ready;
    bool runtime_present;
    bool running;
    char ip[46];
    uint16_t runtime_port;
    uint32_t runtime_key_epoch;
    char runtime_state[32];
    char runtime_release[96];
    int64_t updated_at;
    uint64_t runtime_pid;
    uint8_t runtime_digest[32];
} PtcLanRemoteStatus;

bool ptc_lan_remote_renew(PtcLanRemoteStatus *status, const PtcIpcNetHeartbeat *beat, const char *release);

bool ptc_lan_remote_probe(PtcStorage *storage, const char *app_root, const char *content_root,
                          PtcLanRemoteStatus *out);
bool ptc_lan_remote_set_enabled(PtcStorage *storage, const char *app_root, const char *content_root,
                               bool enabled, const uint8_t random_bytes[32], bool allow_uninstalled);
bool ptc_lan_remote_set_port(PtcStorage *storage, const char *app_root, uint16_t port);
bool ptc_lan_remote_rotate_secret(PtcStorage *storage, const char *app_root,
                                  const uint8_t random_bytes[32], uint32_t *new_epoch_out);
/* The caller must clear url_out immediately after encoding it. */
bool ptc_lan_remote_build_pairing_url(PtcStorage *storage, const char *app_root, const char *ip,
                                     uint16_t port, char *url_out, size_t url_size);
void ptc_lan_remote_clear(void *buffer, size_t size);

#endif
