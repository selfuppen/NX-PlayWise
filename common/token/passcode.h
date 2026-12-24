#ifndef PTC_TOKEN_PASSCODE_H
#define PTC_TOKEN_PASSCODE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define PTC_PASSCODE_MAX_COUNT 8u
#define PTC_PASSCODE_CODE_LEN 8u
#define PTC_PASSCODE_CODE_SIZE 9u
#define PTC_PASSCODE_LABEL_MAX_BYTES 24u
#define PTC_PASSCODE_LABEL_SIZE 25u
#define PTC_PASSCODE_MIN_MINUTES 1u
#define PTC_PASSCODE_MAX_MINUTES 240u
#define PTC_PASSCODE_STORE_FILE_SIZE 4096u
#define PTC_PASSCODE_LEDGER_LINE_SIZE 192u
#define PTC_PASSCODE_LEDGER_MAX_BYTES 65536u

typedef struct {
    uint32_t id;
    char label[PTC_PASSCODE_LABEL_SIZE];
    char code[PTC_PASSCODE_CODE_SIZE];
    uint16_t minutes;
    bool enabled;
    uint16_t start_day_index;
    uint16_t end_day_index; /* 0 means no expiration date */
    int64_t created_at;
} PtcDailyPasscode;

typedef struct {
    uint32_t next_id;
    size_t count;
    PtcDailyPasscode items[PTC_PASSCODE_MAX_COUNT];
} PtcDailyPasscodeStore;

typedef struct {
    uint16_t day_index;
    uint32_t passcode_id;
    int64_t used_at;
    uint16_t effective_minutes;
} PtcPasscodeUsageRecord;

bool ptc_passcode_code_valid(const char *code);
bool ptc_passcode_label_valid(const char *label);
bool ptc_passcode_item_valid(const PtcDailyPasscode *item, bool require_id);
bool ptc_passcode_is_effective_on_day(const PtcDailyPasscode *item, uint16_t day_index);

void ptc_passcode_store_init(PtcDailyPasscodeStore *store);
bool ptc_passcode_store_parse(const char *json_text, PtcDailyPasscodeStore *out);
bool ptc_passcode_store_format(
    const PtcDailyPasscodeStore *store,
    char *out,
    size_t out_size);
int ptc_passcode_store_find_by_code(const PtcDailyPasscodeStore *store, const char *code);
int ptc_passcode_store_find_by_id(const PtcDailyPasscodeStore *store, uint32_t id);

bool ptc_passcode_usage_parse_line(const char *line, PtcPasscodeUsageRecord *out);
bool ptc_passcode_usage_format_line(
    const PtcPasscodeUsageRecord *record,
    char *out,
    size_t out_size);

#endif
