#ifndef PTC_HOST_MEM_STORAGE_H
#define PTC_HOST_MEM_STORAGE_H

#include "../storage.h"

#define PTC_MEM_STORAGE_MAX_FILES 256
#define PTC_MEM_STORAGE_PATH_SIZE 320
#define PTC_MEM_STORAGE_TEXT_SIZE 8192
#define PTC_MEM_STORAGE_LARGE_FILE_COUNT 6
#define PTC_MEM_STORAGE_LARGE_TEXT_SIZE 131072

typedef struct {
    char path[PTC_MEM_STORAGE_PATH_SIZE];
    char text[PTC_MEM_STORAGE_TEXT_SIZE];
    size_t byte_len;
    bool is_binary;
    int64_t modified_unix_seconds;
    bool modified_time_valid;
    bool present;
} PtcMemStorageFile;

typedef struct {
    PtcStorage storage;
    PtcMemStorageFile files[PTC_MEM_STORAGE_MAX_FILES];
    char large_text[PTC_MEM_STORAGE_LARGE_FILE_COUNT][PTC_MEM_STORAGE_LARGE_TEXT_SIZE];
    int large_file_indices[PTC_MEM_STORAGE_LARGE_FILE_COUNT];
    bool fail_reads;
    const char *fail_read_path_contains;
    bool fail_writes;
    bool fail_appends;
    bool fail_renames;
    bool fail_removes;
    const char *fail_write_path_contains;
    const char *fail_write_path_contains_once;
    const char *fail_rename_path_contains;
    const char *fail_remove_path_contains;
    int64_t now_unix_seconds;
} PtcMemStorage;

void ptc_mem_storage_init(PtcMemStorage *mem);
PtcStorage *ptc_mem_storage_as_storage(PtcMemStorage *mem);
bool ptc_mem_storage_write_bytes(PtcMemStorage *mem, const char *path, const void *data, size_t size);

#endif
