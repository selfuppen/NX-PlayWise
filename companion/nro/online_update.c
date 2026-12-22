#include "online_update.h"
#include "../../platform/calendar_store.h"
#include "../hot_reload_guard.h"
#include "../../common/version.h"
#include "../../common/crypto/sha256.h"
#include "release_manifest.h"
#include "update_ca.h"
#include <curl/curl.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <sys/stat.h>
#include <stddef.h>
#ifdef _WIN32
#include <direct.h>
#define mkdir(path, mode) _mkdir(path)
#endif

_Static_assert(offsetof(PtcOnlineUpdater, fs) == 0, "PtcOnlineUpdater.fs must be at offset 0 for progress callback");

static void update_install_progress(void *ctx, unsigned step, unsigned total, unsigned stage)
{
    PtcOnlineUpdater *u = (PtcOnlineUpdater *)ctx;
    if (!u) return;
    atomic_store_explicit(&u->progress_stage, stage + 1u, memory_order_relaxed);
    atomic_store_explicit(&u->progress_step, step, memory_order_relaxed);
    atomic_store_explicit(&u->progress_total, total, memory_order_relaxed);
}

typedef struct { PtcOnlineUpdater *u; FILE *file; char *text; size_t used, limit, headers, skipped; bool redirect; } Download;

static void network_record(PtcOnlineUpdater *u, bool worker_ok)
{
    /* This is a bounded latest-worker snapshot, not an append-only wire log.
       Collectors freeze its bytes before another check; URLs/bodies stay out. */
    if (u->job > 2 || !u->fs.io.write || !u->fs.io.commit) return;
    int saved_errno = errno, saved_fs_errno = u->fs.last_errno;
    uint32_t saved_fs_result = u->fs.last_result;
    cJSON *o = cJSON_CreateObject(); if (!o) { errno = saved_errno; return; }
    PtcUpdateNetworkEvidence *n = &u->network;
    cJSON_AddNumberToObject(o, "schema_version", 2);
    cJSON_AddStringToObject(o, "kind", "online_update_network");
    cJSON_AddStringToObject(o, "observation_id", n->observation_id);
    cJSON_AddStringToObject(o, "nro_release_id", PLAYWISE_BUILD_RELEASE_ID);
    cJSON_AddStringToObject(o, "operation", u->job == 1 ? "check" : "download");
    char ticks[32]; snprintf(ticks, sizeof(ticks), "%llu", (unsigned long long)n->begin_ns);
    cJSON_AddStringToObject(o, "begin_ns", ticks);
    snprintf(ticks, sizeof(ticks), "%llu", (unsigned long long)armTicksToNs(armGetSystemTick()));
    cJSON_AddStringToObject(o, "end_ns", ticks);
    cJSON_AddBoolToObject(o, "worker_ok", worker_ok);
    cJSON_AddNumberToObject(o, "worker_status", u->status);
    cJSON_AddNumberToObject(o, "error", u->error);
    cJSON_AddBoolToObject(o, "cancel_seen", atomic_load(&u->cancel));
    cJSON_AddStringToObject(o, "initialization_stage", n->initialization_stage ? n->initialization_stage : "worker_not_entered");
    cJSON_AddBoolToObject(o, "thread_error_available", n->thread_error_available);
    cJSON_AddNumberToObject(o, "thread_error_result", n->thread_error_result);
    cJSON_AddStringToObject(o, "thread_error_stage", n->thread_error_stage ? n->thread_error_stage : "none");
    cJSON_AddBoolToObject(o, "socket_attempted", n->socket_attempted);
    cJSON_AddNumberToObject(o, "socket_result", n->socket_result);
    cJSON_AddBoolToObject(o, "nifm_attempted", n->nifm_attempted);
    cJSON_AddNumberToObject(o, "nifm_result", n->nifm_result);
    cJSON_AddBoolToObject(o, "curl_global_attempted", n->curl_global_attempted);
    cJSON_AddNumberToObject(o, "curl_global_result", (double)n->curl_global_result);
    cJSON_AddStringToObject(o, "curl_version", n->curl_version);
    cJSON_AddStringToObject(o, "tls_backend", n->tls_backend);
    cJSON *sources = cJSON_AddArrayToObject(o, "sources");
    for (unsigned i = 0; sources && i < 2; ++i) {
        const PtcUpdateNetworkSource *a = &n->sources[i];
        cJSON *item = cJSON_CreateObject(); if (!item) continue;
        cJSON_AddItemToArray(sources, item);
        cJSON_AddStringToObject(item, "source", i ? "github" : "gitee");
        cJSON_AddBoolToObject(item, "attempted", a->attempted);
        cJSON_AddStringToObject(item, "stage", a->stage ? a->stage : "not_attempted");
        cJSON_AddNumberToObject(item, "transfers", a->transfers);
        cJSON_AddBoolToObject(item, "curl_result_available", a->curl_result_available);
        cJSON_AddNumberToObject(item, "curl_result", (double)a->curl_result);
        cJSON_AddBoolToObject(item, "http_status_available", a->http_status_available);
        cJSON_AddNumberToObject(item, "http_status", (double)a->http_status);
        cJSON_AddBoolToObject(item, "os_errno_available", a->os_errno_available);
        cJSON_AddNumberToObject(item, "os_errno", (double)a->os_errno);
        cJSON_AddBoolToObject(item, "tls_verify_result_available", a->tls_verify_result_available);
        cJSON_AddNumberToObject(item, "tls_verify_result", (double)a->tls_verify_result);
        cJSON_AddBoolToObject(item, "ca_import_attempted", a->ca_import_attempted);
        cJSON_AddNumberToObject(item, "ca_import_result", a->ca_import_result);
        cJSON_AddNumberToObject(item, "received_bytes", (double)a->received);
        cJSON_AddBoolToObject(item, "fetched", a->fetched);
        cJSON_AddBoolToObject(item, "metadata_valid_available", a->metadata_valid_available);
        cJSON_AddBoolToObject(item, "metadata_valid", a->metadata_valid);
    }
    char *text = cJSON_PrintUnformatted(o);
    if (text && strlen(text) <= 4096 && u->fs.io.write(&u->fs,
            "switch/playwise/support/update-network.json", text)) (void)u->fs.io.commit(&u->fs);
    free(text); cJSON_Delete(o);
    u->fs.last_errno = saved_fs_errno; u->fs.last_result = saved_fs_result; errno = saved_errno;
}

static size_t header(void *data, size_t size, size_t count, void *ctx)
{
    Download *d = ctx;
    if (count && size > SIZE_MAX / count) return 0;
    size_t bytes = size * count;
    if (bytes > 65536u - d->headers) return 0;
    d->headers += bytes;
    if (bytes > 5 && !memcmp(data, "HTTP/", 5)) {
        char line[128]; size_t n = bytes < sizeof(line) - 1 ? bytes : sizeof(line) - 1;
        memcpy(line, data, n); line[n] = '\0'; long status;
        if (sscanf(line, "HTTP/%*s %ld", &status) != 1) return 0;
        d->redirect = status >= 300 && status < 400;
    }
    return bytes;
}

static size_t receive(void *data, size_t size, size_t count, void *ctx)
{
    Download *d = ctx;
    if (count && size > SIZE_MAX / count) return 0;
    size_t bytes = size * count;
    if (d->redirect) {
        if (bytes > 65536u - d->skipped || atomic_load(&d->u->cancel)) return 0;
        d->skipped += bytes; return bytes;
    }
    if (atomic_load(&d->u->cancel)) return 0;
    if (bytes > d->limit - d->used) {
        if (d->file) d->u->error = PTC_UPDATE_ERROR_PACKAGE;
        return 0;
    }
    if (d->file) {
        if (((d->used + bytes) >> 20) != (d->used >> 20) && !ptc_update_fs_space(&d->u->fs, bytes + 8u * 1024u * 1024u)) { d->u->error = PTC_UPDATE_ERROR_STORAGE; return 0; }
        if (fwrite(data, 1, bytes, d->file) != bytes) { d->u->error = PTC_UPDATE_ERROR_STORAGE; return 0; }
    }
    else { memcpy(d->text + d->used, data, bytes); d->text[d->used + bytes] = '\0'; }
    d->used += bytes; atomic_store(&d->u->progress, d->used);
    return bytes;
}

static int progress(void *ctx, curl_off_t total, curl_off_t now, curl_off_t upload_total, curl_off_t uploaded)
{
    PtcOnlineUpdater *u = ctx;
    (void)total; (void)now; (void)upload_total; (void)uploaded;
    return atomic_load(&u->cancel) ? 1 : 0;
}

static CURLcode import_update_ca(CURL *curl, void *context, void *userdata)
{
    (void)curl;
    PtcUpdateNetworkSource *a = userdata;
    a->ca_import_attempted = true;
    /* The pinned native backend passes SslContext*, not an OpenSSL context.
       The system store remains active; only this connection gains the fixed CA. */
    a->ca_import_result = sslContextImportServerPki(context, ptc_update_certum_ca,
        sizeof(ptc_update_certum_ca), SslCertificateFormat_Der, NULL);
    return R_SUCCEEDED(a->ca_import_result) ? CURLE_OK : CURLE_SSL_CACERT_BADFILE;
}

static bool fetch(PtcOnlineUpdater *u, const char *initial, Download *d, unsigned source)
{
    PtcUpdateNetworkSource *a = &u->network.sources[source];
    a->attempted = true; a->stage = "curl_easy_init";
    char url[4096]; snprintf(url, sizeof(url), "%s", initial);
    CURL *curl = curl_easy_init(); if (!curl) return false;
    bool ok = false;
    if (!source && (strcmp(u->network.tls_backend, "libnx") ||
            curl_easy_setopt(curl, CURLOPT_SSL_CTX_FUNCTION, import_update_ca) != CURLE_OK ||
            curl_easy_setopt(curl, CURLOPT_SSL_CTX_DATA, a) != CURLE_OK)) {
        a->stage = "ca_setup_failed";
        curl_easy_cleanup(curl); return false;
    }
    u64 started = armGetSystemTick(); unsigned timeout = d->file ? 180 : 20;
    for (int redirects = 0; redirects <= 3 && !atomic_load(&u->cancel) && ptc_update_url_for(url, source, d->file != NULL, redirects > 0); ++redirects) {
        if (d->file && (d->used || fseek(d->file, 0, SEEK_SET))) break;
        d->used = d->headers = d->skipped = 0; d->redirect = false;
        uint64_t elapsed = armTicksToNs(armGetSystemTick() - started) / UINT64_C(1000000000);
        if (elapsed >= timeout) { a->stage = "deadline"; break; }
        curl_easy_setopt(curl, CURLOPT_URL, url);
        curl_easy_setopt(curl, CURLOPT_PROTOCOLS, (long)CURLPROTO_HTTPS);
        curl_easy_setopt(curl, CURLOPT_REDIR_PROTOCOLS, (long)CURLPROTO_HTTPS);
        curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 0L);
        curl_easy_setopt(curl, CURLOPT_SSL_VERIFYPEER, 1L);
        curl_easy_setopt(curl, CURLOPT_SSL_VERIFYHOST, 2L);
        curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, 8L);
        curl_easy_setopt(curl, CURLOPT_TIMEOUT, (long)(timeout - elapsed));
        curl_easy_setopt(curl, CURLOPT_LOW_SPEED_LIMIT, 1L);
        curl_easy_setopt(curl, CURLOPT_LOW_SPEED_TIME, 15L);
        curl_easy_setopt(curl, CURLOPT_NOSIGNAL, 1L);
        curl_easy_setopt(curl, CURLOPT_USERAGENT, "NX-PlayWise/" PLAYWISE_VERSION);
        curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, receive);
        curl_easy_setopt(curl, CURLOPT_WRITEDATA, d);
        curl_easy_setopt(curl, CURLOPT_HEADERFUNCTION, header);
        curl_easy_setopt(curl, CURLOPT_HEADERDATA, d);
        curl_easy_setopt(curl, CURLOPT_XFERINFOFUNCTION, progress);
        curl_easy_setopt(curl, CURLOPT_XFERINFODATA, u);
        curl_easy_setopt(curl, CURLOPT_NOPROGRESS, 0L);
        ++a->transfers;
        u->network_result = (unsigned long)curl_easy_perform(curl);
        a->curl_result_available = true; a->curl_result = u->network_result;
        a->received = d->used;
        long response = 0;
        a->http_status_available = curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &response) == CURLE_OK;
        a->http_status = response;
        a->os_errno_available = curl_easy_getinfo(curl, CURLINFO_OS_ERRNO, &a->os_errno) == CURLE_OK;
        a->tls_verify_result_available = curl_easy_getinfo(curl, CURLINFO_SSL_VERIFYRESULT, &a->tls_verify_result) == CURLE_OK;
        if (u->network_result != CURLE_OK) { a->stage = "transfer_failed"; break; }
        a->stage = "http";
        if (response == 200) { a->stage = "response_received"; ok = true; break; }
        char *redirect = NULL;
        if (response < 300 || response >= 400 || curl_easy_getinfo(curl, CURLINFO_REDIRECT_URL, &redirect) != CURLE_OK ||
            !redirect || !ptc_update_url_for(redirect, source, d->file != NULL, true) || strlen(redirect) >= sizeof(url)) {
            if (response >= 300 && response < 400) a->stage = "redirect_rejected";
            break;
        }
        /* Never append a redirect response body to the package. */
        if (d->file && d->used) break;
        strcpy(url, redirect);
    }
    a->fetched = ok;
    curl_easy_cleanup(curl); return ok;
}

static bool network_job(PtcOnlineUpdater *u)
{
    PtcUpdateNetworkEvidence *n = &u->network;
    n->initialization_stage = "socket_initialize"; n->socket_attempted = true;
    n->socket_result = socketInitializeDefault();
    bool sockets = R_SUCCEEDED(n->socket_result);
    bool nifm = false, curl = false;
    if (sockets) {
        n->initialization_stage = "nifm_initialize"; n->nifm_attempted = true;
        n->nifm_result = nifmInitialize(NifmServiceType_User);
        nifm = R_SUCCEEDED(n->nifm_result);
    }
    if (nifm) {
        n->initialization_stage = "curl_global_init"; n->curl_global_attempted = true;
        n->curl_global_result = (unsigned long)curl_global_init(CURL_GLOBAL_DEFAULT);
        curl = n->curl_global_result == CURLE_OK;
    }
    if (curl) {
        n->initialization_stage = "complete";
        curl_version_info_data *version = curl_version_info(CURLVERSION_NOW);
        if (version) {
            snprintf(n->curl_version, sizeof(n->curl_version), "%s", version->version ? version->version : "");
            snprintf(n->tls_backend, sizeof(n->tls_backend), "%s", version->ssl_version ? version->ssl_version : "");
        }
    }
    bool ok = false;
    if (curl && !atomic_load(&u->cancel) && u->job == PTC_ONLINE_JOB_CALENDAR) {
        char *text = calloc(1, PTC_UPDATE_METADATA_LIMIT + 1);
        char root[768];
        Download d = {u, NULL, text, 0, PTC_UPDATE_METADATA_LIMIT, 0, 0, false};
        const char *urls[] = {PTC_UPDATE_REPO_URL, PTC_UPDATE_FALLBACK_URL};
        int imported = -1;
        if (ptc_update_fs_path(&u->fs, "switch/playwise", root, sizeof(root))) {
            for (unsigned source = 0; text && source < 2 && !atomic_load(&u->cancel); ++source) {
                if (!fetch(u, urls[source], &d, source) || atomic_load(&u->cancel) ||
                    memchr(text, '\0', d.used)) continue;
                cJSON *json = ptc_update_parse_json(text);
                if (!json) continue;
                imported = ptc_calendar_import_published(u->fs.storage, root, json);
                cJSON_Delete(json);
                if (imported != -1) break;
            }
        }
        ok = imported >= 0;
        u->calendar_status = !ok ? PTC_UPDATE_FAILED :
            (imported ? PTC_UPDATE_COMPLETED : PTC_UPDATE_CURRENT);
        free(text);
    } else if (curl && !atomic_load(&u->cancel) && u->job == 1) {
        char *text = calloc(1, PTC_UPDATE_METADATA_LIMIT + 1);
        Download d = {u, NULL, text, 0, PTC_UPDATE_METADATA_LIMIT, 0, 0, false};
        const char *urls[] = {PTC_UPDATE_REPO_URL, PTC_UPDATE_FALLBACK_URL};
        memset(&u->feed, 0, sizeof(u->feed)); memset(&u->offer, 0, sizeof(u->offer)); u->source = 0;
        for (unsigned source = 0; text && source < 2 && !atomic_load(&u->cancel); ++source) {
            text[0] = 0; d.used = 0; atomic_store(&u->progress, 0);
            ok = fetch(u, urls[source], &d, source);
            if (ok) {
                ok = !memchr(text, '\0', d.used) && ptc_update_feed_parse(text, &u->feed);
                n->sources[source].metadata_valid_available = true;
                n->sources[source].metadata_valid = ok;
                n->sources[source].stage = ok ? "metadata_valid" : "metadata_parse";
                if (!ok) u->error = PTC_UPDATE_ERROR_PACKAGE;
            }
            if (ok) { u->source = source + 1; u->error = PTC_UPDATE_ERROR_NONE; break; }
        }
        if (ok) {
            ok = ptc_update_feed_select(&u->feed, u->stable_only, &u->offer);
            u->status = ptc_update_offer_status(&u->offer, PLAYWISE_VERSION, u->stable_only);
        }
        free(text);
    } else if (curl && !atomic_load(&u->cancel) && u->job == 2) {
        char relative[160], path[768];
        snprintf(relative, sizeof(relative), "switch/playwise/updates/%s/download.zip", u->journal.transaction_id);
        ok = ptc_update_fs_path(&u->fs, relative, path, sizeof(path)) && !u->fs.io.exists(&u->fs, relative) &&
            ptc_update_fs_space(&u->fs, 8u * 1024u * 1024u) && ptc_update_fs_mkdirs(path);
        if (!ok) u->error = PTC_UPDATE_ERROR_STORAGE;
        bool prepared = ok; ok = false;
        const char *urls[] = {u->offer.gitee_url, u->offer.github_url};
        for (unsigned source = 0; prepared && source < 2 && !atomic_load(&u->cancel); ++source) {
            if (!ptc_update_url_for(urls[source], source, true, false)) { u->error = PTC_UPDATE_ERROR_PACKAGE; break; }
            /* Truncate our own partial download before trying the identical fallback asset. */
            FILE *file = fopen(path, "wb");
            if (!file) { u->error = PTC_UPDATE_ERROR_STORAGE; break; }
            Download d = {u, file, NULL, 0, u->offer.size_bytes, 0, 0, false};
            atomic_store(&u->progress, 0); u->source = source + 1;
            ok = fetch(u, urls[source], &d, source);
            if (fclose(file)) { u->error = PTC_UPDATE_ERROR_STORAGE; ok = false; }
            if (ok || u->error) break;
        }
        if (ok) {
            ok = u->fs.io.commit(&u->fs);
            if (!ok) u->error = PTC_UPDATE_ERROR_STORAGE;
            else {
                atomic_store_explicit(&u->progress_stage, 1u, memory_order_relaxed);
                atomic_store_explicit(&u->progress_step, 0u, memory_order_relaxed);
                atomic_store_explicit(&u->progress_total, PTC_UPDATE_FILE_COUNT, memory_order_relaxed);
                ok = ptc_online_update_package(u);
                if (!ok && !u->error) u->error = PTC_UPDATE_ERROR_PACKAGE;
            }
        }
        if (ok) u->status = PTC_UPDATE_BACKUP_PENDING;
    }
    if (curl) curl_global_cleanup();
    if (nifm) nifmExit();
    if (sockets) socketExit();
    return ok;
}

static void worker(void *ctx)
{
    PtcOnlineUpdater *u = ctx;
    bool ok;
    if (u->job == PTC_ONLINE_JOB_CALENDAR) {
        if (!network_job(u)) u->calendar_status = PTC_UPDATE_FAILED;
        if (atomic_load(&u->cancel)) u->calendar_status = PTC_UPDATE_CANCELED;
        atomic_store_explicit(&u->done, true, memory_order_release);
        return;
    }
    if (u->job <= 2) ok = network_job(u);
    else if (u->job == 3) {
        ok = ptc_update_prepare(&u->fs.io, &u->journal) && ptc_update_install(&u->fs.io, &u->journal);
        if (ok) u->status = PTC_UPDATE_AWAITING_REOPEN;
        else {
            PtcUpdateJournal persisted;
            if (ptc_update_journal_load(&u->fs.io, &persisted) &&
                !strcmp(persisted.transaction_id, u->journal.transaction_id) && ptc_online_update_can_recover(u)) {
                u->journal = persisted;
                if (ptc_update_rollback(&u->fs.io, &u->journal)) {
                    u->error = PTC_UPDATE_ERROR_STORAGE; u->status = PTC_UPDATE_FAILED;
                    network_record(u, false);
                    (void)ptc_online_update_record(u, "failed"); atomic_store(&u->done, true); return;
                }
            }
        }
    } else {
        unsigned total = ptc_update_journal_file_count(&u->journal);
        atomic_store_explicit(&u->progress_stage, 4u, memory_order_relaxed);
        atomic_store_explicit(&u->progress_step, 0u, memory_order_relaxed);
        atomic_store_explicit(&u->progress_total, total, memory_order_relaxed);
        ok = ptc_update_rollback(&u->fs.io, &u->journal);
        if (ok) u->status = PTC_UPDATE_CANCELED;
    }
    if (u->job <= 2 && atomic_load(&u->cancel)) ok = false;
    if (!ok) {
        if (!u->error) u->error = u->job <= 2 ? PTC_UPDATE_ERROR_NETWORK : PTC_UPDATE_ERROR_STORAGE;
        u->status = atomic_load(&u->cancel) ? PTC_UPDATE_CANCELED :
            (u->error == 2 ? PTC_UPDATE_MANUAL_REQUIRED : (u->job >= 3 ? PTC_UPDATE_RECOVERY_REQUIRED : PTC_UPDATE_FAILED));
    }
    if (u->status == PTC_UPDATE_CANCELED) u->error = PTC_UPDATE_ERROR_NONE;
    if (u->job <= 2) network_record(u, ok);
    if (u->job >= 2) (void)ptc_online_update_record(u, u->status == PTC_UPDATE_BACKUP_PENDING ? "verified" :
        (u->status == PTC_UPDATE_AWAITING_REOPEN ? "installed" : (u->status == PTC_UPDATE_CANCELED ? "canceled" : "failed")));
    atomic_store_explicit(&u->done, true, memory_order_release);
}

bool ptc_online_update_record(PtcOnlineUpdater *u, const char *state)
{
    if (!ptc_update_hex(u->journal.transaction_id, 32)) return false;
    cJSON *o = cJSON_CreateObject(); if (!o) return false;
    cJSON_AddNumberToObject(o, "version", 1);
    cJSON_AddStringToObject(o, "transaction_id", u->journal.transaction_id);
    cJSON_AddStringToObject(o, "source_release_id", u->journal.source_release_id);
    cJSON_AddStringToObject(o, "request_id", u->journal.request_id);
    cJSON_AddStringToObject(o, "target_version", u->journal.target_version[0] ? u->journal.target_version : u->offer.version);
    cJSON_AddStringToObject(o, "state", state);
    cJSON_AddStringToObject(o, "download_source", u->source == 2 ? "github" : (u->source == 1 ? "gitee" : "unknown"));
    cJSON_AddNumberToObject(o, "created_at", (double)u->journal.created_at);
    cJSON_AddNumberToObject(o, "error", u->error);
    cJSON_AddNumberToObject(o, "curl_result", (double)u->network_result);
    cJSON_AddNumberToObject(o, "io_errno", u->fs.last_errno);
    cJSON_AddNumberToObject(o, "io_result", u->fs.last_result);
    char path[160]; snprintf(path, sizeof(path), "switch/playwise/updates/%s/download.json", u->journal.transaction_id);
    char *text = cJSON_PrintUnformatted(o);
    bool ok = text && u->fs.io.write(&u->fs, path, text) && u->fs.io.commit(&u->fs);
    free(text); cJSON_Delete(o); return ok;
}

void ptc_online_update_init(PtcOnlineUpdater *u, PtcStorage *storage) { ptc_online_update_init_at(u, storage, "sdmc:"); }

void ptc_online_update_init_at(PtcOnlineUpdater *u, PtcStorage *storage, const char *root)
{
    memset(u, 0, sizeof(*u));
    atomic_init(&u->cancel, false); atomic_init(&u->done, false); atomic_init(&u->progress, 0);
    atomic_init(&u->progress_stage, 0); atomic_init(&u->progress_step, 0); atomic_init(&u->progress_total, 0);
    ptc_update_fs_init(&u->fs, root, storage);
    u->fs.io.on_progress = update_install_progress;
    if (u->fs.io.exists(&u->fs, "switch/playwise/updates/active.json")) {
        if (!ptc_update_journal_load(&u->fs.io, &u->journal)) u->status = PTC_UPDATE_RECOVERY_REQUIRED;
        else if (!strcmp(u->journal.phase, "files_installed")) {
            u->status = ptc_update_files_match(&u->fs.io, &u->journal, true)
                ? (!strcmp(u->journal.target_release_id, PLAYWISE_BUILD_RELEASE_ID) ? PTC_UPDATE_BACKEND_PENDING : PTC_UPDATE_AWAITING_REOPEN)
                : PTC_UPDATE_RECOVERY_REQUIRED;
        } else if (ptc_update_install_busy_phase(u->journal.phase)) u->status = PTC_UPDATE_RECOVERY_REQUIRED;
    }
    if (u->fs.io.exists(&u->fs, "switch/playwise/updates/pending-backup.json")) {
        if (u->status == PTC_UPDATE_IDLE) u->status = ptc_online_update_pending_backup(u, false) ? PTC_UPDATE_BACKUP_PENDING : PTC_UPDATE_RECOVERY_REQUIRED;
        else u->status = PTC_UPDATE_RECOVERY_REQUIRED;
    }
    if (u->fs.io.exists(&u->fs, "switch/playwise/updates/install.lock")) {
        (void)ptc_update_journal_load(&u->fs.io, &u->journal);
        u->status = PTC_UPDATE_RECOVERY_REQUIRED;
    }
    char text[16384];
    if (u->fs.io.read(&u->fs, "switch/playwise/build.json", text, sizeof(text))) {
        cJSON *o = ptc_update_parse_json(text);
        const char *version = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(o, "playwise_version"));
        if (version) snprintf(u->installed_version, sizeof(u->installed_version), "%s", version);
        cJSON_Delete(o);
    }
}

bool ptc_online_update_pending_backup(PtcOnlineUpdater *u, bool save)
{
    static const char *const path = "switch/playwise/updates/pending-backup.json";
    char text[8192];
    if (save) {
        if (u->fs.io.exists(&u->fs, path)) return false;
        cJSON *o = cJSON_CreateObject(); if (!o) return false;
        cJSON_AddNumberToObject(o, "version", 2);
        cJSON_AddStringToObject(o, "transaction_id", u->journal.transaction_id);
        cJSON_AddStringToObject(o, "request_id", u->journal.request_id);
        cJSON_AddStringToObject(o, "source_release_id", u->journal.source_release_id);
        cJSON_AddStringToObject(o, "target_release_id", u->journal.target_release_id);
        cJSON_AddStringToObject(o, "source_boot_id", u->journal.source_boot_id);
        cJSON_AddStringToObject(o, "target_version", u->journal.target_version);
        cJSON_AddStringToObject(o, "md5", u->journal.md5);
        cJSON_AddStringToObject(o, "zip_sha256", u->journal.zip_sha256);
        cJSON_AddNumberToObject(o, "source_pid", (double)u->journal.source_pid);
        cJSON_AddNumberToObject(o, "created_at", (double)u->journal.created_at);
        if (u->journal.requires_reboot) cJSON_AddBoolToObject(o, "requires_reboot", true);
        cJSON *files = cJSON_AddArrayToObject(o, "target_files");
        bool frozen = files != NULL && !u->journal.legacy_files;
        for (int i = 0; frozen && i < PTC_UPDATE_FILE_COUNT; ++i) {
            const PtcUpdateFile *f = &u->journal.files[i];
            cJSON *entry = cJSON_CreateObject();
            frozen = entry && ptc_update_hex(f->after_sha256, 64) && f->after_size <= PTC_UPDATE_ZIP_LIMIT &&
                cJSON_AddNumberToObject(entry, "size", (double)f->after_size) && cJSON_AddStringToObject(entry, "sha256", f->after_sha256);
            if (frozen) cJSON_AddItemToArray(files, entry); else cJSON_Delete(entry);
        }
        char *body = frozen ? cJSON_PrintUnformatted(o) : NULL;
        bool ok = body && u->fs.io.claim(&u->fs, path, body) && u->fs.io.commit(&u->fs) &&
            u->fs.io.read(&u->fs, path, text, sizeof(text)) && !strcmp(body, text);
        free(body); cJSON_Delete(o); return ok;
    }
    if (!u->fs.io.read(&u->fs, path, text, sizeof(text))) return false;
    cJSON *o = ptc_update_parse_json(text);
    struct { const char *name; char *out; size_t size; } fields[] = {
        {"transaction_id", u->journal.transaction_id, sizeof(u->journal.transaction_id)},
        {"request_id", u->journal.request_id, sizeof(u->journal.request_id)},
        {"source_release_id", u->journal.source_release_id, sizeof(u->journal.source_release_id)},
        {"target_release_id", u->journal.target_release_id, sizeof(u->journal.target_release_id)},
        {"source_boot_id", u->journal.source_boot_id, sizeof(u->journal.source_boot_id)},
        {"target_version", u->journal.target_version, sizeof(u->journal.target_version)},
        {"md5", u->journal.md5, sizeof(u->journal.md5)},
        {"zip_sha256", u->journal.zip_sha256, sizeof(u->journal.zip_sha256)}
    };
    const cJSON *v = cJSON_GetObjectItemCaseSensitive(o, "version");
    bool ok = cJSON_IsNumber(v) && (v->valuedouble == 1 || v->valuedouble == 2);
    if (ok) u->journal.legacy_files = (v->valuedouble == 1);
    unsigned file_count = ok ? ptc_update_journal_file_count(&u->journal) : 0;
    for (size_t i = 0; ok && i < sizeof(fields) / sizeof(fields[0]); ++i) {
        const char *value = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(o, fields[i].name));
        ok = value && *value && strlen(value) < fields[i].size;
        if (ok) strcpy(fields[i].out, value);
    }
    const cJSON *pid = cJSON_GetObjectItemCaseSensitive(o, "source_pid"), *created = cJSON_GetObjectItemCaseSensitive(o, "created_at");
    const cJSON *reboot = cJSON_GetObjectItemCaseSensitive(o, "requires_reboot");
    int order;
    ok = ok && (!reboot || cJSON_IsBool(reboot)) &&
        cJSON_IsNumber(pid) && pid->valuedouble > 0 && pid->valuedouble <= 9007199254740991.0 &&
        (double)(uint64_t)pid->valuedouble == pid->valuedouble && cJSON_IsNumber(created) && created->valuedouble >= 0 && created->valuedouble <= 9007199254740991.0 &&
        (double)(int64_t)created->valuedouble == created->valuedouble &&
        ptc_update_hex(u->journal.transaction_id, 32) && ptc_update_hex(u->journal.source_boot_id, 16) &&
        ptc_update_hex(u->journal.md5, 32) && ptc_update_hex(u->journal.zip_sha256, 64) &&
        ptc_update_version_compare(u->journal.target_version, u->journal.target_version, &order) && ptc_update_request_id(u->journal.request_id);
    const cJSON *files = cJSON_GetObjectItemCaseSensitive(o, "target_files");
    ok = ok && cJSON_IsArray(files) && (unsigned)cJSON_GetArraySize(files) == file_count;
    for (unsigned i = 0; ok && i < file_count; ++i) {
        const cJSON *entry = cJSON_GetArrayItem(files, (int)i), *size = cJSON_GetObjectItemCaseSensitive(entry, "size");
        const char *digest = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(entry, "sha256"));
        ok = cJSON_IsNumber(size) && size->valuedouble >= 0 && size->valuedouble <= PTC_UPDATE_ZIP_LIMIT &&
            (double)(uint64_t)size->valuedouble == size->valuedouble && ptc_update_hex(digest, 64);
        if (ok) {
            memset(&u->journal.files[i], 0, sizeof(u->journal.files[i]));
            u->journal.files[i].after_size = (uint64_t)size->valuedouble;
            memcpy(u->journal.files[i].after_sha256, digest, 65);
        }
    }
    if (ok) {
        u->journal.source_pid = (uint64_t)pid->valuedouble; u->journal.created_at = (int64_t)created->valuedouble; u->backup_submitted = true;
        u->journal.requires_reboot = cJSON_IsTrue(reboot);
        u->offer.requires_reboot = u->journal.requires_reboot;
        strcpy(u->offer.version, u->journal.target_version); strcpy(u->offer.md5, u->journal.md5);
    }
    cJSON_Delete(o); return ok;
}

bool ptc_online_update_start(PtcOnlineUpdater *u, int job)
{
    if (!u || u->worker_live || job < 1 || job > PTC_ONLINE_JOB_CALENDAR ||
        (job <= 2 && (u->status == PTC_UPDATE_RECOVERY_REQUIRED || u->status == PTC_UPDATE_AWAITING_REOPEN ||
        u->status == PTC_UPDATE_BACKEND_PENDING || u->status == PTC_UPDATE_RECONFIRM))) return false;
    if (job == 2) {
        if (u->status != PTC_UPDATE_AVAILABLE) return false;
        memset(&u->journal, 0, sizeof(u->journal));
        if (!ptc_online_update_source(u)) { u->error = PTC_UPDATE_ERROR_CONFLICT; u->status = PTC_UPDATE_FAILED; return false; }
        char id[33]; snprintf(id, sizeof(id), "%016llx%016llx", (unsigned long long)randomGet64(), (unsigned long long)randomGet64());
        strcpy(u->journal.transaction_id, id);
        u->journal.created_at = (int64_t)time(NULL);
        u->journal.requires_reboot = u->offer.requires_reboot;
        char relative[128], directory[768];
        snprintf(relative, sizeof(relative), "switch/playwise/updates/%s", id);
        if (!ptc_update_fs_path(&u->fs, relative, directory, sizeof(directory)) || !ptc_update_fs_mkdirs(directory) ||
            mkdir(directory, 0777) || !u->fs.io.commit(&u->fs) || !ptc_online_update_record(u, "downloading")) {
            u->error = PTC_UPDATE_ERROR_STORAGE; u->status = PTC_UPDATE_FAILED; return false;
        }
    }
    u->job = job;
    bool calendar = job == PTC_ONLINE_JOB_CALENDAR;
    if (!calendar) u->error = 0;
    u->network_result = 0;
    if (job <= 2 || calendar) {
        memset(&u->network, 0, sizeof(u->network));
        u->network.begin_ns = armTicksToNs(armGetSystemTick());
        snprintf(u->network.observation_id, sizeof(u->network.observation_id), "%016llx%016llx",
            (unsigned long long)randomGet64(), (unsigned long long)randomGet64());
    }
    if (job == 1) u->started = true;
    atomic_store(&u->cancel, false); atomic_store(&u->done, false); atomic_store(&u->progress, 0);
    atomic_store_explicit(&u->progress_stage, job == 3 ? 2u : (job == 4 ? 4u : 0u), memory_order_relaxed);
    atomic_store_explicit(&u->progress_step, 0u, memory_order_relaxed);
    atomic_store_explicit(&u->progress_total, job >= 3 && job <= 4 ? ptc_update_journal_file_count(&u->journal) : 0u, memory_order_relaxed);
    if (calendar) u->calendar_status = PTC_UPDATE_CHECKING;
    else u->status = job == 1 ? PTC_UPDATE_CHECKING : (job == 2 ? PTC_UPDATE_DOWNLOADING : (job == 3 ? PTC_UPDATE_INSTALLING : PTC_UPDATE_RECOVERING));
    Result rc = threadCreate(&u->worker, worker, u, NULL, 128u * 1024u, 0x2c, -2);
    if (R_FAILED(rc)) {
        if (calendar) { u->calendar_status = PTC_UPDATE_FAILED; return false; }
        u->error = PTC_UPDATE_ERROR_STORAGE; u->status = PTC_UPDATE_FAILED;
        if (job <= 2) {
            u->network.thread_error_available = true; u->network.thread_error_result = rc;
            u->network.thread_error_stage = "thread_create"; network_record(u, false);
        }
        if (job >= 2) (void)ptc_online_update_record(u, "failed");
        return false;
    }
    u->worker_live = true;
    rc = threadStart(&u->worker);
    if (R_FAILED(rc)) {
        threadClose(&u->worker); u->worker_live = false;
        if (calendar) { u->calendar_status = PTC_UPDATE_FAILED; return false; }
        u->status = PTC_UPDATE_FAILED;
        if (job <= 2) {
            u->network.thread_error_available = true; u->network.thread_error_result = rc;
            u->network.thread_error_stage = "thread_start"; network_record(u, false);
        }
        if (job >= 2) (void)ptc_online_update_record(u, "failed");
        return false;
    }
    return true;
}

bool ptc_online_update_poll(PtcOnlineUpdater *u)
{
    if (!u->worker_live || !atomic_load_explicit(&u->done, memory_order_acquire)) return false;
    threadWaitForExit(&u->worker); threadClose(&u->worker); u->worker_live = false;
    if (u->job <= 2 && atomic_load(&u->cancel)) { u->status = PTC_UPDATE_CANCELED; u->error = PTC_UPDATE_ERROR_NONE; }
    return true;
}

void ptc_online_update_exit(PtcOnlineUpdater *u)
{
    if (u->worker_live) {
        if (u->job <= 2 || u->job == PTC_ONLINE_JOB_CALENDAR) atomic_store(&u->cancel, true);
        threadWaitForExit(&u->worker); threadClose(&u->worker); u->worker_live = false;
    }
}

static bool runtime(PtcOnlineUpdater *u, u64 pid, PtcHotReloadIdentity *identity)
{
    char text[2048];
    bool ok = u->fs.io.read(&u->fs, "switch/playwise/handover/runtime-ready.json", text, sizeof(text)) &&
        ptc_hot_reload_parse_identity(text, identity) && identity->pid == pid && !strcmp(identity->profile, "release") && identity->ipc_version == 2;
    cJSON *o = ok ? ptc_update_parse_json(text) : NULL;
    ok = ok && cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(o, "ipc_available"));
    cJSON_Delete(o); return ok;
}

bool ptc_online_update_source(PtcOnlineUpdater *u)
{
    static const char *const conflicts[] = {"switch/playwise/recovery/active/meta.json", "switch/playwise/handover/reload.json",
        "switch/playwise/handover/reload.json.tmp", "switch/playwise/handover/intent.json", "switch/playwise/handover/ready.json",
        "atmosphere/contents/4200000000BD2300/flags/boot2.flag.playwise-hot-reload-backup"};
    if (!ptc_online_update_verify_current(u)) return false;
    for (size_t i = 0; i < sizeof(conflicts) / sizeof(conflicts[0]); ++i) if (u->fs.io.exists(&u->fs, conflicts[i])) return false;
    char names[1][128]; size_t count;
    const char *queues[] = {PLAYWISE_RELEASE_SD_ROOT "/inbox/pending", PLAYWISE_RELEASE_SD_ROOT "/inbox/processing"};
    for (size_t i = 0; i < 2; ++i) if (!u->fs.storage->vtable->list_json(u->fs.storage, queues[i], names, 1, &count) || count) return false;
    if (R_FAILED(pmshellInitialize())) return false;
    u64 pid; PtcHotReloadIdentity identity;
    bool ok = R_SUCCEEDED(pmshellGetProcessId(&pid, UINT64_C(0x4200000000BD2300))) && runtime(u, pid, &identity) &&
        !strcmp(identity.release_id, PLAYWISE_BUILD_RELEASE_ID);
    pmshellExit();
    if (ok) {
        u->journal.source_pid = pid;
        snprintf(u->journal.source_release_id, sizeof(u->journal.source_release_id), "%s", identity.release_id);
        snprintf(u->journal.source_boot_id, sizeof(u->journal.source_boot_id), "%s", identity.boot_id);
    }
    return ok;
}

bool ptc_online_update_can_recover(PtcOnlineUpdater *u)
{
    if (!ptc_update_hex(u->journal.transaction_id, 32) || R_FAILED(pmshellInitialize())) return false;
    bool ok = true;
    for (int i = 0; i < 3; ++i) {
        u64 pid; Result rc = pmshellGetProcessId(&pid, UINT64_C(0x4200000000BD2300));
        if (R_SUCCEEDED(rc)) {
            PtcHotReloadIdentity identity;
            ok = runtime(u, pid, &identity) && pid == u->journal.source_pid &&
                !strcmp(identity.boot_id, u->journal.source_boot_id) && !strcmp(identity.release_id, u->journal.source_release_id);
            break;
        }
        if (!(R_MODULE(rc) == 15 && R_DESCRIPTION(rc) == 1)) { ok = false; break; }
        if (i < 2) svcSleepThread(100000000LL);
    }
    pmshellExit(); return ok;
}

bool ptc_online_update_complete(PtcOnlineUpdater *u, const char *request_id, const char *receipt)
{
    if (!ptc_update_request_id(request_id) || !receipt || strlen(receipt) >= 8192) return false;
    cJSON *o = ptc_update_parse_json(receipt);
    const char *id = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(o, "request_id"));
    const char *type = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(o, "type"));
    const char *status = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(o, "status"));
    bool valid = id && type && status && !strcmp(id, request_id) && !strcmp(type, "status") && !strcmp(status, "ok");
    cJSON_Delete(o); if (!valid) return false;
    if (strcmp(u->journal.phase, "files_installed") || strcmp(u->journal.target_release_id, PLAYWISE_BUILD_RELEASE_ID) ||
        !ptc_update_files_match(&u->fs.io, &u->journal, true)) return false;
    if (R_FAILED(pmshellInitialize())) return false;
    u64 pid; PtcHotReloadIdentity identity;
    bool ready = R_SUCCEEDED(pmshellGetProcessId(&pid, UINT64_C(0x4200000000BD2300))) && runtime(u, pid, &identity) &&
        !strcmp(identity.release_id, u->journal.target_release_id) && strcmp(identity.boot_id, u->journal.source_boot_id);
    pmshellExit(); if (!ready) return false;
    u->journal.target_pid = pid;
    snprintf(u->journal.target_boot_id, sizeof(u->journal.target_boot_id), "%s", identity.boot_id);
    snprintf(u->journal.status_request_id, sizeof(u->journal.status_request_id), "%s", request_id);
    PtcSha256Ctx sha; uint8_t digest[32];
    ptc_sha256_init(&sha); ptc_sha256_update(&sha, (const uint8_t *)receipt, strlen(receipt)); ptc_sha256_final(&sha, digest);
    for (unsigned i = 0; i < 32; ++i) snprintf(u->journal.status_sha256 + i * 2, 3, "%02x", digest[i]);
    char path[256], actual[65]; uint64_t size;
    snprintf(path, sizeof(path), "switch/playwise/updates/%s/receipts/%s.json", u->journal.transaction_id, request_id);
    if (u->fs.io.exists(&u->fs, path)) {
        if (!u->fs.io.hash(&u->fs, path, &size, actual) || size != strlen(receipt) || strcmp(actual, u->journal.status_sha256)) return false;
    } else if (!u->fs.io.write(&u->fs, path, receipt) || !u->fs.io.commit(&u->fs)) return false;
    if (!u->fs.io.hash(&u->fs, path, &size, actual) || size != strlen(receipt) || strcmp(actual, u->journal.status_sha256)) return false;
    strcpy(u->journal.phase, "completed");
    if (!ptc_update_journal_save(&u->fs.io, &u->journal)) { strcpy(u->journal.phase, "files_installed"); return false; }
    u->error = PTC_UPDATE_ERROR_NONE; u->status = PTC_UPDATE_COMPLETED; return true;
}
