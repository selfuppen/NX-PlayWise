#include "../../common/update/update.h"
#include "../../common/crypto/sha256.h"
#include "../../companion/update_install.h"
#include "../../platform/host/mem_storage.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../online_update/feed_fixture.h"

typedef struct { PtcMemStorage mem; unsigned calls, fail; } Fixture;
static bool step(Fixture *f) { return ++f->calls != f->fail; }
static bool exists(void *ctx, const char *path) { Fixture *f = ctx; return f->mem.storage.vtable->exists(&f->mem.storage, path); }
static bool read_file(void *ctx, const char *path, char *out, size_t size)
{ Fixture *f = ctx; return step(f) && f->mem.storage.vtable->read_text(&f->mem.storage, path, out, size); }
static bool write_file(void *ctx, const char *path, const char *text)
{ Fixture *f = ctx; return step(f) && f->mem.storage.vtable->write_text_atomic(&f->mem.storage, path, text); }
static bool remove_file(void *ctx, const char *path)
{ Fixture *f = ctx; return step(f) && f->mem.storage.vtable->remove_path(&f->mem.storage, path); }
static bool commit(void *ctx) { return step(ctx); }
static void digest(const char *text, char hex[65])
{
    PtcSha256Ctx sha; uint8_t bytes[32]; ptc_sha256_init(&sha); ptc_sha256_update(&sha, (const uint8_t *)text, strlen(text)); ptc_sha256_final(&sha, bytes);
    for (int i = 0; i < 32; ++i) snprintf(hex + i * 2, 3, "%02x", bytes[i]);
}
static bool hash(void *ctx, const char *path, uint64_t *size, char hex[65])
{
    char text[PTC_UPDATE_JOURNAL_LIMIT];
    if (!read_file(ctx, path, text, sizeof(text))) return false;
    *size = strlen(text); digest(text, hex); return true;
}
static bool copy_file(void *ctx, const char *from, const char *to)
{
    char text[PTC_UPDATE_JOURNAL_LIMIT];
    return !exists(ctx, to) && read_file(ctx, from, text, sizeof(text)) && write_file(ctx, to, text);
}
static bool publish(void *ctx, const char *from, const char *to, const char *expected_hash, bool allow_missing)
{
    char text[PTC_UPDATE_JOURNAL_LIMIT], live_hash[65]; uint64_t size;
    if (exists(ctx, to) ? (!hash(ctx, to, &size, live_hash) || strcmp(live_hash, expected_hash)) : !allow_missing) return false;
    return read_file(ctx, from, text, sizeof(text)) && (!exists(ctx, to) || remove_file(ctx, to)) &&
        commit(ctx) && write_file(ctx, to, text) && commit(ctx);
}
static bool claim(void *ctx, const char *path, const char *text) { return !exists(ctx, path) && write_file(ctx, path, text); }
typedef struct {
    Fixture *f;
    unsigned count[4];
    unsigned last_step[4];
    unsigned last_total[4];
} ProgressLog;

static void record_progress(void *ctx, unsigned step, unsigned total, unsigned stage)
{
    ProgressLog *log = ctx;
    if (stage < 4) {
        ++log->count[stage];
        log->last_step[stage] = step;
        log->last_total[stage] = total;
    }
}
static bool log_exists(void *ctx, const char *path) { return exists(((ProgressLog *)ctx)->f, path); }
static bool log_read(void *ctx, const char *path, char *out, size_t size) { return read_file(((ProgressLog *)ctx)->f, path, out, size); }
static bool log_write(void *ctx, const char *path, const char *text) { return write_file(((ProgressLog *)ctx)->f, path, text); }
static bool log_remove(void *ctx, const char *path) { return remove_file(((ProgressLog *)ctx)->f, path); }
static bool log_commit(void *ctx) { return commit(((ProgressLog *)ctx)->f); }
static bool log_hash(void *ctx, const char *path, uint64_t *size, char hex[65]) { return hash(((ProgressLog *)ctx)->f, path, size, hex); }
static bool log_copy(void *ctx, const char *from, const char *to) { return copy_file(((ProgressLog *)ctx)->f, from, to); }
static bool log_publish(void *ctx, const char *from, const char *to, const char *expected_hash, bool allow_missing)
{ return publish(((ProgressLog *)ctx)->f, from, to, expected_hash, allow_missing); }
static bool log_claim(void *ctx, const char *path, const char *text) { return claim(((ProgressLog *)ctx)->f, path, text); }

static PtcUpdateIo io(Fixture *f) { return (PtcUpdateIo){f, hash, exists, copy_file, publish, remove_file, read_file, write_file, commit, NULL, claim, NULL}; }

static void fixture(Fixture *f, PtcUpdateJournal *j)
{
    memset(f, 0, sizeof(*f)); ptc_mem_storage_init(&f->mem); memset(j, 0, sizeof(*j));
    strcpy(j->transaction_id, "0123456789abcdef0123456789abcdef");
    strcpy(j->source_release_id, "playwise-1.0.0+source"); strcpy(j->target_release_id, "playwise-1.1.0+target");
    strcpy(j->source_boot_id, "0123456789abcdef"); strcpy(j->request_id, "backup-request");
    strcpy(j->target_version, "1.1.0"); memset(j->md5, 'a', 32); memset(j->zip_sha256, 'b', 64);
    j->source_pid = 17; j->created_at = 200;
    char path[384]; PtcUpdateIo ops = io(f);
    for (int i = 0; i < PTC_UPDATE_FILE_COUNT; ++i) {
        assert(write_file(f, ptc_update_files[i], i == 1 ? "" : "previous-program"));
        assert(ptc_update_path(path, sizeof(path), j, "stage", i));
        assert(write_file(f, path, i == 1 ? "" : "next-program"));
        assert(hash(f, path, &j->files[i].after_size, j->files[i].after_sha256));
    }
    assert(ptc_update_path(path, sizeof(path), j, "config-backup.json", -1));
    assert(write_file(f, path, "settings-backup"));
    assert(ops.hash(f, path, &j->config_size, j->config_sha256));
    assert(write_file(f, "switch/playwise/state.json", "live-usage"));
    assert(write_file(f, "switch/playwise/ledger/used_nonces.jsonl", "consumed"));
    assert(write_file(f, "switch/playwise/backups/config-backup.json", "manual-backup"));
    f->calls = 0;
}

static void untouched(Fixture *f)
{
    char text[80];
    assert(read_file(f, "switch/playwise/state.json", text, sizeof(text)) && !strcmp(text, "live-usage"));
    assert(read_file(f, "switch/playwise/ledger/used_nonces.jsonl", text, sizeof(text)) && !strcmp(text, "consumed"));
    assert(read_file(f, "switch/playwise/backups/config-backup.json", text, sizeof(text)) && !strcmp(text, "manual-backup"));
}

static void previous_programs(Fixture *f)
{
    char text[80];
    for (int i = 0; i < PTC_UPDATE_FILE_COUNT; ++i)
        assert(read_file(f, ptc_update_files[i], text, sizeof(text)) && !strcmp(text, i == 1 ? "" : "previous-program"));
}

static void versions(void)
{
    const char *ordered[] = {"1.0.0-alpha", "1.0.0-alpha.1", "1.0.0-alpha.beta", "1.0.0-beta", "1.0.0-beta.2", "1.0.0-beta.10", "1.0.0-rc.1", "1.0.0", "1.0.1-alpha", "1.0.9", "1.0.10"};
    for (size_t i = 0; i < sizeof(ordered) / sizeof(ordered[0]); ++i) for (size_t k = 0; k < sizeof(ordered) / sizeof(ordered[0]); ++k) {
        int order; assert(ptc_update_version_compare(ordered[i], ordered[k], &order)); assert(order == (i > k ? 1 : (i < k ? -1 : 0)));
    }
    const char *bad[] = {"1", "1.0", "01.0.0", "1.0.0-beta.01", "1.0.0-", "1.0.0+", "1.0.0-a..b", "1.0.0+b..c", "1.0.0/evil", "42949672960.0.0"};
    int order;
    for (size_t i = 0; i < sizeof(bad) / sizeof(bad[0]); ++i) assert(!ptc_update_version_compare(bad[i], "1.0.0", &order));
    assert(ptc_update_version_compare("1.0.0+build.1", "1.0.0+build.2", &order) && !order);
    PtcUpdateOffer offer;
    char metadata[4096]; test_update_metadata(metadata, sizeof(metadata), "3.1.1-beta.1", false);
    assert(ptc_update_offer_parse(metadata, &offer));
    assert(offer.prerelease && offer.size_bytes == 3 && offer.size_kib == 1);
    assert(ptc_update_offer_status(&offer, "3.1.2-alpha", false) == PTC_UPDATE_LOCAL_NEWER);
    assert(ptc_update_offer_status(&offer, "3.1.0", false) == PTC_UPDATE_AVAILABLE);
    assert(ptc_update_offer_status(&offer, "3.1.1-alpha", false) == PTC_UPDATE_AVAILABLE);
    assert(ptc_update_offer_status(&offer, "3.1.0", true) == PTC_UPDATE_CHANNEL_EXCLUDED);
    assert(ptc_update_offer_status(&offer, "3.1.1-beta.1+another", false) == PTC_UPDATE_CURRENT);
    PtcUpdateFeed feed;
    assert(ptc_update_feed_parse(metadata, &feed) && ptc_update_feed_select(&feed, true, &offer));
    assert(ptc_update_offer_status(&offer, "3.1.0", true) == PTC_UPDATE_CHANNEL_EXCLUDED);
    cJSON *combined = ptc_update_parse_json(metadata);
    test_update_metadata(metadata, sizeof(metadata), "3.1.0", false);
    cJSON *stable = ptc_update_parse_json(metadata);
    cJSON_AddItemToArray(cJSON_GetObjectItemCaseSensitive(combined, "releases"),
        cJSON_DetachItemFromArray(cJSON_GetObjectItemCaseSensitive(stable, "releases"), 0));
    char *both = cJSON_PrintUnformatted(combined);
    assert(ptc_update_feed_parse(both, &feed) && ptc_update_feed_select(&feed, false, &offer));
    assert(!strcmp(offer.version, "3.1.1-beta.1"));
    assert(ptc_update_feed_select(&feed, true, &offer) && !strcmp(offer.version, "3.1.0"));
    free(both); cJSON_Delete(combined); cJSON_Delete(stable);
    assert(ptc_update_feed_parse("{\"schema_version\":1,\"releases\":[]}", &feed));
    assert(ptc_update_feed_select(&feed, false, &offer) && ptc_update_offer_status(&offer, "1.0.0", false) == PTC_UPDATE_CURRENT);
    assert(!ptc_update_offer_parse("{\"schema_version\":1,\"schema_version\":1,\"releases\":[]}", &offer));
    test_update_metadata(metadata, sizeof(metadata), "3.1.1", true);
    assert(ptc_update_offer_parse(metadata, &offer) && offer.prerelease && !offer.requires_reboot);
    assert(ptc_update_offer_status(&offer, "3.1.0", true) == PTC_UPDATE_CHANNEL_EXCLUDED);
    {
        cJSON *o = ptc_update_parse_json(metadata);
        cJSON *rel = cJSON_GetArrayItem(cJSON_GetObjectItemCaseSensitive(o, "releases"), 0);
        cJSON_AddBoolToObject(rel, "requires_reboot", true);
        char *reboot_json = cJSON_PrintUnformatted(o);
        assert(ptc_update_offer_parse(reboot_json, &offer) && offer.requires_reboot);
        free(reboot_json);
        cJSON_ReplaceItemInObjectCaseSensitive(rel, "requires_reboot", cJSON_CreateBool(false));
        reboot_json = cJSON_PrintUnformatted(o);
        assert(ptc_update_offer_parse(reboot_json, &offer) && !offer.requires_reboot);
        free(reboot_json);
        cJSON_ReplaceItemInObjectCaseSensitive(rel, "requires_reboot", cJSON_CreateString("yes"));
        reboot_json = cJSON_PrintUnformatted(o);
        assert(!ptc_update_offer_parse(reboot_json, &offer));
        free(reboot_json);
        cJSON_Delete(o);
    }
    const char *bad_fields[] = {"size", "md5", "sha256", "name", "gitee_url", "github_url"};
    for (unsigned i = 0; i < sizeof(bad_fields) / sizeof(bad_fields[0]); ++i) {
        cJSON *o = ptc_update_parse_json(metadata);
        cJSON *pkg = cJSON_GetObjectItemCaseSensitive(cJSON_GetArrayItem(cJSON_GetObjectItemCaseSensitive(o, "releases"), 0), "package");
        cJSON_DeleteItemFromObjectCaseSensitive(pkg, bad_fields[i]); cJSON_AddStringToObject(pkg, bad_fields[i], "invalid");
        char *bad = cJSON_PrintUnformatted(o); assert(!ptc_update_offer_parse(bad, &offer)); free(bad); cJSON_Delete(o);
    }
    assert(!ptc_update_parse_json("{\"version\":1,\"version\":2}"));
    char deep[2050];
    const unsigned depths[] = {24, 25, 1024};
    for (unsigned i = 0; i < sizeof(depths) / sizeof(depths[0]); ++i) {
        unsigned n = depths[i]; memset(deep, '[', n); deep[n] = '0'; memset(deep + n + 1, ']', n); deep[n * 2 + 1] = '\0';
        cJSON *value = ptc_update_parse_json(deep);
        assert((value != NULL) == (n == 24)); cJSON_Delete(value);
    }
    char wide[4096] = "{";
    for (int i = 0; i < 129; ++i) {
        char member[32]; snprintf(member, sizeof(member), "%s\"key%d\":0", i ? "," : "", i); strcat(wide, member);
    }
    strcat(wide, "}"); assert(!ptc_update_parse_json(wide));
    cJSON *quoted = ptc_update_parse_json("{\"text\":\"[]{}\\\"[]{}\"}");
    assert(quoted); cJSON_Delete(quoted);
    assert(ptc_update_url_allowed(PTC_UPDATE_REPO_URL));
    assert(ptc_update_url_for("https://raw.giteeusercontent.com/selfuppen/nx-playwise/raw/update-feed/updates.json?signature=a", 0, false, true));
    assert(!ptc_update_url_for(PTC_UPDATE_FALLBACK_URL, 0, false, true));
    const char *gitee_redirects[] = {
        "https://gitee.com/selfuppen/nx-playwise/attach_files/3580057/download/playwise-3.0.2.zip",
        "https://foruda.gitee.com/attach_file/1793690895109930364/playwise-3.0.2.zip?token=test&ts=1&attname=a.zip"
    };
    for (unsigned i = 0; i < sizeof(gitee_redirects) / sizeof(gitee_redirects[0]); ++i) {
        assert(ptc_update_url_for(gitee_redirects[i], 0, true, true));
        assert(!ptc_update_url_for(gitee_redirects[i], 0, true, false));
        assert(!ptc_update_url_for(gitee_redirects[i], 1, true, true));
        assert(!ptc_update_url_for(gitee_redirects[i], 0, false, true));
    }
    assert(!ptc_update_url_allowed("https://foruda.gitee.com.evil/attach_file/1/a.zip"));
    assert(!ptc_update_url_allowed("https://foruda.gitee.com/other/1/a.zip"));
    assert(!ptc_update_url_allowed("https://foruda.gitee.com/attach_file/../other/a.zip"));
    assert(!ptc_update_url_allowed("https://gitee.com/selfuppen/other/attach_files/1/download/a.zip"));
    assert(!ptc_update_url_for("https://gitee.com/selfuppen/other/releases/download/v1/a.zip", 0, true, false));
    assert(!ptc_update_url_allowed("https://gitee.com.evil/selfuppen/nx-playwise/releases/download/v1/a.zip"));
    assert(!ptc_update_url_allowed("https://gitee.com@evil/selfuppen/nx-playwise/releases/download/v1/a.zip"));
    assert(!ptc_update_url_allowed("https://gitee.com/selfuppen/nx-playwise/releases/download/../../other"));
    assert(!ptc_update_url_allowed("https://gitee.com/attachments/download/%2e%2e/other"));
    assert(!ptc_update_url_allowed("http://gitee.com/selfuppen/nx-playwise/raw/update-feed/updates.json"));
    assert(!ptc_update_url_allowed("https://download.nswiki.cn.evil/a"));
    assert(!ptc_update_url_allowed("http://download.nswiki.cn/a"));
    assert(!ptc_update_archive_path("switch/playwise/../state.json", false));
    assert(!ptc_update_archive_path("switch/playwise/state.json", false));
    assert(!ptc_update_archive_path("C:/evil", false));
    assert(!ptc_update_archive_path("switch\\playwise\\pctc.nro", false));
    assert(ptc_update_archive_path("switch/playwise/pctc.nro", false));
    assert(ptc_update_archive_path("switch/playwise/inbox/pending/", true));
}

int main(void)
{
    versions();
    Fixture *f = malloc(sizeof(*f)); assert(f); PtcUpdateJournal j, reopened;
    fixture(f, &j); PtcUpdateIo ops = io(f);
    j.requires_reboot = true;
    {
        ProgressLog plog;
        memset(&plog, 0, sizeof(plog));
        plog.f = f;
        PtcUpdateIo p_ops = {&plog, log_hash, log_exists, log_copy, log_publish, log_remove,
                             log_read, log_write, log_commit, NULL, log_claim, record_progress};
        assert(ptc_update_prepare(&p_ops, &j));
        assert(ptc_update_install(&p_ops, &j));
        assert(plog.count[1] == PTC_UPDATE_FILE_COUNT && plog.last_step[1] == PTC_UPDATE_FILE_COUNT && plog.last_total[1] == PTC_UPDATE_FILE_COUNT);
        assert(plog.count[2] == PTC_UPDATE_FILE_COUNT && plog.last_step[2] == PTC_UPDATE_FILE_COUNT && plog.last_total[2] == PTC_UPDATE_FILE_COUNT);
        assert(ptc_update_files_match(&p_ops, &j, true));
        assert(ptc_update_journal_load(&p_ops, &reopened));
        assert(ptc_update_rollback(&p_ops, &reopened));
        assert(plog.count[3] == PTC_UPDATE_FILE_COUNT && plog.last_step[3] == PTC_UPDATE_FILE_COUNT && plog.last_total[3] == PTC_UPDATE_FILE_COUNT);
        assert(ptc_update_files_match(&p_ops, &reopened, false));
    }
    fixture(f, &j);
    j.requires_reboot = true;
    assert(ptc_update_prepare(&ops, &j)); assert(ptc_update_install(&ops, &j));
    assert(ptc_update_files_match(&ops, &j, true)); unsigned operations = f->calls;
    assert(ptc_update_journal_load(&ops, &reopened)); assert(!strcmp(reopened.phase, "files_installed"));
    assert(reopened.requires_reboot);
    assert(ptc_update_journal_overlay_changed(&reopened));
    assert(ptc_update_journal_net_changed(&reopened));
    {
        PtcUpdateJournal unchanged = reopened;
        int ovl_idx = ptc_update_asset_index("switch/.overlays/playwise.ovl");
        int net_idx = ptc_update_asset_index("atmosphere/contents/4200000000BD2301/exefs.nsp");
        assert(ovl_idx >= 0 && net_idx >= 0);
        strcpy(unchanged.files[ovl_idx].before_sha256, unchanged.files[ovl_idx].after_sha256);
        assert(!ptc_update_journal_overlay_changed(&unchanged));
        unchanged.files[ovl_idx].existed = false;
        assert(ptc_update_journal_overlay_changed(&unchanged));
        strcpy(unchanged.files[net_idx].before_sha256, unchanged.files[net_idx].after_sha256);
        assert(!ptc_update_journal_net_changed(&unchanged));
        unchanged.files[net_idx].existed = false;
        assert(ptc_update_journal_net_changed(&unchanged));
        unchanged.legacy_files = true;
        assert(!ptc_update_journal_net_changed(&unchanged));
    }
    {
        PtcUpdateJournal j_net = reopened;
        int net_idx = ptc_update_asset_index("atmosphere/contents/4200000000BD2301/exefs.nsp");
        assert(net_idx >= 0);
        j_net.requires_reboot = false;
        assert(!ptc_update_requires_reboot(false, true, &j_net, false));
        assert(ptc_update_requires_reboot(false, true, &j_net, true));
        assert(!ptc_update_requires_reboot(false, false, &j_net, true));
        assert(ptc_update_requires_reboot(true, false, NULL, false));
        j_net.requires_reboot = true;
        assert(ptc_update_requires_reboot(false, true, &j_net, false));
        j_net.requires_reboot = false;
        strcpy(j_net.files[net_idx].before_sha256, j_net.files[net_idx].after_sha256);
        assert(!ptc_update_requires_reboot(false, true, &j_net, true));
    }
    assert(ptc_update_rollback(&ops, &reopened)); assert(ptc_update_files_match(&ops, &reopened, false)); untouched(f);
    char prior_text[PTC_UPDATE_JOURNAL_LIMIT];
    assert(read_file(f, "switch/playwise/updates/active.json", prior_text, sizeof(prior_text)));
    {
        /* Verify journal v1 (13 legacy assets) remains readable for recovery/history. */
        cJSON *v1 = ptc_update_parse_json(prior_text);
        cJSON *v1_files = cJSON_CreateArray();
        assert(v1 && v1_files);
        assert(cJSON_ReplaceItemInObjectCaseSensitive(v1, "version", cJSON_CreateNumber(1)));
        assert(cJSON_ReplaceItemInObjectCaseSensitive(v1, "next_file", cJSON_CreateNumber(PTC_UPDATE_LEGACY_FILE_COUNT)));
        for (int i = 0; i < PTC_UPDATE_LEGACY_FILE_COUNT; ++i) {
            int cur_idx = ptc_update_asset_index(ptc_update_legacy_files[i]);
            assert(cur_idx >= 0);
            cJSON *entry = cJSON_Duplicate(cJSON_GetArrayItem(cJSON_GetObjectItemCaseSensitive(v1, "files"), cur_idx), true);
            assert(entry);
            cJSON_AddItemToArray(v1_files, entry);
        }
        assert(cJSON_ReplaceItemInObjectCaseSensitive(v1, "files", v1_files));
        char *v1_text = cJSON_PrintUnformatted(v1);
        PtcUpdateJournal parsed_v1;
        assert(v1_text && ptc_update_journal_parse(v1_text, &parsed_v1));
        assert(parsed_v1.legacy_files && ptc_update_journal_file_count(&parsed_v1) == PTC_UPDATE_LEGACY_FILE_COUNT);
        assert(!ptc_update_journal_net_changed(&parsed_v1));
        free(v1_text); cJSON_Delete(v1);
    }
    {
        /* First-time upgrade from a 13-asset install where LAN files do not exist yet. */
        fixture(f, &j);
        int net_idx = ptc_update_asset_index("atmosphere/contents/4200000000BD2301/exefs.nsp");
        int web_idx = ptc_update_asset_index("switch/playwise/web/index.html.gz");
        assert(net_idx >= 0 && web_idx >= 0);
        assert(remove_file(f, ptc_update_files[net_idx]));
        assert(remove_file(f, ptc_update_files[web_idx]));
        assert(write_file(f, "atmosphere/contents/4200000000BD2301/flags/boot2.flag", ""));
        assert(write_file(f, "switch/playwise/remote.json", "{\"lan_enabled\":true}"));
        assert(ptc_update_prepare(&ops, &j));
        assert(!j.files[net_idx].existed && !j.files[web_idx].existed);
        assert(ptc_update_install(&ops, &j));
        assert(ptc_update_journal_net_changed(&j));
        assert(exists(f, ptc_update_files[net_idx]) && exists(f, ptc_update_files[web_idx]));
        assert(exists(f, "atmosphere/contents/4200000000BD2301/flags/boot2.flag"));
        assert(exists(f, "switch/playwise/remote.json"));
        assert(ptc_update_rollback(&ops, &j));
        assert(!exists(f, ptc_update_files[net_idx]) && !exists(f, ptc_update_files[web_idx]));
        assert(exists(f, "atmosphere/contents/4200000000BD2301/flags/boot2.flag"));
        assert(exists(f, "switch/playwise/remote.json"));
        untouched(f);
    }
    {
        cJSON *bad_reboot = ptc_update_parse_json(prior_text);
        assert(bad_reboot && cJSON_ReplaceItemInObjectCaseSensitive(bad_reboot, "requires_reboot", cJSON_CreateNumber(1)));
        char *bad_text = cJSON_PrintUnformatted(bad_reboot);
        PtcUpdateJournal parsed_bad;
        assert(bad_text && !ptc_update_journal_parse(bad_text, &parsed_bad));
        free(bad_text); cJSON_Delete(bad_reboot);
    }
    cJSON *prior = ptc_update_parse_json(prior_text);
    assert(prior && cJSON_ReplaceItemInObjectCaseSensitive(prior, "transaction_id", cJSON_CreateString("ffffffffffffffffffffffffffffffff")));
    char *prior_json = cJSON_PrintUnformatted(prior); assert(prior_json); cJSON_Delete(prior);
    for (unsigned previous = 0; previous < 2; ++previous) for (unsigned fail = 1; fail <= operations + 32; ++fail) {
        fixture(f, &j); f->fail = fail;
        if (previous) { f->fail = 0; assert(write_file(f, "switch/playwise/updates/active.json", prior_json)); f->calls = 0; f->fail = fail; }
        bool prepared = ptc_update_prepare(&ops, &j);
        bool installed = prepared && ptc_update_install(&ops, &j);
        f->fail = 0;
        if (!installed) {
            if (ptc_update_journal_load(&ops, &reopened) && !strcmp(reopened.transaction_id, j.transaction_id)) assert(ptc_update_rollback(&ops, &reopened));
            previous_programs(f);
        }
        untouched(f);
    }
    free(prior_json);
    fixture(f, &j); assert(ptc_update_prepare(&ops, &j)); assert(ptc_update_install(&ops, &j));
    unsigned start = f->calls; assert(ptc_update_rollback(&ops, &j)); unsigned rollback_ops = f->calls - start;
    for (unsigned fail = 1; fail <= rollback_ops; ++fail) {
        fixture(f, &j); assert(ptc_update_prepare(&ops, &j)); assert(ptc_update_install(&ops, &j));
        f->fail = f->calls + fail; (void)ptc_update_rollback(&ops, &j); f->fail = 0;
        assert(ptc_update_journal_load(&ops, &reopened));
        if (strcmp(reopened.phase, "rolled_back")) assert(ptc_update_rollback(&ops, &reopened));
        assert(ptc_update_files_match(&ops, &reopened, false)); untouched(f);
    }
    fixture(f, &j); assert(ptc_update_prepare(&ops, &j)); assert(ptc_update_install(&ops, &j));
    assert(write_file(f, ptc_update_files[0], "external-change"));
    assert(!ptc_update_rollback(&ops, &j));
    fixture(f, &j);
    char changed[384]; assert(ptc_update_path(changed, sizeof(changed), &j, "stage", 0));
    assert(write_file(f, changed, "changed-after-download"));
    assert(!ptc_update_prepare(&ops, &j) && !ptc_update_prepare(&ops, &j));
    assert(!exists(f, "switch/playwise/updates/install.lock"));
    previous_programs(f); untouched(f);
    fixture(f, &j); j.files[0].after_sha256[0] = '\0';
    assert(!ptc_update_prepare(&ops, &j)); previous_programs(f); untouched(f);
    assert(write_file(f, "switch/playwise/updates/active.json", "{\"version\":9}"));
    assert(!ptc_update_journal_load(&ops, &reopened));
    free(f); puts("PASS online update versions, store parsing, path policy, every install/rollback I/O failure, readback and live-data preservation");
    return 0;
}
