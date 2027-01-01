// How kept_copies.h keeps its file on Windows.
static bool copies_write(void) {
    char half[1040];
    snprintf(half, sizeof half, "%s.new", copies.path);
    wchar_t *from = disk_path(half), *to = disk_path(copies.path);
    bool ok = from && to && disk_delete(from) && disk_write(from, copies.bytes, copies.size);
    if (ok && !disk_move(from, to, true)) ok = false, DeleteFileW(from);
    free(from), free(to);
    return ok;
}

// Leaves `copies.bytes` empty when there is no such file.
static bool copies_read(void) {
    wchar_t *path = disk_path(copies.path);
    HANDLE file = path ? CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT, NULL) : INVALID_HANDLE_VALUE;
    bool none = path && file == INVALID_HANDLE_VALUE && disk_none(path);
    free(path);
    if (none) return true;
    LARGE_INTEGER size;
    // An empty one is damaged, which is for whoever looks into it to say.
    if (file != INVALID_HANDLE_VALUE && GetFileType(file) == FILE_TYPE_DISK && GetFileSizeEx(file, &size) && !size.QuadPart) { CloseHandle(file); return (copies.bytes = calloc(1, 1)); }
    copies.bytes = disk_read(file, COPIES_MOST, &copies.size, NULL);
    return copies.bytes;
}

static bool copies_delete(const char *name, const char *half) {
    wchar_t *whole = disk_path(name), *part = disk_path(half);
    bool gone = whole && part && disk_delete(whole);
    gone = gone && disk_delete(part);
    free(whole), free(part);
    return gone;
}
