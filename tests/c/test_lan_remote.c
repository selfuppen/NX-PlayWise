#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../../common/protocol/remote_auth.h"
#include "../../common/support/support_export.h"
#include "../../net_companion/net_config.h"
#include "../../platform/config_backup.h"
#include "../../platform/host/mem_storage.h"
#include "../../platform/lan_remote.h"

#define APP "isolated/app"
#define CONTENT "isolated/contents/net"
#define FLAG CONTENT "/flags/boot2.flag"
#define REMOTE APP "/remote.json"
#define RUNTIME APP "/handover/net-runtime.json"
#define CREDENTIALS APP "/credentials.json"
#define GRANT "test-grant-secret-32-bytes-minimum"
#define DAY_RULE "{\"mode\":\"limit\",\"minutes\":60}"

static void check(bool ok, const char *what, int line)
{
    if (ok) return;
    fprintf(stderr, "LAN remote test failed at line %d: %s\n", line, what);
    exit(1);
}

#define CHECK(expr) check((expr), #expr, __LINE__)

static void write_text(PtcStorage *s, const char *path, const char *text)
{
    CHECK(s->vtable->write_text_atomic(s, path, text));
}

static cJSON *credentials(PtcStorage *s, char secret[65])
{
    cJSON *object = ptc_config_read_json(s, APP, "credentials.json", 4096);
    CHECK(object && ptc_config_json_valid(object, 0));
    const cJSON *version = cJSON_GetObjectItemCaseSensitive(object, "version");
    CHECK(cJSON_IsNumber(version) && version->valueint == 1);
    const char *grant = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(object, "grant_secret"));
    CHECK(grant && strcmp(grant, GRANT) == 0);
    const char *value = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(object, "remote_secret"));
    CHECK(ptc_remote_secret_valid(value) && strlen(value) == 64);
    strcpy(secret, value);
    return object;
}

static void test_runtime(PtcStorage *s)
{
    PtcLanRemoteStatus status;
    char text[512];
    PtcNetConfig config = {true, 8787, 1};
    CHECK(ptc_net_format_runtime_status(&config, "fixture", 12, true, "192.168.1.25",
                                        "listening", 1234, text, sizeof(text)));
    write_text(s, RUNTIME, text);
    CHECK(ptc_lan_remote_probe(s, APP, CONTENT, &status));
    CHECK(status.runtime_present && status.running && strcmp(status.ip, "192.168.1.25") == 0);
    CHECK(status.runtime_port == 8787 && status.runtime_key_epoch == 1 && status.updated_at == 1234);
    CHECK(strcmp(status.runtime_state, "listening") == 0);
    CHECK(strcmp(status.runtime_release, "fixture") == 0);
    PtcIpcNetHeartbeat beat = {.pid = 12, .updated_at = 1280, .release = "fixture"};
    memcpy(beat.digest, status.runtime_digest, sizeof(beat.digest));
    CHECK(ptc_lan_remote_renew(&status, &beat, "fixture") && status.updated_at == 1280);
    CHECK(!ptc_lan_remote_renew(&status, &beat, "other"));
    CHECK(strcmp(status.runtime_release, "fixture") == 0);
    beat.pid = 13;
    CHECK(!ptc_lan_remote_renew(&status, &beat, "fixture"));
    beat.pid = 12;

    CHECK(ptc_net_format_runtime_status(&config, "fixture", 12, true, "", "waiting_network",
                                        1235, text, sizeof(text)));
    write_text(s, RUNTIME, text);
    CHECK(ptc_lan_remote_probe(s, APP, CONTENT, &status));
    CHECK(status.runtime_present && status.running && !status.ip[0]);
    CHECK(strcmp(status.runtime_state, "waiting_network") == 0);
    CHECK(!ptc_lan_remote_renew(&status, &beat, "fixture") && status.updated_at == 1235);
    write_text(s, RUNTIME, "{\"running\": true}");
    CHECK(ptc_lan_remote_probe(s, APP, CONTENT, &status) && !status.runtime_present);
    write_text(s, RUNTIME, "{\"running\":");
    CHECK(ptc_lan_remote_probe(s, APP, CONTENT, &status));
    CHECK(!status.runtime_present && !status.running && !status.ip[0] && status.updated_at == 0);
}

int main(void)
{
    PtcMemStorage *mem = malloc(sizeof(*mem));
    CHECK(mem != NULL);
    ptc_mem_storage_init(mem);
    PtcStorage *s = ptc_mem_storage_as_storage(mem);
    PtcLanRemoteStatus status;
    uint8_t first_seed[32] = {0}, next_seed[32] = {1};
    uint32_t epoch = 0;
    char first[65], second[65], url[160], expected[160], original[4096], text[4096];

    CHECK(ptc_lan_remote_probe(s, APP, CONTENT, &status));
    CHECK(status.config_valid && !status.lan_enabled && status.lan_port == 8787 && status.key_epoch == 1);
    CHECK(!status.nsp_installed && !status.boot2_enabled && !status.web_bundle_ready);
    CHECK(!status.runtime_present && !status.has_remote_secret);
    write_text(s, PTC_LAN_REMOTE_NET_CONTENT_DIR "/exefs.nsp", "other profile");
    CHECK(!ptc_lan_remote_set_enabled(s, APP, CONTENT, true, first_seed, false));
    CHECK(!s->vtable->exists(s, REMOTE) && !s->vtable->exists(s, FLAG));
    write_text(s, CONTENT "/exefs.nsp", "nsp");
    CHECK(!ptc_lan_remote_set_enabled(s, APP, CONTENT, true, first_seed, false));
    CHECK(!s->vtable->exists(s, FLAG) && !s->vtable->exists(s, CREDENTIALS));
    write_text(s, APP "/web/index.html.gz", "bundle");
    write_text(s, "isolated/sim/config.json", "{\"version\":1,\"device_id\":\"sim-switch\"}");
    CHECK(ptc_lan_remote_set_enabled(s, "isolated/sim", "isolated/sim-net", true, first_seed, true));
    CHECK(s->vtable->exists(s, "isolated/sim-net/flags/boot2.flag") && !s->vtable->exists(s, FLAG));
    CHECK(!s->vtable->exists(s, PTC_LAN_REMOTE_NET_CONTENT_DIR "/flags/boot2.flag"));

    write_text(s, APP "/config.json", "{\"version\":1,\"device_id\":\"kid-switch\"}");
    write_text(s, CREDENTIALS, "{\"version\":1,\"grant_secret\":\"" GRANT "\","
        "\"future\":{\"value\":1e3,\"remote_secret\":null},\"recovery\":[true, \"a}b\"]}");
    CHECK(s->vtable->read_text(s, CREDENTIALS, original, sizeof(original)));
    mem->fail_write_path_contains_once = "credentials.json";
    CHECK(!ptc_lan_remote_set_enabled(s, APP, CONTENT, true, first_seed, false));
    CHECK(s->vtable->read_text(s, CREDENTIALS, text, sizeof(text)) && strcmp(text, original) == 0);
    CHECK(!s->vtable->exists(s, REMOTE) && !s->vtable->exists(s, FLAG));
    mem->fail_write_path_contains_once = FLAG;
    CHECK(!ptc_lan_remote_set_enabled(s, APP, CONTENT, true, first_seed, false));
    CHECK(!s->vtable->exists(s, REMOTE) && !s->vtable->exists(s, FLAG));
    CHECK(ptc_lan_remote_set_enabled(s, APP, CONTENT, true, next_seed, false));
    CHECK(ptc_lan_remote_probe(s, APP, CONTENT, &status) && status.config_valid && status.lan_enabled);
    CHECK(status.nsp_installed && status.boot2_enabled && status.web_bundle_ready && status.has_remote_secret);
    CHECK(strcmp(status.device_id, "kid-switch") == 0);
    cJSON *object = credentials(s, first);
    CHECK(first[0] == '0' && first[1] == '0');
    cJSON_Delete(object);
    CHECK(s->vtable->read_text(s, CREDENTIALS, original, sizeof(original)));
    CHECK(strstr(original, "\"future\":{\"value\":1e3,\"remote_secret\":null},\"recovery\":[true, \"a}b\"]") != NULL);
    CHECK(!ptc_support_export_text_safe(original));
    CHECK(!ptc_support_export_text_safe("{\"remote_secret\":\"fixture\"}"));

    write_text(s, APP "/rules.json", "{\"version\":1,\"week\":["
        DAY_RULE "," DAY_RULE "," DAY_RULE "," DAY_RULE "," DAY_RULE "," DAY_RULE "," DAY_RULE "]}");
    write_text(s, APP "/auth.json", "{\"version\":1,\"pin_hash\":\"\",\"pin_salt\":\"\"}");
    CHECK(ptc_config_stage_create(s, APP, APP "/handover/backup", 1234));
    CHECK(ptc_config_stage_validate(s, APP "/handover/backup", NULL));
    CHECK(s->vtable->read_text(s, APP "/handover/backup/credentials.json", text, sizeof(text)));
    CHECK(strcmp(text, original) == 0);

    CHECK(ptc_lan_remote_build_pairing_url(s, APP, "192.168.1.25", 8787, url, sizeof(url)));
    snprintf(expected, sizeof(expected), "http://192.168.1.25:8787/#d=kid-switch&k=%s", first);
    CHECK(strcmp(url, expected) == 0);
    const char *invalid_ips[] = {"", "192.168. 1.25", "192.168.1.25/", "192.168.1.999", "192..1.25", "192.168.01.25"};
    for (unsigned i = 0; i < sizeof(invalid_ips) / sizeof(invalid_ips[0]); ++i) {
        CHECK(!ptc_lan_remote_build_pairing_url(s, APP, invalid_ips[i], 8787, url, sizeof(url)));
        CHECK(!url[0]);
    }
    CHECK(!ptc_lan_remote_build_pairing_url(s, APP, "192.168.1.25", 8787, url, 4) && !url[0]);
    test_runtime(s);

    CHECK(ptc_lan_remote_set_port(s, APP, 8080));
    CHECK(!ptc_lan_remote_set_port(s, APP, 80) && !ptc_lan_remote_set_port(s, APP, 0));
    CHECK(ptc_lan_remote_probe(s, APP, CONTENT, &status) && status.lan_port == 8080 && status.lan_enabled);
    mem->fail_write_path_contains_once = REMOTE;
    CHECK(!ptc_lan_remote_rotate_secret(s, APP, next_seed, &epoch) && epoch == 0);
    CHECK(s->vtable->read_text(s, CREDENTIALS, text, sizeof(text)) && strcmp(text, original) == 0);
    CHECK(ptc_lan_remote_probe(s, APP, CONTENT, &status) && status.key_epoch == 1);
    CHECK(ptc_lan_remote_rotate_secret(s, APP, next_seed, &epoch) && epoch == 2);
    object = credentials(s, second);
    CHECK(strcmp(first, second) != 0);
    cJSON_Delete(object);
    CHECK(ptc_lan_remote_probe(s, APP, CONTENT, &status) && status.key_epoch == 2);

    mem->fail_remove_path_contains = FLAG;
    CHECK(!ptc_lan_remote_set_enabled(s, APP, CONTENT, false, NULL, false));
    CHECK(ptc_lan_remote_probe(s, APP, CONTENT, &status) && !status.lan_enabled && status.boot2_enabled);
    mem->fail_remove_path_contains = NULL;
    CHECK(ptc_lan_remote_set_enabled(s, APP, CONTENT, false, NULL, false));
    CHECK(ptc_lan_remote_probe(s, APP, CONTENT, &status) && !status.lan_enabled && !status.boot2_enabled);
    CHECK(status.lan_port == 8080 && status.key_epoch == 2);

    write_text(s, REMOTE, "{\"version\":1,\"lan_enabled\":false,\"lan_port\":8080,\"key_epoch\":4294967295}");
    CHECK(ptc_lan_remote_rotate_secret(s, APP, first_seed, &epoch) && epoch == 1);
    write_text(s, REMOTE, "{");
    CHECK(ptc_lan_remote_probe(s, APP, CONTENT, &status) && !status.config_valid);
    CHECK(!ptc_lan_remote_set_port(s, APP, 8888) && !ptc_lan_remote_rotate_secret(s, APP, next_seed, NULL));
    CHECK(s->vtable->read_text(s, REMOTE, text, sizeof(text)) && strcmp(text, "{") == 0);
    CHECK(s->vtable->remove_path(s, REMOTE));
    write_text(s, CREDENTIALS, "{\"version\":1,\"grant_secret\":\"" GRANT "\"");
    CHECK(!ptc_lan_remote_set_enabled(s, APP, CONTENT, true, first_seed, false));
    CHECK(s->vtable->read_text(s, CREDENTIALS, text, sizeof(text)) &&
        strcmp(text, "{\"version\":1,\"grant_secret\":\"" GRANT "\"") == 0);

    free(mem);
    puts("LAN remote config and backup tests passed");
    return 0;
}
