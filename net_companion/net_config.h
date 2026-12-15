#ifndef PTC_NET_CONFIG_H
#define PTC_NET_CONFIG_H

#include "../common/security/credential_policy.h"
#include "../platform/storage.h"

typedef struct {
    bool lan_enabled;
    uint16_t lan_port;
    uint32_t key_epoch;
} PtcNetConfig;

typedef struct {
    char device_id[PTC_DEVICE_ID_MAX_LEN + 1u];
    uint8_t lan_key[32];
    char secret_sha256[65];
} PtcNetIdentity;

typedef struct {
    char pin_hash[65];
    uint8_t pin_salt[16];
    char pin_salt_hex[33];
    int64_t cooldown_until;
} PtcNetPinAuth;

void ptc_net_config_default(PtcNetConfig *out);
bool ptc_net_config_parse(const char *json, PtcNetConfig *out);
bool ptc_net_config_format(const PtcNetConfig *config, char *out, size_t size);
bool ptc_net_load_config(PtcStorage *storage, const char *app_root, PtcNetConfig *out);
bool ptc_net_load_identity(PtcStorage *storage, const char *app_root, PtcNetIdentity *out);
bool ptc_net_load_pin_auth(PtcStorage *storage, const char *app_root, PtcNetPinAuth *out);
bool ptc_net_format_runtime_status(const PtcNetConfig *config, const char *release_id,
    uint64_t pid, bool running, const char *ip, const char *state, int64_t updated_at,
    char *out, size_t size);

#endif
