#include "support_export.h"

#include <string.h>

static const char *const PTC_SUPPORT_FILES[] = {
    "build.json",
    "config.json",
    "rules.json",
    "state.json",
    "setup.json",
    "compatibility.json",
    "environment.json",
    "support/update-network.json",
    /* 后台冻结账本：休眠／唤醒区间与主循环轮次，不含任何凭据。 */
    "support/power-ledger.json",
    /* 浮窗隐藏态遥测快照：记录 IPC 续租、SD 回退计数与唤醒耗时，不含任何凭据。 */
    "support/reason-brief-receiver.json",
};

static const char *const PTC_SENSITIVE_MARKERS[] = {
    "\"grant_secret\"",
    "\"remote_secret\"",
    "\"pin_hash\"",
    "\"pin_salt\"",
    "\"offline_code\"",
    "\"nonce\"",
    "\"used_nonces\"",
    "\"used_passcodes\"",
    "passcodes.json",
    "credentials.json",
    "auth.json",
    "ledger/",
    "recovery/active",
};

size_t ptc_support_export_file_count(void)
{
    return sizeof(PTC_SUPPORT_FILES) / sizeof(PTC_SUPPORT_FILES[0]);
}

const char *ptc_support_export_file(size_t index)
{
    return index < ptc_support_export_file_count() ? PTC_SUPPORT_FILES[index] : NULL;
}

bool ptc_support_export_text_safe(const char *text)
{
    size_t index;
    if (!text) return false;
    for (index = 0; index < sizeof(PTC_SENSITIVE_MARKERS) / sizeof(PTC_SENSITIVE_MARKERS[0]); ++index) {
        if (strstr(text, PTC_SENSITIVE_MARKERS[index])) return false;
    }
    return true;
}
