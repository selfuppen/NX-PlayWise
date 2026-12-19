#include "fs_storage.h"

#include <dirent.h>
#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#ifdef __SWITCH__
#include <switch.h>
#endif

static void ensure_parent_dirs(const char *path)
{
    char tmp[320];
    size_t i;
    snprintf(tmp, sizeof(tmp), "%s", path);
    for (i = 0; tmp[i] != '\0'; ++i) {
        if (tmp[i] != '/') {
            continue;
        }
        tmp[i] = '\0';
        if (tmp[0] != '\0' && tmp[strlen(tmp) - 1] != ':') {
            (void)mkdir(tmp, 0777);
        }
        tmp[i] = '/';
    }
}

static PtcStorageReadResult fs_read_text_result(const char *path, char *out, size_t out_size)
{
    FILE *file;
    size_t read_size;
    int extra;
    if (!out || out_size == 0) {
        return PTC_STORAGE_READ_FAILED;
    }
    file = fopen(path, "rb");
    if (!file) {
        return errno == ENOENT ? PTC_STORAGE_READ_MISSING : PTC_STORAGE_READ_FAILED;
    }
    read_size = fread(out, 1, out_size - 1, file);
    extra = fgetc(file);
    {
        bool failed = ferror(file) != 0;
        if (fclose(file) != 0) failed = true;
        if (failed || extra != EOF || memchr(out, '\0', read_size) != NULL) {
            out[0] = '\0';
            return PTC_STORAGE_READ_FAILED;
        }
    }
    out[read_size] = '\0';
    return PTC_STORAGE_READ_OK;
}

static bool fs_read_text(PtcStorage *storage, const char *path, char *out, size_t out_size)
{
    (void)storage;
    return fs_read_text_result(path, out, out_size) == PTC_STORAGE_READ_OK;
}

static bool fs_replace_text(const char *path, const char *text)
{
    char tmp_path[352];
    FILE *file;
    size_t text_len;
    snprintf(tmp_path, sizeof(tmp_path), "%s.write", path);
    file = fopen(tmp_path, "wb");
    if (!file && errno == ENOENT) {
        ensure_parent_dirs(path);
        file = fopen(tmp_path, "wb");
    }
    if (!file) {
        return false;
    }
    text_len = strlen(text);
    if (fwrite(text, 1, text_len, file) != text_len) {
        fclose(file);
        remove(tmp_path);
        return false;
    }
    if (fclose(file) != 0) {
        remove(tmp_path);
        return false;
    }
    (void)remove(path);
    if (rename(tmp_path, path) != 0) {
        remove(tmp_path);
        return false;
    }
    return true;
}

static bool fs_write_text_atomic(PtcStorage *storage, const char *path, const char *text)
{
    (void)storage;
    if (!fs_replace_text(path, text)) return false;
#ifdef __SWITCH__
    fsdevCommitDevice("sdmc");
#endif
    return true;
}

static bool fs_write_text_transient(PtcStorage *storage, const char *path, const char *text)
{
    (void)storage;
    return fs_replace_text(path, text);
}

static bool fs_append_line(PtcStorage *storage, const char *path, const char *line)
{
    FILE *file;
    PtcFsStorage *fs = (PtcFsStorage *)storage->ctx;
    memset(&fs->last_append, 0, sizeof(fs->last_append));
    fs->last_append.open_attempts = 1;

    file = fopen(path, "ab");
    if (!file && errno == ENOENT) {
        ensure_parent_dirs(path);
        ++fs->last_append.open_attempts;
        file = fopen(path, "ab");
    }
#ifdef __SWITCH__
    /* The bounded read-only device run recorded fopen EIO + FS 0xE02.
       libnx maps unlisted FS Results to EIO. Include this observed pair only;
       retry before any bytes are written, never after write/close failure. */
    for (unsigned attempt = 0; !file && attempt < 50U &&
            (errno == EBUSY || errno == EACCES || errno == EAGAIN ||
             (errno == EIO && fsdevGetLastResult() == UINT32_C(0xE02))); ++attempt) {
        svcSleepThread(10000000LL);
        ++fs->last_append.open_attempts;
        file = fopen(path, "ab");
    }
#endif
    if (!file) {
        fs->last_append.stage = PTC_STORAGE_APPEND_OPEN;
        fs->last_append.system_errno = errno;
#ifdef __SWITCH__
        fs->last_append.platform_result = fsdevGetLastResult();
#endif
        return false;
    }
    if (fprintf(file, "%s\n", line) < 0) {
        int write_errno = errno;
        fs->last_append.stage = PTC_STORAGE_APPEND_WRITE;
        fs->last_append.system_errno = write_errno;
#ifdef __SWITCH__
        fs->last_append.platform_result = fsdevGetLastResult();
#endif
        fclose(file);
        errno = write_errno;
        return false;
    }
    if (fclose(file) != 0) {
        fs->last_append.stage = PTC_STORAGE_APPEND_CLOSE;
        fs->last_append.system_errno = errno;
#ifdef __SWITCH__
        fs->last_append.platform_result = fsdevGetLastResult();
#endif
        return false;
    }
    return true;
}

static bool fs_rename_path(PtcStorage *storage, const char *from, const char *to)
{
    (void)storage;
    ensure_parent_dirs(to);
    (void)remove(to);
    return rename(from, to) == 0;
}

static bool fs_remove_path(PtcStorage *storage, const char *path)
{
    (void)storage;
    return remove(path) == 0;
}

static bool fs_exists(PtcStorage *storage, const char *path)
{
    (void)storage;
    return access(path, F_OK) == 0;
}

static bool fs_list_json(PtcStorage *storage, const char *dir, char names[][128], size_t max, size_t *count)
{
    DIR *handle;
    struct dirent *entry;
    size_t found = 0;
    (void)storage;

    handle = opendir(dir);
    if (!handle) {
        *count = 0;
        return false;
    }
    while ((entry = readdir(handle)) != NULL && found < max) {
        size_t name_len = strlen(entry->d_name);
        if (name_len < 5 || strcmp(entry->d_name + name_len - 5, ".json") != 0) {
            continue;
        }
        if (name_len >= 128) {
            closedir(handle);
            return false;
        }
        memcpy(names[found], entry->d_name, name_len + 1);
        ++found;
    }
    closedir(handle);
    *count = found;
    return true;
}

static bool fs_metadata(PtcStorage *storage, const char *path, PtcStorageMetadata *out)
{
    struct stat info;
    (void)storage;
    if (!out) return false;
    memset(out, 0, sizeof(*out));
    if (stat(path, &info) != 0) {
        if (errno != ENOENT) return false;
        out->type = PTC_STORAGE_ENTRY_MISSING;
        return true;
    }
    out->type = S_ISREG(info.st_mode) ? PTC_STORAGE_ENTRY_FILE :
        (S_ISDIR(info.st_mode) ? PTC_STORAGE_ENTRY_DIRECTORY : PTC_STORAGE_ENTRY_UNKNOWN);
    out->modified_unix_seconds = (int64_t)info.st_mtime;
    out->modified_time_valid = info.st_mtime > 0;
    if (S_ISREG(info.st_mode) && info.st_size >= 0) {
        out->size = (uint64_t)info.st_size;
        out->size_valid = true;
    }
    return true;
}

static PtcStorageReadResult fs_read_text_status(PtcStorage *storage, const char *path, char *out, size_t out_size)
{
    PtcStorageReadResult result = fs_read_text_result(path, out, out_size);
    if (result != PTC_STORAGE_READ_MISSING) return result;
    /* A read-only open may report a file-type mismatch as not found. */
    PtcStorageMetadata metadata;
    return fs_metadata(storage, path, &metadata) && metadata.type == PTC_STORAGE_ENTRY_MISSING
        ? PTC_STORAGE_READ_MISSING : PTC_STORAGE_READ_FAILED;
}

static bool fs_fill_entry(const char *dir, const char *name, PtcStorageEntry *out)
{
    char path[352];
    struct stat info;
    size_t name_len = strlen(name);
    if (name_len >= sizeof(out->name)) return false;
    snprintf(path, sizeof(path), "%s/%s", dir, name);
    memset(out, 0, sizeof(*out));
    memcpy(out->name, name, name_len + 1);
    if (stat(path, &info) == 0) {
        out->type = S_ISREG(info.st_mode) ? PTC_STORAGE_ENTRY_FILE :
            (S_ISDIR(info.st_mode) ? PTC_STORAGE_ENTRY_DIRECTORY : PTC_STORAGE_ENTRY_UNKNOWN);
        out->modified_unix_seconds = (int64_t)info.st_mtime;
        out->modified_time_valid = info.st_mtime > 0;
    }
    return true;
}

static bool fs_list_entries(PtcStorage *storage, const char *dir, PtcStorageEntry *entries, size_t max, size_t *count)
{
    DIR *handle;
    struct dirent *entry;
    size_t found = 0;
    (void)storage;
    if (!entries || !count) return false;
    handle = opendir(dir);
    if (!handle) { *count = 0; return false; }
    while ((entry = readdir(handle)) != NULL && found < max) {
        if (strcmp(entry->d_name, ".") == 0 || strcmp(entry->d_name, "..") == 0) continue;
        if (!fs_fill_entry(dir, entry->d_name, &entries[found])) continue;
        ++found;
    }
    closedir(handle);
    *count = found;
    return true;
}

static bool fs_visit_entries(PtcStorage *storage, const char *dir, PtcStorageEntryVisitor visit, void *ctx)
{
    DIR *handle;
    struct dirent *entry;
    (void)storage;
    if (!dir || !visit) return false;
    handle = opendir(dir);
    if (!handle) return false;
    while ((entry = readdir(handle)) != NULL) {
        PtcStorageEntry item;
        if (strcmp(entry->d_name, ".") == 0 || strcmp(entry->d_name, "..") == 0) continue;
        if (!fs_fill_entry(dir, entry->d_name, &item)) continue;
        if (!visit(&item, ctx)) break;
    }
    closedir(handle);
    return true;
}

static bool fs_remove_tree(PtcStorage *storage, const char *path)
{
    DIR *handle;
    struct dirent *entry;
    struct stat info;
    (void)storage;
    if (stat(path, &info) != 0) return false;
    if (!S_ISDIR(info.st_mode)) return remove(path) == 0;
    handle = opendir(path);
    if (!handle) return false;
    while ((entry = readdir(handle)) != NULL) {
        char child[352];
        if (strcmp(entry->d_name, ".") == 0 || strcmp(entry->d_name, "..") == 0) continue;
        snprintf(child, sizeof(child), "%s/%s", path, entry->d_name);
        if (!fs_remove_tree(storage, child)) { closedir(handle); return false; }
    }
    closedir(handle);
    return rmdir(path) == 0;
}

static bool fs_read_lines(PtcStorage *storage, const char *path, char *line, size_t line_size,
                          PtcStorageLineVisitor visit, void *ctx)
{
    FILE *file;
    size_t used = 0;
    int ch;
    bool ok = true;
    (void)storage;
    if (!line || line_size < 2 || !visit || !(file = fopen(path, "rb"))) return false;
    while ((ch = fgetc(file)) != EOF) {
        if (ch == '\n') {
            line[used] = '\0';
            if (!visit(line, ctx)) { ok = false; break; }
            used = 0;
        } else {
            if (ch == '\0' || used + 1 >= line_size) { ok = false; break; }
            line[used++] = (char)ch;
        }
    }
    if (ferror(file)) ok = false;
    if (ok && used) { line[used] = '\0'; ok = visit(line, ctx); }
    if (fclose(file) != 0) ok = false;
    return ok;
}

static bool fs_read_range(PtcStorage *storage, const char *path, uint64_t offset,
                          void *out, size_t size, size_t *bytes_read)
{
    FILE *file;
    size_t got;
    bool ok;
    (void)storage;
    if (bytes_read) *bytes_read = 0;
    if (!path || (!out && size > 0) || offset > (uint64_t)0x7fffffffULL) return false;
    file = fopen(path, "rb");
    if (!file) return false;
    ok = fseek(file, (long)offset, SEEK_SET) == 0;
    got = ok && size > 0 ? fread(out, 1, size, file) : 0;
    if (ferror(file)) ok = false;
    if (fclose(file) != 0) ok = false;
    if (!ok) return false;
    if (bytes_read) *bytes_read = got;
    return true;
}

static bool fs_copy_file_atomic(PtcStorage *storage, const char *from, const char *to)
{
    char tmp_path[352];
    char buffer[4096];
    FILE *src = NULL;
    FILE *dst = NULL;
    size_t n;
    bool ok = false;
    (void)storage;
    if (!from || !to) return false;
    if (snprintf(tmp_path, sizeof(tmp_path), "%s.write", to) <= 0 ||
        strlen(to) + 6u >= sizeof(tmp_path)) {
        return false;
    }
    src = fopen(from, "rb");
    if (!src) return false;
    dst = fopen(tmp_path, "wb");
    if (!dst && errno == ENOENT) {
        ensure_parent_dirs(to);
        dst = fopen(tmp_path, "wb");
    }
    if (!dst) {
        fclose(src);
        return false;
    }
    while ((n = fread(buffer, 1, sizeof(buffer), src)) > 0) {
        if (fwrite(buffer, 1, n, dst) != n) goto cleanup;
    }
    if (ferror(src) || ferror(dst)) goto cleanup;
    if (fclose(src) != 0) { src = NULL; goto cleanup; }
    src = NULL;
    if (fclose(dst) != 0) { dst = NULL; remove(tmp_path); return false; }
    dst = NULL;
    (void)remove(to);
    if (rename(tmp_path, to) != 0) {
        remove(tmp_path);
        return false;
    }
#ifdef __SWITCH__
    fsdevCommitDevice("sdmc");
#endif
    ok = true;
cleanup:
    if (src) fclose(src);
    if (dst) {
        fclose(dst);
        remove(tmp_path);
    }
    return ok;
}

static const PtcStorageVTable FS_STORAGE_VTABLE = {
    fs_read_text,
    fs_write_text_atomic,
    fs_append_line,
    fs_rename_path,
    fs_remove_path,
    fs_exists,
    fs_list_json,
    fs_metadata,
    fs_list_entries,
    fs_remove_tree,
    fs_read_lines,
    fs_write_text_transient,
    fs_read_text_status,
    fs_read_range,
    fs_visit_entries,
    fs_copy_file_atomic,
};

void ptc_fs_storage_init(PtcFsStorage *fs)
{
    memset(&fs->last_append, 0, sizeof(fs->last_append));
    fs->storage.vtable = &FS_STORAGE_VTABLE;
    fs->storage.ctx = fs;
}

PtcStorage *ptc_fs_storage_as_storage(PtcFsStorage *fs)
{
    return &fs->storage;
}

PtcStorageAppendDiagnostics ptc_fs_storage_append_diagnostics(void *ctx)
{
    return ((PtcFsStorage *)ctx)->last_append;
}
