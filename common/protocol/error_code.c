#include "error_code.h"

typedef struct {
    PtcErrorCode code;
    const char *reason;
    const char *message_zh;
} PtcErrorInfo;

static const PtcErrorInfo PTC_ERROR_TABLE[] = {
    {PTC_ERR_OK, "ok", "成功"},
    {PTC_ERR_UNSUPPORTED_VERSION, "unsupported_version", "不支持的协议版本"},
    {PTC_ERR_BAD_REQUEST, "bad_request", "请求格式无效"},
    {PTC_ERR_UNKNOWN_REQUEST_TYPE, "unknown_request_type", "未知请求类型"},
    {PTC_ERR_REQUEST_EXPIRED, "request_expired", "请求已过期"},
    {PTC_ERR_BAD_CODE, "bad_code", "授权码格式无效"},
    {PTC_ERR_BAD_TOKEN_VERSION, "bad_token_version", "授权码版本不支持"},
    {PTC_ERR_UNSUPPORTED_TOKEN_ACTION, "unsupported_action", "授权码动作不支持"},
    {PTC_ERR_BAD_SIGNATURE, "bad_signature", "授权码签名不匹配"},
    {PTC_ERR_BAD_CLOCK, "bad_clock", "系统时间不可用"},
    {PTC_ERR_WRONG_DATE, "wrong_date", "授权码不是今天有效"},
    {PTC_ERR_USED_TOKEN, "used_token", "授权码已经使用过"},
    {PTC_ERR_MINUTES_EXCEED_LIMIT, "minutes_exceed_limit", "加时时长超出范围或今日额度已达上限"},
    {PTC_ERR_CODE_COOLDOWN, "code_cooldown", "短码错误次数过多，请稍后再试"},
    {PTC_ERR_PASSCODE_USED_TODAY, "passcode_used_today", "该周期加时码本周期可用次数已用完"},
    {PTC_ERR_PASSCODE_DISABLED, "passcode_disabled", "该周期加时码已被家长停用"},
    {PTC_ERR_PASSCODE_EXPIRED, "passcode_expired", "该周期加时码尚未生效或已过有效期"},
    {PTC_ERR_PASSCODE_LIMIT_REACHED, "passcode_limit_reached", "周期加时码数量已达上限（最多 8 个）"},
    {PTC_ERR_PASSCODE_DUPLICATE, "passcode_duplicate", "该 8 位数字加时码已存在，请换一个数字"},
    {PTC_ERR_PASSCODE_NOT_FOUND, "passcode_not_found", "未找到对应的周期加时码"},
    {PTC_ERR_PASSCODE_CONFLICTS_PIN, "passcode_conflicts_pin", "周期加时码不能与家长密码相同"},
    {PTC_ERR_PASSCODE_DAY_NOT_ALLOWED, "passcode_day_not_allowed", "该周期加时码今日不适用（星期限制）"},
    {PTC_ERR_OFFLINE_CODE_QUOTA_EXHAUSTED, "offline_code_quota_exhausted", "该日期可用离线加时码编号已达上限（每天最多 512 个）"},
    {PTC_ERR_DISABLED, "disabled", "后台当前已禁用"},
    {PTC_ERR_UNLIMITED_NOT_ALLOWED, "unlimited_not_allowed", "今日不限时，加时码不可用"},
#ifdef PLAYWISE_DEVICE_LAB
    {PTC_ERR_RAW_BLOCK_NOT_VERIFIED, "raw_block_not_verified", "禁玩能力尚未验证"},
    {PTC_ERR_SUSPEND_NOT_VERIFIED, "suspend_not_verified", "1457 辅助事件尚未验证（不代表暂停能力）"},
    {PTC_ERR_PCTL_WRITE_NOT_VERIFIED, "pctl_write_not_verified", "家长控制写入能力尚未验证"},
    {PTC_ERR_PCTL_EFFECT_NOT_VERIFIED, "pctl_effect_not_verified", "家长控制运行时生效能力尚未验证"},
#endif
    {PTC_ERR_PCTL_EFFECT_NOT_OBSERVED, "pctl_effect_not_observed", "家长控制运行时未观察到生效"},
    {PTC_ERR_PCTL_RESTORE_FAILED, "pctl_restore_failed", "家长控制原始设置恢复失败，已进入禁用保护"},
    {PTC_ERR_SETUP_PENDING, "setup_pending", "首次设置尚未完成"},
    {PTC_ERR_RECOVERY_UNAVAILABLE, "recovery_unavailable", "没有可恢复的安装前设置"},
    {PTC_ERR_RECOVERY_FAILED, "recovery_failed", "恢复安装前家长控制状态失败"},
    {PTC_ERR_COMPATIBILITY_CONFIRMATION_REQUIRED, "compatibility_confirmation_required", "当前环境尚未认证，需要家长确认"},
    {PTC_ERR_PROTECTION_MODE, "protection_mode", "安全前置检查失败，已进入保护模式"},
    {PTC_ERR_HANDOVER_STATE_UNAVAILABLE, "handover_state_unavailable", "无法安全读取今天的额度，未启用额度管理"},
    {PTC_ERR_AUTONOMY_DISABLED, "autonomy_disabled", "家长尚未开启今日自主缓冲"},
    {PTC_ERR_DAILY_BUFFER_ALREADY_CLAIMED, "daily_buffer_already_claimed", "今天的自主缓冲已经领取"},
    {PTC_ERR_DAILY_BUFFER_LIMITED_ONLY, "daily_buffer_limited_only", "今日不限时，无法领取自主缓冲"},
    {PTC_ERR_BEDTIME_ACTIVE, "bedtime_active", "当前处于就寝限制时段，不能领取或兑换普通加时"},
    {PTC_ERR_BEDTIME_INSTANCE_NOT_ACTIVE, "bedtime_instance_not_active", "指定的就寝窗口不是当前窗口"},
    {PTC_ERR_BEDTIME_CONFIRMATION_REQUIRED, "bedtime_confirmation_required", "请先确认官方设置，并了解限制生效后的使用影响"},
    {PTC_ERR_BEDTIME_RECOVERY_FAILED, "bedtime_recovery_failed", "就寝限制恢复失败，请在浮窗中重试或恢复安装前状态"},
    {PTC_ERR_OVERLAY_UNVERIFIED, "overlay_unverified", "浮窗恢复通道尚未验证"},
    {PTC_ERR_EYE_CARE_BREAK_NOT_ACTIVE, "eye_care_break_not_active", "指定的护眼休息已结束或发生变化"},
    {PTC_ERR_EYE_CARE_CONFIRMATION_REQUIRED, "eye_care_confirmation_required", "请先确认官方暂停设置和浮窗恢复入口"},
    {PTC_ERR_EYE_CARE_ACTIVE, "eye_care_active", "当前正在护眼休息，请稍后再加时"},
    {PTC_ERR_CONFIG_BACKUP_INVALID, "config_backup_invalid", "配置备份格式或内容无效，请重新备份"},
    {PTC_ERR_CONFIG_BACKUP_CHANGED, "config_backup_changed", "配置备份已变化，请重新预览并确认"},
    {PTC_ERR_DOCK_ACTIVE, "dock_active", "当前受电视模式规则限制，请连接底座或由家长今日解除"},
    {PTC_ERR_SCHOOL_ACTIVE, "school_active", "现在是上课时间，暂时不能加时"},
    {PTC_ERR_SCHOOL_INSTANCE_NOT_ACTIVE, "school_instance_not_active", "这段上课时间已结束或发生变化，请刷新"},
    {PTC_ERR_SCHOOL_SKIP_LIMIT, "school_skip_limit", "跳过记录已满，请先取消一项或使用指定日期安排"},
    {PTC_ERR_DOCK_MODE_UNAVAILABLE, "dock_mode_unavailable", "无法确认主机使用模式，请刷新或由家长今日解除"},
    {PTC_ERR_DOCK_CONFIRMATION_REQUIRED, "dock_confirmation_required", "请先确认官方家长控制和浮窗恢复入口"},
    {PTC_ERR_DOCK_DATE_MISMATCH, "dock_date_mismatch", "日期已变化，请刷新后重新确认今日解除"},
    {PTC_ERR_DOCK_UNSUPPORTED, "dock_unsupported", "此主机不支持电视模式，不能开启仅允许电视模式"},
    {PTC_ERR_CONTROL_BUSY, "control_busy", "前一项控制设置尚待确认，请刷新状态后重试"},
    {PTC_ERR_PCTL_INIT_FAILED, "pctl_init_failed", "家长控制服务初始化失败"},
    {PTC_ERR_PCTL_READ_FAILED, "pctl_read_failed", "读取家长控制状态失败"},
    {PTC_ERR_PCTL_WRITE_FAILED, "pctl_write_failed", "写入家长控制设置失败"},
    {PTC_ERR_PCTL_BACKUP_FAILED, "pctl_backup_failed", "备份家长控制设置失败"},
    {PTC_ERR_PCTL_LAYOUT_MISMATCH, "pctl_layout_mismatch", "家长控制设置布局不匹配"},
    {PTC_ERR_STORAGE_READ_FAILED, "storage_read_failed", "读取存储文件失败"},
    {PTC_ERR_STORAGE_WRITE_FAILED, "storage_write_failed", "写入存储文件失败"},
    {PTC_ERR_CONFIG_INVALID, "config_invalid", "配置文件无效"},
    {PTC_ERR_RULES_INVALID, "rules_invalid", "规则文件无效"},
    {PTC_ERR_RELEASE_MANIFEST_INVALID, "release_manifest_invalid", "构建清单损坏或组件不一致"},
    {PTC_ERR_CALENDAR_INVALID, "calendar_invalid", "节假日日历文件无效或已改变"},
    {PTC_ERR_CALENDAR_CATALOG_CHANGED, "calendar_catalog_changed", "节假日日历库已更新，请重新预览"},
    {PTC_ERR_REMOTE_AUTH_REQUIRED, "remote_auth_required", "需要远程身份验证"},
    {PTC_ERR_REMOTE_AUTH_INVALID, "remote_auth_invalid", "远程签名或凭据无效"},
    {PTC_ERR_REMOTE_CHALLENGE_EXPIRED, "remote_challenge_expired", "远程验证挑战已过期"},
    {PTC_ERR_REMOTE_REPLAY_DETECTED, "remote_replay_detected", "检测到重复或过期的远程请求"},
    {PTC_ERR_REMOTE_AUTH_LOCKED, "remote_auth_locked", "远程验证失败次数过多，请稍后再试"},
    {PTC_ERR_REMOTE_REQUEST_FORBIDDEN, "remote_request_forbidden", "该操作不允许通过远程接口执行"},
    {PTC_ERR_REMOTE_RULES_CONFLICT, "remote_rules_conflict", "规则已被本机修改，请刷新后重试"},
    {PTC_ERR_REMOTE_QUIESCING, "remote_quiescing", "后台正在维护或重载，请稍后重试"},
};

static const PtcErrorInfo *ptc_error_info(PtcErrorCode code)
{
    unsigned int i;
    for (i = 0; i < sizeof(PTC_ERROR_TABLE) / sizeof(PTC_ERROR_TABLE[0]); ++i) {
        if (PTC_ERROR_TABLE[i].code == code) {
            return &PTC_ERROR_TABLE[i];
        }
    }
    return &PTC_ERROR_TABLE[2];
}

const char *ptc_error_reason(PtcErrorCode code)
{
    return ptc_error_info(code)->reason;
}

const char *ptc_error_message_zh(PtcErrorCode code)
{
    return ptc_error_info(code)->message_zh;
}
