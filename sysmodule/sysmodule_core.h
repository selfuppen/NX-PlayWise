#ifndef PTC_SYSMODULE_CORE_H
#define PTC_SYSMODULE_CORE_H

#include <stdbool.h>
#include <stdint.h>

#include "../platform/pctl.h"
#include "../platform/storage.h"
#include "../platform/time_provider.h"
#include "../platform/calendar_store.h"
#include "../platform/operation_mode.h"
#include "../common/rules/rules.h"
#include "runtime_state.h"
#include "../common/notification/reason_event.h"
#include "../common/usage/daily_summary.h"
#include "../common/usage/usage_timeline.h"

typedef struct {
    char app_root[96];
    PtcStorage *storage;
    bool (*config_random)(void *ctx, uint8_t *out, size_t size);
    void *config_random_ctx;
    PtcPctl *pctl;
    PtcTimeProvider *time_provider;
    PtcOperationModeProvider *operation_mode_provider;
    int64_t dock_last_sample_at;
    bool dock_boot_sampled;
    uint32_t scan_backoff_ms;
    uint16_t last_minute_day_index;
    uint16_t last_minute_of_day;
    uint16_t last_cleanup_day_index;
    uint16_t last_cleanup_minute;
    uint16_t last_overlay_cleanup_day_index;
    uint16_t last_overlay_cleanup_minute;
    bool minute_initialized;
    bool cleanup_initialized;
    bool cleanup_pending;
    bool overlay_input_cleanup_pending;
    bool overlay_input_cleanup_ran;
    bool startup_recovery_checked;
    bool disable_initialized;
    bool disable_present;
    bool quiescing;
    /* 唤醒提示：每个调度轮次末尾刷新，下一次唤醒计算与轮次到期探测直接复用，
       使同一轮次内的规则/日历与状态只加载一次。仅主循环线程读写，不跨进程；
       它们只决定何时执行完整轮次，完整轮次仍重新读取并校验全部输入。 */
    bool wait_hint_dock_policy;
    int64_t dock_recheck_at;
    int64_t dock_probe_at;
    PtcOperationMode dock_probe_mode;
    /* Exact bytes from the last matching fingerprint, never metadata alone. */
    char verified_build[2048];
    char verified_compatibility[768];
    char verified_environment[512];
    bool wait_hint_eye_valid;
    int64_t wait_hint_eye_deadline;
    /* 最近一次读到或写入的 setup 为 released 且带宽限期限时的到期秒，否则为 0。 */
    int64_t setup_activate_after_hint;
    char boot_id[24];
    PtcReasonObservation reason_observation;
    char config_cache_text[4096];
    PtcRules rules_cache;
    PtcRuntimeState state_cache;
    PtcStorageMetadata config_meta;
    PtcStorageMetadata rules_meta;
    PtcStorageMetadata state_meta;
    bool config_cache_valid;
    bool config_read_in_tick;
    bool rules_cache_valid;
    bool state_cache_valid;
    /* 采样合并落盘：0 表示每次都立即写入（Host 回归与 Device Lab 的默认值）。
       大于 0 时，仅用量采样字段单调前进的变化先留在 state_cache，距上次落盘满
       该秒数、出现任何控制相关变化、开始恢复事务、交接或退出时才写 state.json。
       state_persisted 是磁盘上最近一次成功写入或读回的内容。 */
    uint32_t state_persist_interval_s;
    uint32_t timestamp_persist_interval_s;
    bool state_dirty;
    bool state_persisted_valid;
    int64_t state_dirty_at;
    int64_t state_persisted_at;
    PtcRuntimeState state_persisted;
    /* Only reliable direct observations can be deferred. */
    bool coalesce_summary;
    bool summary_dirty;
    bool summary_retry;
    int64_t summary_saved_at;
    uint64_t summary_saved_ns;
    PtcDailySummaryRecord summary_latest;
    PtcUsageTimelineTracker timeline_tracker;
    PtcUsageTimelineDay timeline_current;
    bool timeline_loaded;
    bool timeline_dirty;
    bool timeline_retry;
    int64_t timeline_saved_at;
    uint32_t timeline_saved_total_s;
    PtcCalendarRuntime calendar_runtime;
    PtcCalendarValidation calendar_validation;
    /* Pending enforcement activity records waiting for apply confirmation. */
    uint8_t pending_activity_mask;
    uint16_t pending_eye_minutes;
    uint16_t pending_dock_minutes;
} PtcSysmodule;

void ptc_sysmodule_init(
    PtcSysmodule *sysmodule,
    const char *app_root,
    PtcStorage *storage,
    PtcPctl *pctl,
    PtcTimeProvider *time_provider);
void ptc_sysmodule_set_boot_id(PtcSysmodule *sysmodule, const char *boot_id);
int ptc_sysmodule_recover_processing(PtcSysmodule *sysmodule);
int ptc_sysmodule_bootstrap_setup(PtcSysmodule *sysmodule);
int ptc_sysmodule_process_all(PtcSysmodule *sysmodule);
int ptc_sysmodule_enforce_tick(PtcSysmodule *sysmodule);
uint32_t ptc_sysmodule_note_scan_result(PtcSysmodule *sysmodule, bool found_work);
uint32_t ptc_sysmodule_current_scan_interval(const PtcSysmodule *sysmodule);
uint32_t ptc_sysmodule_next_wait_ms(PtcSysmodule *sysmodule);
int ptc_sysmodule_scheduler_tick(PtcSysmodule *sysmodule, bool storage_notified);
/* 主循环在未收到 IPC 通知时用它决定是否执行完整轮次。elapsed_ms 为距上次完整
   轮次的单调时间。返回 false 表示此刻执行完整轮次不会产生任何可观察动作：
   没有待处理请求、标志变化、分钟/日期变化、到期的护眼或 setup 宽限，也未到
   队列扫描退避间隔。它不加载规则、状态或 setup，也不访问 PCTL。 */
bool ptc_sysmodule_tick_due(PtcSysmodule *sysmodule, uint32_t elapsed_ms);
int ptc_sysmodule_cleanup(PtcSysmodule *sysmodule);
int ptc_sysmodule_rollover_legacy_logs(PtcSysmodule *sysmodule);
bool ptc_sysmodule_refresh_caches(PtcSysmodule *sysmodule);
/* 把尚未落盘的采样状态写入 state.json。没有待写内容时直接返回 true；写入失败
   返回 false 并保留待写内容，下次调用重试。交接静默前与进程退出前必须调用。 */
bool ptc_sysmodule_flush_state(PtcSysmodule *sysmodule);
bool ptc_sysmodule_flush_summary(PtcSysmodule *sysmodule);
bool ptc_sysmodule_flush_timeline(PtcSysmodule *sysmodule);
#ifdef PLAYWISE_EDEN
/* Emulator-only synchronous bridge. Eden's host-backed SD filesystem cannot
   reliably rename open queue files across directories. */
void ptc_sysmodule_process_request_direct(PtcSysmodule *sysmodule,
    const char *request_text, const char *expected_request_id);
#endif

#endif
