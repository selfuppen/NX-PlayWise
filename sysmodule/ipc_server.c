#ifdef __SWITCH__
#include "ipc_server.h"

#include <stdio.h>
#include <string.h>

#include "../common/protocol/ipc_protocol.h"
#include "../common/protocol/request_schema.h"
#ifndef PLAYWISE_DEVICE_LAB
#include "release_manifest.h"
#endif

static void make_response(Result result, const void *data, size_t data_size)
{
    HipcRequest response = hipcMakeRequest(armGetTls(), (HipcMetadata){
        .type = 0,
        .num_data_words = (u32)((16 + sizeof(CmifOutHeader) + data_size + 3) / 4),
    });
    CmifOutHeader *header = (CmifOutHeader *)cmifGetAlignedDataStart(response.data_words, armGetTls());
    *header = (CmifOutHeader){ CMIF_OUT_HEADER_MAGIC, 0, result, 0 };
    if (data && data_size) memcpy(header + 1, data, data_size);
}

static void make_response_handle(Result result, const void *data, size_t data_size, Handle handle)
{
    HipcRequest response = hipcMakeRequest(armGetTls(), (HipcMetadata){
        .type = 0,
        .num_data_words = (u32)((16 + sizeof(CmifOutHeader) + data_size + 3) / 4),
        .num_copy_handles = 1,
    });
    CmifOutHeader *header;
    *response.copy_handles = handle;
    header = (CmifOutHeader *)cmifGetAlignedDataStart(response.data_words, armGetTls());
    *header = (CmifOutHeader){ CMIF_OUT_HEADER_MAGIC, 0, result, 0 };
    if (data && data_size) memcpy(header + 1, data, data_size);
}

static bool parse_request(HipcParsedRequest *hipc, CmifInHeader **header, void **data, size_t *data_size)
{
    const uint8_t *end;
    void *start;
    *hipc = hipcParseRequest(armGetTls());
    if (hipc->meta.type == CmifCommandType_Close) return false;
    start = cmifGetAlignedDataStart(hipc->data.data_words, armGetTls());
    end = (const uint8_t *)(hipc->data.data_words + hipc->meta.num_data_words);
    if ((const uint8_t *)start > end || (size_t)(end - (const uint8_t *)start) < sizeof(**header)) return false;
    *header = (CmifInHeader *)start;
    if ((*header)->magic != CMIF_IN_HEADER_MAGIC) return false;
    *data = *header + 1;
    *data_size = (size_t)(end - (const uint8_t *)*data);
    return true;
}

static void handle_get_version(void)
{
    u32 version = PTC_IPC_INTERFACE_VERSION;
    make_response(0, &version, sizeof(version));
}

static bool read_existing_request(PtcIpcServer *server, const char *request_id, char *out, size_t out_size)
{
    static const char *QUEUES[] = { "pending", "processing", "done" };
    size_t i;
    for (i = 0; i < sizeof(QUEUES) / sizeof(QUEUES[0]); ++i) {
        char path[320];
        snprintf(path, sizeof(path), "%s/inbox/%s/%s.json", server->sysmodule->app_root, QUEUES[i], request_id);
        if (server->sysmodule->storage->vtable->read_text(server->sysmodule->storage, path, out, out_size)) return true;
    }
    return false;
}

static void reclaim_signaled_waiters(PtcIpcServer *server)
{
    unsigned int i;
    /* A new request can only be received after the previous reply copied its
       Event handle, so completed waiter handles are now safe to release. */
    for (i = 0; i < PTC_IPC_MAX_WAITERS; ++i) {
        if (!server->waiters[i].active || !server->waiters[i].signaled) continue;
        eventClose(&server->waiters[i].completion);
        memset(&server->waiters[i], 0, sizeof(server->waiters[i]));
    }
}

static void handle_submit(PtcIpcServer *server, HipcParsedRequest *hipc, const void *data, size_t data_size)
{
    struct { u32 request_length; } in;
    struct { u32 status; } out = { PTC_IPC_SUBMIT_INVALID };
    const char *json;
    size_t buffer_size;
    char request_text[PTC_IPC_MAX_REQUEST_SIZE + 1];
    PtcRequest request;
    char pending_path[320];
    char existing[PTC_IPC_MAX_REQUEST_SIZE + 1];
    PtcIpcWaiter *waiter = NULL;
    Handle completion_handle = INVALID_HANDLE;
    bool result_exists = false;
    bool waiter_created = false;
    unsigned int i;
    if (data_size < sizeof(in)) {
        make_response_handle(0, &out, sizeof(out), server->error_event.revent);
        return;
    }
    memcpy(&in, data, sizeof(in));
    if (in.request_length == 0 || in.request_length > PTC_IPC_MAX_REQUEST_SIZE || hipc->meta.num_send_buffers < 1) {
        make_response_handle(0, &out, sizeof(out), server->error_event.revent);
        return;
    }
    json = (const char *)hipcGetBufferAddress(&hipc->data.send_buffers[0]);
    buffer_size = hipcGetBufferSize(&hipc->data.send_buffers[0]);
    if (!json || buffer_size < in.request_length) { make_response_handle(0, &out, sizeof(out), server->error_event.revent); return; }
    memcpy(request_text, json, in.request_length);
    request_text[in.request_length] = '\0';
    if (ptc_request_parse(request_text, &request) != PTC_ERR_OK) { make_response_handle(0, &out, sizeof(out), server->error_event.revent); return; }
    mutexLock(&server->storage_mutex);
    reclaim_signaled_waiters(server);
    if (!server->accepting) {
        mutexUnlock(&server->storage_mutex);
        out.status = PTC_IPC_SUBMIT_QUIESCING;
        make_response_handle(0, &out, sizeof(out), server->error_event.revent);
        return;
    }
    for (i = 0; i < PTC_IPC_MAX_WAITERS; ++i) {
        if (server->waiters[i].active && strcmp(server->waiters[i].request_id, request.request_id) == 0) { waiter = &server->waiters[i]; break; }
    }
    if (!waiter) {
        for (i = 0; i < PTC_IPC_MAX_WAITERS; ++i) if (!server->waiters[i].active) { waiter = &server->waiters[i]; break; }
        if (waiter && R_SUCCEEDED(eventCreate(&waiter->completion, false))) {
            waiter->active = true;
            waiter->signaled = false;
            snprintf(waiter->request_id, sizeof(waiter->request_id), "%s", request.request_id);
            waiter_created = true;
        } else {
            waiter = NULL;
        }
    }
    if (!waiter) {
        mutexUnlock(&server->storage_mutex);
        out.status = PTC_IPC_SUBMIT_TOO_MANY_WAITERS;
        make_response_handle(0, &out, sizeof(out), server->error_event.revent);
        return;
    }
    snprintf(pending_path, sizeof(pending_path), "%s/inbox/pending/%s.json", server->sysmodule->app_root, request.request_id);
    if (read_existing_request(server, request.request_id, existing, sizeof(existing))) {
        out.status = strcmp(existing, request_text) == 0 ? PTC_IPC_SUBMIT_DUPLICATE : PTC_IPC_SUBMIT_CONFLICT;
    } else {
        char result_path[320];
        snprintf(result_path, sizeof(result_path), "%s/results/%s.json", server->sysmodule->app_root, request.request_id);
        if (server->sysmodule->storage->vtable->exists(server->sysmodule->storage, result_path)) {
            out.status = PTC_IPC_SUBMIT_DUPLICATE;
        } else if (server->sysmodule->storage->vtable->write_text_atomic(server->sysmodule->storage, pending_path, request_text)) {
            out.status = PTC_IPC_SUBMIT_ACCEPTED;
        } else {
            out.status = PTC_IPC_SUBMIT_STORAGE_FAILED;
        }
    }
    {
        char result_path[320];
        snprintf(result_path, sizeof(result_path), "%s/results/%s.json", server->sysmodule->app_root, request.request_id);
        result_exists = server->sysmodule->storage->vtable->exists(server->sysmodule->storage, result_path);
        if (result_exists) { eventFire(&waiter->completion); waiter->signaled = true; }
        if (result_exists && (out.status == PTC_IPC_SUBMIT_ACCEPTED || out.status == PTC_IPC_SUBMIT_DUPLICATE)) {
            eventClose(&waiter->completion);
            memset(waiter, 0, sizeof(*waiter));
            waiter = NULL;
            completion_handle = server->completed_event.revent;
        } else {
            completion_handle = waiter->completion.revent;
        }
    }
    mutexUnlock(&server->storage_mutex);
    if (!result_exists && (out.status == PTC_IPC_SUBMIT_ACCEPTED || out.status == PTC_IPC_SUBMIT_DUPLICATE)) eventFire(&server->wake_event);
    if (out.status == PTC_IPC_SUBMIT_CONFLICT || out.status == PTC_IPC_SUBMIT_STORAGE_FAILED) {
        if (waiter_created) {
            mutexLock(&server->storage_mutex);
            eventClose(&waiter->completion);
            memset(waiter, 0, sizeof(*waiter));
            mutexUnlock(&server->storage_mutex);
        }
        make_response_handle(0, &out, sizeof(out), server->error_event.revent);
        return;
    }
    make_response_handle(0, &out, sizeof(out), completion_handle);
}

static void handle_get_result(PtcIpcServer *server, HipcParsedRequest *hipc, const void *data, size_t data_size)
{
    struct { char request_id[80]; u32 buffer_size; } in;
    struct { u32 status; u32 actual_length; } out = { PTC_IPC_RESULT_NOT_FOUND, 0 };
    char path[320];
    char result[PTC_IPC_MAX_RESULT_SIZE + 1];
    char *client_buffer;
    size_t client_size;
    unsigned int i;
    if (data_size < sizeof(in)) { make_response(0, &out, sizeof(out)); return; }
    memcpy(&in, data, sizeof(in));
    if (!memchr(in.request_id, '\0', sizeof(in.request_id)) || !ptc_request_id_is_valid(in.request_id) ||
        hipc->meta.num_recv_buffers < 1) { make_response(0, &out, sizeof(out)); return; }
    client_buffer = (char *)hipcGetBufferAddress(&hipc->data.recv_buffers[0]);
    client_size = hipcGetBufferSize(&hipc->data.recv_buffers[0]);
    if (!client_buffer || client_size == 0) { make_response(0, &out, sizeof(out)); return; }
    snprintf(path, sizeof(path), "%s/results/%s.json", server->sysmodule->app_root, in.request_id);
    mutexLock(&server->storage_mutex);
    for (i = 0; i < PTC_IPC_RESULT_CACHE_SIZE; ++i) {
        if (server->result_cache[i].active && strcmp(server->result_cache[i].request_id, in.request_id) == 0) {
            out.actual_length = server->result_cache[i].length;
            if (out.actual_length > in.buffer_size || out.actual_length > client_size) out.status = PTC_IPC_RESULT_BUFFER_TOO_SMALL;
            else { memcpy(client_buffer, server->result_cache[i].json, out.actual_length); out.status = PTC_IPC_RESULT_READY; }
            break;
        }
    }
    if (out.status == PTC_IPC_RESULT_READY || out.status == PTC_IPC_RESULT_BUFFER_TOO_SMALL) {
        /* cache hit: no SD read */
    } else if (server->sysmodule->storage->vtable->read_text(server->sysmodule->storage, path, result, sizeof(result))) {
        out.actual_length = (u32)strlen(result);
        if (out.actual_length > in.buffer_size || out.actual_length > client_size) out.status = PTC_IPC_RESULT_BUFFER_TOO_SMALL;
        else {
            PtcIpcResultCacheEntry *entry = &server->result_cache[server->result_cache_next++ % PTC_IPC_RESULT_CACHE_SIZE];
            memcpy(client_buffer, result, out.actual_length);
            snprintf(entry->request_id, sizeof(entry->request_id), "%s", in.request_id);
            memcpy(entry->json, result, out.actual_length + 1u);
            entry->length = out.actual_length;
            entry->active = true;
            out.status = PTC_IPC_RESULT_READY;
        }
    } else {
        snprintf(path, sizeof(path), "%s/inbox/pending/%s.json", server->sysmodule->app_root, in.request_id);
        if (server->sysmodule->storage->vtable->exists(server->sysmodule->storage, path)) out.status = PTC_IPC_RESULT_PENDING;
        else {
            snprintf(path, sizeof(path), "%s/inbox/processing/%s.json", server->sysmodule->app_root, in.request_id);
            if (server->sysmodule->storage->vtable->exists(server->sysmodule->storage, path)) out.status = PTC_IPC_RESULT_PENDING;
            else {
                snprintf(path, sizeof(path), "%s/inbox/done/%s.json", server->sysmodule->app_root, in.request_id);
                out.status = server->sysmodule->storage->vtable->exists(server->sysmodule->storage, path)
                    ? PTC_IPC_RESULT_NOT_PERSISTED : PTC_IPC_RESULT_NOT_FOUND;
            }
        }
    }
    mutexUnlock(&server->storage_mutex);
    make_response(0, &out, sizeof(out));
    if (out.status == PTC_IPC_RESULT_READY || out.status == PTC_IPC_RESULT_NOT_PERSISTED) {
        mutexLock(&server->storage_mutex);
        for (i = 0; i < PTC_IPC_MAX_WAITERS; ++i) {
            if (server->waiters[i].active && strcmp(server->waiters[i].request_id, in.request_id) == 0) {
                eventClose(&server->waiters[i].completion);
                memset(&server->waiters[i], 0, sizeof(server->waiters[i]));
                break;
            }
        }
        mutexUnlock(&server->storage_mutex);
    }
}

#ifndef PLAYWISE_DEVICE_LAB
static void handle_reason_subscribe(PtcIpcServer *server, Handle session, const void *data, size_t size)
{
    PtcIpcReasonSubscription request;
    if (size < sizeof(request)) {
        make_response(MAKERESULT(Module_Libnx, LibnxError_BadInput), NULL, 0);
        return;
    }
    memcpy(&request, data, sizeof(request));
    if (!memchr(request.release, 0, sizeof(request.release)) || !memchr(request.boot, 0, sizeof(request.boot)) ||
        strcmp(request.release, PLAYWISE_BUILD_RELEASE_ID) || strcmp(request.boot, server->sysmodule->boot_id)) {
        make_response(MAKERESULT(Module_Libnx, LibnxError_BadInput), NULL, 0);
        return;
    }
    Handle event_handle = INVALID_HANDLE;
    mutexLock(&server->reason_mutex);
    if (!server->reason_stopping) {
        PtcIpcReasonSubscriber *available = NULL;
        for (unsigned i = 0; i < 8; ++i) {
            PtcIpcReasonSubscriber *subscriber = &server->reason_subscribers[i];
            if (subscriber->session == session) {
                event_handle = subscriber->event.revent;
                break;
            }
            if (!available && subscriber->session == INVALID_HANDLE) available = subscriber;
        }
        if (event_handle == INVALID_HANDLE && available && R_SUCCEEDED(eventCreate(&available->event, true))) {
            available->session = session;
            event_handle = available->event.revent;
        }
    }
    mutexUnlock(&server->reason_mutex);
    if (event_handle == INVALID_HANDLE) make_response(MAKERESULT(Module_Libnx, LibnxError_OutOfMemory), NULL, 0);
    else make_response_handle(0, NULL, 0, event_handle);
}

void ptc_ipc_server_signal_reason(void *ctx)
{
    PtcIpcServer *server = ctx;
    mutexLock(&server->reason_mutex);
    for (unsigned i = 0; i < 8; ++i) {
        PtcIpcReasonSubscriber *subscriber = &server->reason_subscribers[i];
        if (subscriber->session != INVALID_HANDLE) (void)eventFire(&subscriber->event);
    }
    mutexUnlock(&server->reason_mutex);
}

static void handle_reason_ready_update(PtcIpcServer *server, Handle session, const void *data, size_t size)
{
    PtcIpcReasonReadyLease lease;
    if (size < sizeof(lease)) {
        make_response(MAKERESULT(Module_Libnx, LibnxError_BadInput), NULL, 0);
        return;
    }
    memcpy(&lease, data, sizeof(lease));
    if (lease.ui_instance == 0) {
        mutexLock(&server->reason_mutex);
        if (server->reason_ready_valid && server->reason_ready_session == session) {
            server->reason_ready_valid = false;
            server->reason_ready_session = INVALID_HANDLE;
            memset(&server->reason_ready, 0, sizeof(server->reason_ready));
        }
        mutexUnlock(&server->reason_mutex);
        make_response(0, NULL, 0);
        return;
    }
    if (!memchr(lease.release, 0, sizeof(lease.release)) || !memchr(lease.boot, 0, sizeof(lease.boot)) ||
        strcmp(lease.release, PLAYWISE_BUILD_RELEASE_ID) != 0 ||
        strcmp(lease.boot, server->sysmodule->boot_id) != 0 ||
        lease.expires_ms <= lease.issued_ms ||
        lease.expires_ms - lease.issued_ms > PTC_REASON_DETAIL_PICKUP_MS) {
        make_response(MAKERESULT(Module_Libnx, LibnxError_BadInput), NULL, 0);
        return;
    }
    mutexLock(&server->reason_mutex);
    if (!server->reason_stopping) {
        PtcReasonDetail detail;
        memset(&detail, 0, sizeof(detail));
        snprintf(detail.release, sizeof(detail.release), "%s", lease.release);
        snprintf(detail.boot, sizeof(detail.boot), "%s", lease.boot);
        detail.ui_instance = lease.ui_instance;
        detail.issued_ms = lease.issued_ms;
        detail.expires_ms = lease.expires_ms;
        server->reason_ready = detail;
        server->reason_ready_session = session;
        server->reason_ready_valid = true;
    }
    mutexUnlock(&server->reason_mutex);
    make_response(0, NULL, 0);
}

static void handle_reason_ready_query(PtcIpcServer *server, const void *data, size_t size)
{
    PtcIpcReasonSubscription request;
    PtcIpcReasonReadyLease out;
    memset(&out, 0, sizeof(out));
    if (size < sizeof(request)) {
        make_response(MAKERESULT(Module_Libnx, LibnxError_BadInput), NULL, 0);
        return;
    }
    memcpy(&request, data, sizeof(request));
    if (!memchr(request.release, 0, sizeof(request.release)) || !memchr(request.boot, 0, sizeof(request.boot))) {
        make_response(MAKERESULT(Module_Libnx, LibnxError_BadInput), NULL, 0);
        return;
    }
    mutexLock(&server->reason_mutex);
    if (!server->reason_stopping && server->reason_ready_valid &&
        strcmp(server->reason_ready.release, request.release) == 0 &&
        strcmp(server->reason_ready.boot, request.boot) == 0) {
        snprintf(out.release, sizeof(out.release), "%s", server->reason_ready.release);
        snprintf(out.boot, sizeof(out.boot), "%s", server->reason_ready.boot);
        out.ui_instance = server->reason_ready.ui_instance;
        out.issued_ms = server->reason_ready.issued_ms;
        out.expires_ms = server->reason_ready.expires_ms;
    }
    mutexUnlock(&server->reason_mutex);
    make_response(0, &out, sizeof(out));
}

bool ptc_ipc_server_read_reason_ready(void *ctx, PtcReasonDetail *out)
{
    PtcIpcServer *server = ctx;
    bool ok = false;
    if (!server || !out) return false;
    memset(out, 0, sizeof(*out));
    mutexLock(&server->reason_mutex);
    if (!server->reason_stopping && server->reason_ready_valid) {
        *out = server->reason_ready;
        ok = true;
    }
    mutexUnlock(&server->reason_mutex);
    return ok;
}

static void handle_reason_wake_recheck(PtcIpcServer *server, const void *data, size_t size)
{
    PtcIpcReasonSubscription request;
    bool should_wake = false;
    if (size < sizeof(request)) {
        make_response(MAKERESULT(Module_Libnx, LibnxError_BadInput), NULL, 0);
        return;
    }
    memcpy(&request, data, sizeof(request));
    if (!memchr(request.release, 0, sizeof(request.release)) || !memchr(request.boot, 0, sizeof(request.boot)) ||
        strcmp(request.release, PLAYWISE_BUILD_RELEASE_ID) != 0 ||
        strcmp(request.boot, server->sysmodule->boot_id) != 0) {
        make_response(MAKERESULT(Module_Libnx, LibnxError_BadInput), NULL, 0);
        return;
    }
    mutexLock(&server->reason_mutex);
    if (!server->reason_stopping) {
        server->reason_wake_recheck = true;
        should_wake = true;
    }
    mutexUnlock(&server->reason_mutex);
    if (should_wake) eventFire(&server->wake_event);
    make_response(0, NULL, 0);
}

bool ptc_ipc_server_take_reason_wake_recheck(PtcIpcServer *server)
{
    bool pending = false;
    if (!server) return false;
    mutexLock(&server->reason_mutex);
    if (!server->reason_stopping && server->reason_wake_recheck) {
        pending = true;
        server->reason_wake_recheck = false;
    }
    mutexUnlock(&server->reason_mutex);
    return pending;
}
#endif

#ifndef PLAYWISE_DEVICE_LAB
/* Owned solely by the IPC thread. These optional hints never grant input or
   supply a network address. Disconnect invalidates both immediately. */
static void update_heartbeat(PtcIpcServer *server, Handle session, u64 pid, const void *data, size_t size)
{
    PtcIpcNetHeartbeat beat;
    if (size >= sizeof(beat)) {
        memcpy(&beat, data, sizeof(beat));
        if (pid && beat.pid == pid && beat.updated_at > 0 && memchr(beat.release, 0, sizeof(beat.release)) &&
            !strcmp(beat.release, PLAYWISE_BUILD_RELEASE_ID)) {
            server->net_session = session;
            server->net_heartbeat = beat;
            make_response(0, NULL, 0);
            return;
        }
    }
    make_response(MAKERESULT(Module_Libnx, LibnxError_BadInput), NULL, 0);
}

static void update_input_owner(PtcIpcServer *server, Handle session, const void *data, size_t size)
{
    PtcIpcInputOwner lease;
    uint64_t now = armTicksToNs(armGetSystemTick());
    if (size >= sizeof(lease)) {
        memcpy(&lease, data, sizeof(lease));
        if (!memcmp(lease.boot, server->sysmodule->boot_id, sizeof(lease.boot)) &&
            lease.owner[32] == 0 && strspn(lease.owner, "0123456789abcdef") == 32 &&
            ((!lease.expires_ns && server->input_session == session &&
                !strcmp(lease.owner, server->input_owner.owner)) ||
             (lease.expires_ns > now && lease.expires_ns - now <= UINT64_C(30000000000)))) {
            server->input_session = session;
            server->input_owner = lease;
            make_response(0, NULL, 0);
            return;
        }
    }
    make_response(MAKERESULT(Module_Libnx, LibnxError_BadInput), NULL, 0);
}
#endif

static void close_session(PtcIpcServer *server, unsigned index)
{
    Handle session = server->sessions[index];
#ifndef PLAYWISE_DEVICE_LAB
    if (server->net_session == session) {
        server->net_session = INVALID_HANDLE;
        memset(&server->net_heartbeat, 0, sizeof(server->net_heartbeat));
    }
    if (server->input_session == session) {
        server->input_session = INVALID_HANDLE;
        memset(&server->input_owner, 0, sizeof(server->input_owner));
    }
    mutexLock(&server->reason_mutex);
    for (unsigned i = 0; i < 8; ++i) {
        PtcIpcReasonSubscriber *subscriber = &server->reason_subscribers[i];
        if (subscriber->session != session) continue;
        eventClose(&subscriber->event);
        subscriber->session = INVALID_HANDLE;
        break;
    }
    if (server->reason_ready_valid && server->reason_ready_session == session) {
        server->reason_ready_valid = false;
        server->reason_ready_session = INVALID_HANDLE;
        memset(&server->reason_ready, 0, sizeof(server->reason_ready));
    }
    mutexUnlock(&server->reason_mutex);
#endif
    svcCloseHandle(session);
    server->sessions[index] = server->sessions[--server->session_count];
}

static bool dispatch(PtcIpcServer *server, unsigned index)
{
    HipcParsedRequest hipc;
    CmifInHeader *header;
    void *data;
    size_t data_size;
    if (!parse_request(&hipc, &header, &data, &data_size)) return false;
    switch (header->command_id) {
    case PTC_IPC_CMD_GET_VERSION: handle_get_version(); break;
    case PTC_IPC_CMD_SUBMIT_REQUEST: handle_submit(server, &hipc, data, data_size); break;
    case PTC_IPC_CMD_GET_RESULT: handle_get_result(server, &hipc, data, data_size); break;
    case PTC_IPC_CMD_NOTIFY_STORAGE_CHANGED: eventFire(&server->wake_event); make_response(0, NULL, 0); break;
#ifndef PLAYWISE_DEVICE_LAB
    case PTC_IPC_CMD_SUBSCRIBE_REASON_WAKE:
        handle_reason_subscribe(server, server->sessions[index], data, data_size);
        break;
    case PTC_IPC_CMD_UPDATE_REASON_READY:
        handle_reason_ready_update(server, server->sessions[index], data, data_size);
        break;
    case PTC_IPC_CMD_QUERY_REASON_READY:
        handle_reason_ready_query(server, data, data_size);
        break;
    case PTC_IPC_CMD_REQUEST_WAKE_REASON_RECHECK:
        handle_reason_wake_recheck(server, data, data_size);
        break;
    case PTC_IPC_CMD_UPDATE_NET_HEARTBEAT:
        update_heartbeat(server, server->sessions[index], hipc.pid, data, data_size);
        break;
    case PTC_IPC_CMD_QUERY_NET_HEARTBEAT:
        make_response(0, &server->net_heartbeat, sizeof(server->net_heartbeat));
        break;
    case PTC_IPC_CMD_UPDATE_INPUT_OWNER:
        update_input_owner(server, server->sessions[index], data, data_size);
        break;
    case PTC_IPC_CMD_QUERY_INPUT_OWNER:
        make_response(0, &server->input_owner, sizeof(server->input_owner));
        break;
#else
    (void)index;
#endif
    default: make_response(MAKERESULT(Module_Libnx, LibnxError_BadInput), NULL, 0); break;
    }
    return true;
}

static void ipc_thread(void *arg)
{
    PtcIpcServer *server = (PtcIpcServer *)arg;
    Handle reply = INVALID_HANDLE;
    while (server->running) {
        Handle handles[9];
        s32 index = -1;
        unsigned int i;
        Result rc;
        handles[0] = server->port;
        for (i = 0; i < server->session_count; ++i) handles[i + 1] = server->sessions[i];
        rc = svcReplyAndReceive(&index, handles, (s32)(server->session_count + 1), reply, UINT64_MAX);
        reply = INVALID_HANDLE;
        if (R_FAILED(rc)) {
            if (index > 0 && (unsigned int)index <= server->session_count) {
                close_session(server, index - 1);
            }
            continue;
        }
        if (index == 0) {
            Handle session;
            if (R_SUCCEEDED(svcAcceptSession(&session, server->port))) {
                if (server->session_count < 8) server->sessions[server->session_count++] = session;
                else svcCloseHandle(session);
            }
        } else if (index > 0 && (unsigned int)index <= server->session_count) {
            Handle session = server->sessions[index - 1];
            if (dispatch(server, index - 1)) reply = session;
            else close_session(server, index - 1);
        }
    }
}

bool ptc_ipc_server_start(PtcIpcServer *server, PtcSysmodule *sysmodule)
{
    if (!server || !sysmodule) return false;
    memset(server, 0, sizeof(*server));
    server->sysmodule = sysmodule;
    mutexInit(&server->storage_mutex);
#ifndef PLAYWISE_DEVICE_LAB
    mutexInit(&server->reason_mutex);
#endif
    if (R_FAILED(eventCreate(&server->wake_event, true))) return false;
    if (R_FAILED(eventCreate(&server->error_event, false))) { eventClose(&server->wake_event); return false; }
    if (R_FAILED(eventCreate(&server->completed_event, false))) {
        eventClose(&server->error_event);
        eventClose(&server->wake_event);
        return false;
    }
    eventFire(&server->completed_event);
    if (R_FAILED(smRegisterServiceCmif(&server->port, smEncodeName(PTC_IPC_SERVICE_NAME), false, 8))) {
        eventClose(&server->completed_event);
        eventClose(&server->error_event);
        eventClose(&server->wake_event);
        return false;
    }
    server->registered = true;
    server->running = true;
    server->accepting = true;
    if (R_FAILED(threadCreate(&server->thread, ipc_thread, server, NULL, 0x8000, 45, -2)) || R_FAILED(threadStart(&server->thread))) {
        ptc_ipc_server_stop(server);
        return false;
    }
    return true;
}

void ptc_ipc_server_stop(PtcIpcServer *server)
{
    unsigned int i;
    if (!server) return;
    server->running = false;
#ifndef PLAYWISE_DEVICE_LAB
    mutexLock(&server->reason_mutex);
    server->reason_stopping = true;
    for (i = 0; i < 8; ++i) {
        PtcIpcReasonSubscriber *subscriber = &server->reason_subscribers[i];
        if (subscriber->session != INVALID_HANDLE) eventClose(&subscriber->event);
        subscriber->session = INVALID_HANDLE;
    }
    server->reason_ready_valid = false;
    server->reason_wake_recheck = false;
    server->reason_ready_session = INVALID_HANDLE;
    memset(&server->reason_ready, 0, sizeof(server->reason_ready));
    mutexUnlock(&server->reason_mutex);
#endif
    for (i = 0; i < server->session_count; ++i) svcCloseHandle(server->sessions[i]);
    for (i = 0; i < PTC_IPC_MAX_WAITERS; ++i) if (server->waiters[i].active) eventClose(&server->waiters[i].completion);
    if (server->registered) { svcCloseHandle(server->port); smUnregisterServiceCmif(smEncodeName(PTC_IPC_SERVICE_NAME)); }
    eventClose(&server->completed_event);
    eventClose(&server->error_event);
    eventClose(&server->wake_event);
}

bool ptc_ipc_server_wait(PtcIpcServer *server, uint32_t timeout_ms)
{
    if (!server) return false;
    return R_SUCCEEDED(eventWait(&server->wake_event, (u64)timeout_ms * 1000000ULL));
}

void ptc_ipc_server_signal_completed(PtcIpcServer *server)
{
    unsigned int i;
    if (!server) return;
    mutexLock(&server->storage_mutex);
    for (i = 0; i < PTC_IPC_MAX_WAITERS; ++i) {
        char path[320];
        char result[PTC_IPC_MAX_RESULT_SIZE + 1];
        if (!server->waiters[i].active || server->waiters[i].signaled) continue;
        snprintf(path, sizeof(path), "%s/results/%s.json", server->sysmodule->app_root, server->waiters[i].request_id);
        if (server->sysmodule->storage->vtable->read_text(server->sysmodule->storage, path, result, sizeof(result))) {
            PtcIpcResultCacheEntry *entry = &server->result_cache[server->result_cache_next++ % PTC_IPC_RESULT_CACHE_SIZE];
            snprintf(entry->request_id, sizeof(entry->request_id), "%s", server->waiters[i].request_id);
            snprintf(entry->json, sizeof(entry->json), "%s", result);
            entry->length = (uint32_t)strlen(result);
            entry->active = true;
            eventFire(&server->waiters[i].completion);
            server->waiters[i].signaled = true;
        } else {
            snprintf(path, sizeof(path), "%s/inbox/done/%s.json", server->sysmodule->app_root, server->waiters[i].request_id);
            if (server->sysmodule->storage->vtable->exists(server->sysmodule->storage, path)) {
                eventFire(&server->waiters[i].completion);
                server->waiters[i].signaled = true;
            }
        }
    }
    mutexUnlock(&server->storage_mutex);
}

void ptc_ipc_server_lock_storage(PtcIpcServer *server) { if (server) mutexLock(&server->storage_mutex); }
void ptc_ipc_server_unlock_storage(PtcIpcServer *server) { if (server) mutexUnlock(&server->storage_mutex); }
#endif
