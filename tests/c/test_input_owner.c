#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../../companion/input_owner.h"
#include "../../platform/host/mem_storage.h"
#include "../../third_party/cjson/cJSON.h"

static PtcMemStorage mem;
static PtcInputOwnerWriter writer;
static PtcInputOwnerReader reader;
static PtcStorageVTable hooked;
static const PtcStorageVTable *original;
static int failures, writes;
static bool interleave, blocked_during_gap;
static unsigned runtime_stats, runtime_status_reads, slot_stats, slot_status_reads;
static const char *RELEASE = "playwise-test+aaaaaaaaaaaa.1234567890abcdef";
static const char *RUNTIME = "app/handover/runtime-ready.json";
static const char *SLOT0 = "app/support/overlay-input-0123456789abcdef-0.json";
static const char *SLOT1 = "app/support/overlay-input-0123456789abcdef-1.json";
static const uint64_t START = UINT64_C(2000000000);

static void check(bool ok, const char *label)
{
    if (!ok) { fprintf(stderr, "FAIL input owner: %s\n", label); ++failures; }
}

static bool write_hook(PtcStorage *storage, const char *path, const char *text)
{
    ++writes;
    if (interleave && !strcmp(path, SLOT0)) {
        interleave = false;
        (void)original->remove_path(storage, path);
        blocked_during_gap = ptc_input_owner_block(&reader, START + PTC_INPUT_OWNER_RENEW_NS, true);
    }
    return original->write_text_atomic(storage, path, text);
}

static void put(const char *path, const char *value)
{
    check(mem.storage.vtable->write_text_atomic(&mem.storage, path, value), "fixture write");
}

static void runtime(const char *release, const char *boot)
{
    char text[384];
    snprintf(text, sizeof(text), "{\"profile\":\"release\",\"release_id\":\"%s\",\"boot_id\":\"%s\"}", release, boot);
    put(RUNTIME, text);
}

static void fixture(void)
{
    ptc_mem_storage_init(&mem);
    original = mem.storage.vtable;
    hooked = *original;
    hooked.write_text_atomic = write_hook;
    mem.storage.vtable = &hooked;
    writes = 0;
    interleave = blocked_during_gap = false;
    runtime(RELEASE, "0123456789abcdef");
    put("app/state.json", "business-state-remains-unchanged");
    ptc_input_owner_writer_init(&writer, &mem.storage, "app", RELEASE, UINT64_C(1000000000));
    ptc_input_owner_reader_init(&reader, &mem.storage, "app", RELEASE);
}

static void change(const char *path, const char *key, cJSON *value)
{
    char text[512];
    cJSON *root;
    char *encoded;
    check(mem.storage.vtable->read_text(&mem.storage, path, text, sizeof(text)), "read mutation fixture");
    root = cJSON_Parse(text);
    cJSON_DeleteItemFromObjectCaseSensitive(root, key);
    cJSON_AddItemToObject(root, key, value);
    encoded = cJSON_PrintUnformatted(root);
    put(path, encoded);
    free(encoded);
    cJSON_Delete(root);
}

static bool count_metadata(PtcStorage *storage, const char *path, PtcStorageMetadata *out)
{
    if (!strcmp(path, RUNTIME)) ++runtime_stats;
    else if (strstr(path, "/support/overlay-input-")) ++slot_stats;
    return original->metadata(storage, path, out);
}

static PtcStorageReadResult read_owner_status(PtcStorage *storage, const char *path, char *out, size_t size)
{
    PtcStorageMetadata metadata;
    if (!strcmp(path, RUNTIME)) ++runtime_status_reads;
    else if (strstr(path, "/support/overlay-input-")) ++slot_status_reads;
    else check(false, "unexpected owner path");
    if (original->read_text(storage, path, out, size)) return PTC_STORAGE_READ_OK;
    return original->metadata(storage, path, &metadata) && metadata.type == PTC_STORAGE_ENTRY_MISSING
        ? PTC_STORAGE_READ_MISSING : PTC_STORAGE_READ_FAILED;
}

static void test_notification_suppression_reads(void)
{
    fixture();
    hooked.metadata = count_metadata;
    runtime_stats = runtime_status_reads = slot_stats = 0;
    check(!ptc_input_owner_suppress_notification(&reader, START) &&
        runtime_stats == 1 && slot_stats == 2, "adapter without read status retains metadata and slot checks");

    hooked.read_text_status = read_owner_status;
    runtime_stats = slot_stats = 0;
    uint64_t now = START + PTC_INPUT_OWNER_POLL_NS;
    check(!ptc_input_owner_suppress_notification(&reader, now) &&
        runtime_status_reads == 1 && runtime_stats == 0 && slot_stats == 2,
        "notification saves one runtime stat and still checks both slots");
    check(!ptc_input_owner_suppress_notification(&reader, now + 1) && runtime_status_reads == 1 && slot_stats == 2,
        "calls within the original lease polling window add no file reads");

    check(ptc_input_owner_acquire(&writer, now + 2) &&
        ptc_input_owner_confirm(&mem.storage, "app", RELEASE, "0123456789abcdef", writer.owner, now + 3) &&
        runtime_stats == 0 && runtime_status_reads == 3, "physical ownership and ACK each read the current runtime");
    now += PTC_INPUT_OWNER_POLL_NS;
    check(ptc_input_owner_suppress_notification(&reader, now), "fresh visible input owner suppresses notification");
    ptc_input_owner_release(&writer, now + 1);
    mem.fail_read_path_contains = "runtime-ready";
    now += PTC_INPUT_OWNER_POLL_NS;
    check(ptc_input_owner_suppress_notification(&reader, now), "an unreadable runtime still suppresses after release");
    mem.fail_read_path_contains = NULL;
    put(RUNTIME, "{}");
    now += PTC_INPUT_OWNER_POLL_NS;
    check(ptc_input_owner_suppress_notification(&reader, now), "invalid runtime still suppresses");
    check(original->remove_path(&mem.storage, RUNTIME), "remove runtime fixture");
    now += PTC_INPUT_OWNER_POLL_NS;
    check(!ptc_input_owner_suppress_notification(&reader, now), "known absence with a released lease retains recovery");
    runtime(RELEASE, "fedcba9876543210");
    now += PTC_INPUT_OWNER_POLL_NS;
    check(!ptc_input_owner_suppress_notification(&reader, now) &&
        !strcmp(reader.context.boot, "fedcba9876543210"), "next poll binds a different boot from disk");
}

static void test_active_input_reads(void)
{
    fixture();
    hooked.metadata = count_metadata;
    hooked.read_text_status = read_owner_status;
    check(ptc_input_owner_acquire(&writer, START), "seed a visible pair");
    check(ptc_input_owner_block(&reader, START + 1, true), "observe both slots");
    ptc_input_owner_release(&writer, START + 2);
    uint64_t now = reader.next_poll_ns;
    check(!ptc_input_owner_block(&reader, now, false), "release acknowledged on neutral frame");
    runtime_status_reads = slot_status_reads = runtime_stats = slot_stats = 0;
    for (unsigned frame = 0; frame < 50; ++frame) {
        now += UINT64_C(20000000);
        check(!ptc_input_owner_block(&reader, now, true), "released owner permits physical input");
    }
    check(runtime_status_reads == 50 && slot_status_reads == 100 && !runtime_stats && !slot_stats,
        "50 allowed frames read all 150 files without redundant metadata");
    mem.fail_read_path_contains = "-0.json";
    check(ptc_input_owner_block(&reader, now + 1, true), "unreadable warm slot blocks the first key");
    mem.fail_read_path_contains = NULL;
    check(original->remove_path(&mem.storage, SLOT0) && original->remove_path(&mem.storage, SLOT1) &&
        !ptc_input_owner_block(&reader, reader.next_poll_ns, false), "confirmed removal clears warm slots");
    slot_status_reads = slot_stats = 0;
    check(!ptc_input_owner_block(&reader, reader.next_poll_ns, true) && !slot_status_reads && slot_stats == 2,
        "empty slots return to single metadata probes");
    check(ptc_input_owner_acquire(&writer, reader.last_ns + 1) &&
        ptc_input_owner_block(&reader, reader.last_ns + 2, true), "recreated leases block the next input");
}

static unsigned parse_allocations, fresh_reads;
static void *count_json_alloc(size_t size) { ++parse_allocations; return malloc(size); }
static bool count_read(PtcStorage *storage, const char *path, char *out, size_t size)
{
    ++fresh_reads;
    return original->read_text(storage, path, out, size);
}

static void test_fresh_byte_cache(void)
{
    fixture();
    check(ptc_input_owner_acquire(&writer, START), "acquire for parsed cache");
    hooked.read_text = count_read;
    cJSON_Hooks hooks = {count_json_alloc, free};
    cJSON_InitHooks(&hooks);
    parse_allocations = fresh_reads = 0;
    check(ptc_input_owner_block(&reader, START + 1, true), "warm reader remains blocked");
    unsigned cold_allocations = parse_allocations;
    check(cold_allocations > 0 && fresh_reads == 3, "cold parse reads all three files");
    parse_allocations = fresh_reads = 0;
    uint64_t now = START + 1;
    for (unsigned i = 0; i < 32; ++i) {
        now += PTC_INPUT_OWNER_POLL_NS;
        check(ptc_input_owner_block(&reader, now, true), "cached reader remains blocked");
        check(ptc_input_owner_accept(&writer, now), "fresh writer identity accepted");
    }
    check(parse_allocations == 0 && fresh_reads == 128,
        "32 due reader/writer checks allocate no JSON but retain 128 fresh reads");
    printf("input-owner cache: cold=%u allocations, repeated=0 allocations, fresh_reads=%u\n",
        cold_allocations, fresh_reads);
    mem.fail_read_path_contains = "runtime-ready";
    now += PTC_INPUT_OWNER_POLL_NS;
    check(!ptc_input_owner_accept(&writer, now), "failed read cannot use cached runtime");
    check(ptc_input_owner_block(&reader, now, true), "failed runtime remains unknown");
    mem.fail_read_path_contains = NULL;
    ptc_input_owner_release(&writer, now + 1);
    now += PTC_INPUT_OWNER_POLL_NS;
    check(ptc_input_owner_block(&reader, now, true), "new release bytes drain held input");
    now += PTC_INPUT_OWNER_POLL_NS;
    check(!ptc_input_owner_block(&reader, now, false),
        "neutral input observes fresh release bytes");
    put(SLOT0, "{}");
    check(ptc_input_owner_block(&reader, now + 1, true),
        "malformed replacement never reuses cached release");
    runtime(RELEASE, "fedcba9876543210");
    check(!ptc_input_owner_block(&reader, now + PTC_INPUT_OWNER_POLL_NS + 1, false) &&
        !strcmp(reader.context.boot, "fedcba9876543210"), "same-sized boot change rebinds and invalidates slots");
    cJSON_InitHooks(NULL);
}

static bool renew_hint(void *ctx, const char *boot, const char *owner, uint64_t expires)
{
    check(!strcmp(boot, "0123456789abcdef") && !strcmp(owner, writer.owner), "hint binds the same lease");
    *(uint64_t *)ctx = expires;
    return true;
}

static bool blocked_hint(void *ctx, const char *boot, uint64_t now)
{
    return !strcmp(boot, "0123456789abcdef") && *(uint64_t *)ctx > now;
}

static void test_ipc_lease_budget(void)
{
    fixture();
    uint64_t hint = 0;
    writer.renew_ipc = renew_hint;
    writer.ipc_ctx = &hint;
    reader.blocked_ipc = blocked_hint;
    reader.ipc_ctx = &hint;
    check(ptc_input_owner_acquire(&writer, START), "IPC lease also has a durable pair");
    int initial = writes;
    check(ptc_input_owner_block(&reader, START + 1, true), "visible lease blocks input");
    hooked.read_text = count_read;
    fresh_reads = 0;
    check(ptc_input_owner_block(&reader, START + PTC_INPUT_OWNER_POLL_NS + 1, true) && !fresh_reads,
        "IPC may repeat a denial without reading SD");
    for (unsigned k = 1; k <= 360; ++k) {
        uint64_t now = START + k * PTC_INPUT_OWNER_RENEW_NS;
        check(ptc_input_owner_maintain(&writer, now) && hint == writer.expires_ns &&
            ptc_input_owner_confirm(&mem.storage, "app", RELEASE, writer.context.boot, writer.owner, now + 1),
            "legacy readers and ACK retain a live SD lease throughout an IPC hour");
    }
    check(writes == initial + 180, "one hour needs 180 SD renewals with IPC");
    writer.renew_ipc = NULL;
    hint = 0;
    uint64_t now = START + 361 * PTC_INPUT_OWNER_RENEW_NS;
    check(ptc_input_owner_maintain(&writer, now) && writes == initial + 181 &&
        ptc_input_owner_block(&reader, now + 1, true), "disconnect resumes SD renewal and fresh denial");
    ptc_input_owner_release(&writer, now + 2);
    check(!ptc_input_owner_block(&reader, now + PTC_INPUT_OWNER_POLL_NS + 2, false), "neutral after SD release");
}

static void test_blocked_input_read_budget(void)
{
    fixture();
    check(ptc_input_owner_acquire(&writer, START), "acquire before held-input budget");
    hooked.read_text = count_read;
    hooked.metadata = count_metadata;
    fresh_reads = runtime_stats = slot_stats = 0;
    int before_writes = writes;
    for (unsigned i = 0; i < 50; ++i)
        check(ptc_input_owner_block(&reader, START + 1 + i * UINT64_C(20000000), true),
            "every held-input frame stays blocked");
    check(fresh_reads == 12 && runtime_stats == 4 && slot_stats == 8 && writes == before_writes,
        "50 blocked frames audit four times: 12 reads plus 12 metadata checks, no writes");
    printf("input-owner held frames: 50, audits=%u, reads=%u, metadata=%u\n",
        runtime_stats, fresh_reads, runtime_stats + slot_stats);

    uint64_t now = START + UINT64_C(1000000000);
    ptc_input_owner_release(&writer, now);
    unsigned before_reads = fresh_reads;
    check(ptc_input_owner_block(&reader, now + 1, true) && fresh_reads == before_reads,
        "release cannot turn a cached denial into an accepted held key");
    check(ptc_input_owner_block(&reader, now + 2, false), "early neutral frame keeps the denial");
    now = reader.next_poll_ns;
    check(!ptc_input_owner_block(&reader, now, false), "due neutral frame reads and acknowledges release");
    before_reads = fresh_reads;
    check(!ptc_input_owner_block(&reader, now + 1, true) && fresh_reads == before_reads + 3,
        "allowed physical input always freshly reads runtime and both slots");
    check(ptc_input_owner_acquire(&writer, now + 2), "new Overlay can take ownership inside polling window");
    check(ptc_input_owner_block(&reader, now + 3, true), "first key sees new ownership immediately");

    ptc_input_owner_release(&writer, now + 4);
    mem.fail_read_path_contains = "runtime-ready";
    now = reader.next_poll_ns;
    check(ptc_input_owner_block(&reader, now, false), "read failure cannot unblock a released owner");
    before_reads = fresh_reads;
    for (unsigned i = 1; i < 100; ++i)
        check(ptc_input_owner_block(&reader, now + i, true), "unknown owner keeps blocking held input");
    check(fresh_reads == before_reads, "unknown ownership also has bounded retry reads");
    check(ptc_input_owner_block(&reader, now + 98, false) && reader.last_ns == now + 99,
        "clock rollback between skipped polls is detected and remains blocked");
    mem.fail_read_path_contains = NULL;
    check(ptc_input_owner_block(&reader, now + PTC_INPUT_OWNER_POLL_NS, true),
        "successful retry still requires neutral input");
    check(!ptc_input_owner_block(&reader, now + 2 * PTC_INPUT_OWNER_POLL_NS, false),
        "repaired storage and a due neutral frame restore input");
}

static void test_release_mismatch_distinction(void)
{
    fixture();
    check(!ptc_input_owner_runtime_release_mismatch(&writer),
        "matching release_id is not a release mismatch");

    runtime("playwise-newer-release+111111111111.fedcba9876543210", "fedcba9876543210");
    check(!ptc_input_owner_acquire(&writer, START) && writer.release_mismatch,
        "acquire sets release_mismatch when valid runtime carries another release_id");
    check(ptc_input_owner_runtime_release_mismatch(&writer) && writer.release_mismatch,
        "runtime_release_mismatch returns true only for another valid release_id");

    check(original->remove_path(&mem.storage, RUNTIME), "remove runtime for absent check");
    check(!ptc_input_owner_runtime_release_mismatch(&writer) && !writer.release_mismatch,
        "missing runtime is not reported as release_mismatch");
    check(!ptc_input_owner_acquire(&writer, START + 1) && !writer.release_mismatch,
        "acquire with missing runtime leaves release_mismatch false");

    put(RUNTIME, "{not-valid-json");
    check(!ptc_input_owner_runtime_release_mismatch(&writer) && !writer.release_mismatch,
        "corrupt runtime is not reported as release_mismatch");

    runtime(RELEASE, "0123456789abcdef");
    mem.fail_read_path_contains = "runtime-ready";
    check(!ptc_input_owner_runtime_release_mismatch(&writer) && !writer.release_mismatch,
        "read failure is not reported as release_mismatch");
    mem.fail_read_path_contains = NULL;

    runtime(RELEASE, "fedcba9876543210");
    check(!ptc_input_owner_runtime_release_mismatch(&writer) && !writer.release_mismatch,
        "same release with new boot_id is not reported as release_mismatch");

    runtime(RELEASE, "0123456789abcdef");
    check(ptc_input_owner_acquire(&writer, START + 2) && !writer.release_mismatch,
        "matching release acquire succeeds and clears release_mismatch");
    runtime("playwise-newer-release+222222222222.0123456789abcdef", "1122334455667788");
    check(!ptc_input_owner_accept(&writer, START + 3) && writer.release_mismatch,
        "accept detects mid-session release switch");

    fixture();
    check(ptc_input_owner_acquire(&writer, START), "acquire before maintain release switch");
    runtime("playwise-newer-release+333333333333.0123456789abcdef", "8877665544332211");
    check(!ptc_input_owner_maintain(&writer, START + PTC_INPUT_OWNER_RENEW_NS) && writer.release_mismatch,
        "maintain detects release switch on renewal");
}

int main(void)
{
    char text[512], foreign[512];
    int count;
    fixture();
    check(!ptc_input_owner_block(&reader, START, true), "no owner leaves normal NRO input enabled");
    check(!ptc_input_owner_begin_ui(&writer), "no ready handshake before ownership");
    check(ptc_input_owner_acquire(&writer, START), "acquire both visible slots");
    check(ptc_input_owner_confirm(&mem.storage, "app", RELEASE, "0123456789abcdef", writer.owner, START + 1),
        "draw acknowledgement requires matching live runtime and owner");
    check(!ptc_input_owner_confirm(&mem.storage, "app", RELEASE, "fedcba9876543210", writer.owner, START + 1),
        "other boot cannot confirm display");
    check(ptc_input_owner_begin_ui(&writer) && !ptc_input_owner_begin_ui(&writer), "ready handshake starts once after ownership");
    check(ptc_input_owner_block(&reader, START + 1, true), "even first leaked key is blocked before any prior observation");
    check(ptc_input_owner_block(&reader, START + 2, false), "neutral input does not release a visible owner");
    ptc_input_owner_release(&writer, START + 3);
    check(!ptc_input_owner_confirm(&mem.storage, "app", RELEASE, "0123456789abcdef", writer.owner, START + 4),
        "released owner cannot confirm display");
    check(ptc_input_owner_block(&reader, START + 4, true), "held key is drained after hide");
    check(!ptc_input_owner_block(&reader, START + PTC_INPUT_OWNER_POLL_NS + 4, false), "neutral frame acknowledges release");
    check(!ptc_input_owner_block(&reader, START + PTC_INPUT_OWNER_POLL_NS + 5, true), "new key works after release");
    count = writes;
    ptc_input_owner_release(&writer, START + PTC_INPUT_OWNER_RENEW_NS);
    check(writes == count, "exit after hide does not extend released lease");
    check(ptc_input_owner_acquire(&writer, START + PTC_INPUT_OWNER_RENEW_NS + 1), "re-show has a new visible epoch");
    check(!ptc_input_owner_begin_ui(&writer), "normal re-show does not repeat the recovery handshake");
    check(ptc_input_owner_block(&reader, START + PTC_INPUT_OWNER_RENEW_NS + 2, true), "new visible epoch blocks again");

    fixture();
    check(ptc_input_owner_acquire(&writer, START), "lease for renewal gap");
    interleave = true;
    check(ptc_input_owner_maintain(&writer, START + PTC_INPUT_OWNER_RENEW_NS), "renew while one slot is being replaced");
    check(blocked_during_gap, "other slot prevents an input gap during remove/rename");
    count = writes;
    check(ptc_input_owner_maintain(&writer, START + PTC_INPUT_OWNER_RENEW_NS + 1) && writes == count,
          "heartbeat is limited, not one SD write per frame");
    ptc_input_owner_release(&writer, START + PTC_INPUT_OWNER_RENEW_NS + 2);
    ptc_input_owner_reader_init(&reader, &mem.storage, "app", RELEASE);
    check(ptc_input_owner_block(&reader, START + PTC_INPUT_OWNER_RENEW_NS + 3, true), "late reader drains release even if it missed visibility");
    check(!ptc_input_owner_block(&reader, START + PTC_INPUT_OWNER_RENEW_NS + PTC_INPUT_OWNER_POLL_NS + 3, false), "late reader recovers on neutral");

    fixture();
    check(ptc_input_owner_acquire(&writer, START), "lease before simulated crash");
    check(ptc_input_owner_block(&reader, START + PTC_INPUT_OWNER_LEASE_NS - 1, true), "crashed owner blocks until absolute expiry");
    check(!ptc_input_owner_maintain(&writer, START + PTC_INPUT_OWNER_LEASE_NS), "late producer cannot revive expired lease");
    check(ptc_input_owner_block(&reader, START + PTC_INPUT_OWNER_LEASE_NS + 1, true), "expiry still drains held input");
    check(!ptc_input_owner_block(&reader, START + PTC_INPUT_OWNER_LEASE_NS + PTC_INPUT_OWNER_POLL_NS + 1, false), "expired owner does not permanently trap NRO");
    check(!ptc_input_owner_block(&reader, START + PTC_INPUT_OWNER_LEASE_NS + PTC_INPUT_OWNER_POLL_NS + 2, true), "fresh key after crash expiry works");

    fixture();
    mem.fail_write_path_contains = "-1.json";
    check(!ptc_input_owner_acquire(&writer, START) && !writer.active, "partial initial write never enables Overlay actions");
    check(!ptc_input_owner_begin_ui(&writer), "failed acquisition cannot falsely verify Overlay readiness");
    check(ptc_input_owner_block(&reader, START + 1, true), "first published slot still protects NRO on partial failure");
    mem.fail_write_path_contains = NULL;
    ptc_input_owner_release(&writer, START + 2);
    check(!ptc_input_owner_block(&reader, START + PTC_INPUT_OWNER_POLL_NS + 2, false), "partial acquisition can release its owned record");

    fixture();
    check(ptc_input_owner_acquire(&writer, START), "lease before failed renew");
    mem.fail_writes = true;
    check(!ptc_input_owner_maintain(&writer, START + PTC_INPUT_OWNER_RENEW_NS) && writer.failed, "renew failure disables producer");
    count = writes;
    check(!ptc_input_owner_maintain(&writer, START + PTC_INPUT_OWNER_RENEW_NS + 1) && writes == count,
          "failed producer does not retry indefinitely");
    ptc_input_owner_release(&writer, START + PTC_INPUT_OWNER_RENEW_NS + 2);
    mem.fail_writes = false;
    check(!ptc_input_owner_block(&reader, START + PTC_INPUT_OWNER_LEASE_NS + 1, false), "failed release recovers at last absolute deadline");

    fixture();
    check(ptc_input_owner_acquire(&writer, START), "lease before ownership conflict");
    change(SLOT1, "owner_id", cJSON_CreateString("ffffffffffffffffffffffffffffffff"));
    check(mem.storage.vtable->read_text(&mem.storage, SLOT1, foreign, sizeof(foreign)), "read foreign owner");
    check(!ptc_input_owner_maintain(&writer, START + PTC_INPUT_OWNER_RENEW_NS), "another owner is not silently overwritten");
    ptc_input_owner_release(&writer, START + PTC_INPUT_OWNER_RENEW_NS + 1);
    check(mem.storage.vtable->read_text(&mem.storage, SLOT1, text, sizeof(text)) && !strcmp(text, foreign), "cleanup preserves foreign record");

    fixture();
    check(ptc_input_owner_acquire(&writer, START), "lease before malformed data");
    change(SLOT0, "visible", cJSON_CreateNumber(0));
    check(ptc_input_owner_block(&reader, START + 1, true), "malformed bool does not unlock NRO");
    check(!ptc_input_owner_maintain(&writer, START + PTC_INPUT_OWNER_RENEW_NS), "malformed lease disables producer at renewal");

    fixture();
    check(ptc_input_owner_acquire(&writer, START), "lease before identity change");
    runtime(RELEASE, "fedcba9876543210");
    check(!ptc_input_owner_maintain(&writer, START + PTC_INPUT_OWNER_RENEW_NS), "backend boot change stops old producer");
    check(!ptc_input_owner_block(&reader, START + PTC_INPUT_OWNER_RENEW_NS + 1, false), "old boot files do not own new boot input");
    runtime("older-release", "fedcba9876543210");
    check(!ptc_input_owner_block(&reader, START + PTC_INPUT_OWNER_RENEW_NS + 2, true), "normal hot update remains usable against known older backend");

    fixture();
    mem.fail_read_path_contains = "overlay-input-";
    check(ptc_input_owner_block(&reader, START, true), "unknown slot stat is not proof of no owner");
    check(!ptc_input_owner_acquire(&writer, START), "producer refuses unknown slot metadata");
    mem.fail_read_path_contains = NULL;
    check(!ptc_input_owner_block(&reader, START + PTC_INPUT_OWNER_POLL_NS, false), "neutral input recovers once absence is known");
    mem.fail_read_path_contains = "runtime-ready";
    check(ptc_input_owner_block(&reader, START + PTC_INPUT_OWNER_POLL_NS + 1, true), "unknown runtime cannot unlock a bound reader");
    mem.fail_read_path_contains = NULL;
    check(ptc_input_owner_block(&reader, START - 1, true), "clock rollback does not unlock input");
    check(!ptc_input_owner_block(&reader, START + 2 * PTC_INPUT_OWNER_POLL_NS + 2, false), "clock and neutral recovery");
    check(mem.storage.vtable->read_text(&mem.storage, "app/state.json", text, sizeof(text)) &&
          !strcmp(text, "business-state-remains-unchanged"), "lease never rewrites business state");

    fixture();
    check(ptc_input_owner_acquire(&writer, START), "lease before strict parsing checks");
    change(SLOT0, "expires_mono_ns", cJSON_CreateString("18446744073709551616"));
    check(ptc_input_owner_block(&reader, START + 1, true), "overflow deadline is unknown, not expired");
    change(SLOT0, "expires_mono_ns", cJSON_CreateString("032000000000"));
    check(ptc_input_owner_block(&reader, START + PTC_INPUT_OWNER_POLL_NS + 2, true), "noncanonical time is rejected");
    put(SLOT0, "{\"schema_version\":1,\"schema_version\":1}");
    check(ptc_input_owner_block(&reader, START + 2 * PTC_INPUT_OWNER_POLL_NS + 3, true), "duplicate keys are rejected");
    fixture();
    check(!ptc_input_owner_acquire(&writer, UINT64_MAX), "overflowing lease cannot enable Overlay");
    fixture();
    check(mem.storage.vtable->remove_path(&mem.storage, "app/handover/runtime-ready.json"), "remove initial runtime");
    check(!ptc_input_owner_block(&reader, START, true), "known absent initial backend preserves recovery UI");
    check(!ptc_input_owner_acquire(&writer, START), "Overlay cannot own input without a bound backend");
    fixture();
    mem.fail_reads = true;
    check(ptc_input_owner_block(&reader, START, true), "unknown initial storage is fail closed, unlike known absence");
    check(!ptc_input_owner_acquire(&writer, START), "unknown initial storage cannot activate Overlay");
    fixture();
    check(ptc_input_owner_acquire(&writer, START), "lease before future record");
    check(ptc_input_owner_block(&reader, START - 1, true), "future lease timestamp is unknown, not inactive");
    change(SLOT0, "backend_boot_id", cJSON_CreateString("fedcba9876543210"));
    check(ptc_input_owner_block(&reader, START + PTC_INPUT_OWNER_POLL_NS + 1, true), "wrong-boot lease in current path is rejected");
    check(!ptc_input_owner_maintain(&writer, START + PTC_INPUT_OWNER_RENEW_NS), "wrong-boot slot stops renewal");
    fixture();
    check(ptc_input_owner_acquire(&writer, START), "lease before an immediate backend change");
    runtime(RELEASE, "fedcba9876543210");
    check(!ptc_input_owner_accept(&writer, START + 1) && !writer.active,
          "physical input checks the backend before the next heartbeat");
    check(!ptc_input_owner_begin_ui(&writer), "changed backend cannot start a stale handshake");
    fixture();
    check(ptc_input_owner_acquire(&writer, START), "lease before unexpected release record");
    change(SLOT0, "visible", cJSON_CreateFalse());
    check(!ptc_input_owner_maintain(&writer, START + PTC_INPUT_OWNER_RENEW_NS),
          "producer cannot silently renew an unexpected released record");
    test_notification_suppression_reads();
    test_active_input_reads();
    test_fresh_byte_cache();
    test_blocked_input_read_budget();
    test_ipc_lease_budget();
    test_release_mismatch_distinction();
    if (failures) return 1;
    puts("PASS: bounded Overlay ownership, notification runtime read, atomic-gap protection and NRO neutral drain");
    return 0;
}
