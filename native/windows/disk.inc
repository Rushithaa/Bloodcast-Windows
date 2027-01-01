// Files and folders by paths with `/`, for net.c, market.h and kept_copies.h. None of it follows a link out of where it looks.

// `path` for the system. A long one goes past the limit of 260 letters.
static wchar_t *disk_path(const char *path) {
    wchar_t *plain = bc_wide_path(path, strlen(path));
    size_t len = plain ? wcslen(plain) : 0;
    bool share = len > 2 && plain[0] == L'\\' && plain[1] == L'\\' && plain[2] != L'?' && plain[2] != L'.';
    if (len < 240 || !(share || (plain[1] == L':' && plain[2] == L'\\'))) return plain;
    wchar_t *whole = NULL, *out = NULL;
    DWORD need = GetFullPathNameW(plain, 0, NULL, NULL);
    if (need && (whole = malloc(need * sizeof *whole)) && GetFullPathNameW(plain, need, whole, NULL) && (out = malloc((wcslen(whole) + 9) * sizeof *out)))
        swprintf(out, wcslen(whole) + 9, L"%ls%ls", share ? L"\\\\?\\UNC\\" : L"\\\\?\\", share ? whole + 2 : whole);
    free(whole);
    free(plain);
    return out;
}

static wchar_t *disk_under(const wchar_t *folder, const wchar_t *name) {
    size_t cap = wcslen(folder) + wcslen(name) + 2;
    wchar_t *out = malloc(cap * sizeof *out);
    if (out) swprintf(out, cap, L"%ls\\%ls", folder, name);
    return out;
}

static wchar_t *disk_within(const wchar_t *folder, const char *name) {
    wchar_t *wide = bc_wide_path(name, strlen(name)), *out = wide ? disk_under(folder, wide) : NULL;
    free(wide);
    return out;
}

// A folder that is no link.
static bool disk_folder(const wchar_t *path) {
    DWORD is = GetFileAttributesW(path);
    return is != INVALID_FILE_ATTRIBUTES && (is & FILE_ATTRIBUTE_DIRECTORY) && !(is & FILE_ATTRIBUTE_REPARSE_POINT);
}

static bool disk_none(const wchar_t *path) {
    return GetFileAttributesW(path) == INVALID_FILE_ATTRIBUTES && (GetLastError() == ERROR_FILE_NOT_FOUND || GetLastError() == ERROR_PATH_NOT_FOUND);
}

static wchar_t *disk_truth(HANDLE file) {
    DWORD need = GetFinalPathNameByHandleW(file, NULL, 0, FILE_NAME_NORMALIZED);
    wchar_t *out = need ? malloc((need + 1) * sizeof *out) : NULL;
    if (out && !GetFinalPathNameByHandleW(file, out, need + 1, FILE_NAME_NORMALIZED)) { free(out); out = NULL; }
    return out;
}

// Opens the plain file `name` below `folder`. Where it really is has to be where it was asked for, so that no link on the way leads elsewhere.
static HANDLE disk_open_below(const wchar_t *folder, const char *name) {
    HANDLE file = INVALID_HANDLE_VALUE, root = CreateFileW(folder, 0, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, NULL);
    if (root == INVALID_HANDLE_VALUE) return root;
    wchar_t *real = disk_truth(root), *wanted = real ? disk_within(real, name) : NULL, *is = NULL;
    CloseHandle(root);
    if (wanted) file = CreateFileW(wanted, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT, NULL);
    if (file != INVALID_HANDLE_VALUE && (GetFileType(file) != FILE_TYPE_DISK || !(is = disk_truth(file)) || CompareStringOrdinal(is, -1, wanted, -1, TRUE) != CSTR_EQUAL)) {
        CloseHandle(file);
        file = INVALID_HANDLE_VALUE;
    }
    free(real), free(wanted), free(is);
    return file;
}

// All of `file`, which is closed, with room for one more byte. NULL when it is no plain file, or empty, or longer than `limit`.
static void *disk_read(HANDLE file, size_t limit, size_t *size, int64_t *when) {
    if (file == INVALID_HANDLE_VALUE) return NULL;
    BY_HANDLE_FILE_INFORMATION about;
    uint8_t *data = NULL;
    if (GetFileInformationByHandle(file, &about) && !(about.dwFileAttributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT))) {
        uint64_t n = (uint64_t)about.nFileSizeHigh << 32 | about.nFileSizeLow, at = 0;
        if (n && n <= limit) data = malloc((size_t)n + 1);
        DWORD got = 1;
        while (data && got && at <= n) {
            if (!ReadFile(file, data + at, (DWORD)(n + 1 - at), &got, NULL)) break;
            at += got;
        }
        if (data && at != n) { free(data); data = NULL; }
        if (data) {
            *size = (size_t)n;
            if (when) *when = (int64_t)(((uint64_t)about.ftLastWriteTime.dwHighDateTime << 32 | about.ftLastWriteTime.dwLowDateTime) / 10000000) - 11644473600;
        }
    }
    CloseHandle(file);
    return data;
}

// Writes a file that was not there before, whole or not at all.
static bool disk_write(const wchar_t *path, const void *bytes, size_t size) {
    HANDLE file = CreateFileW(path, GENERIC_WRITE, 0, NULL, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, NULL);
    if (file == INVALID_HANDLE_VALUE) return false;
    bool ok = true;
    for (size_t at = 0; ok && at < size;) {
        DWORD wrote = 0, n = size - at > (1 << 20) ? 1 << 20 : (DWORD)(size - at);
        ok = WriteFile(file, (const char *)bytes + at, n, &wrote, NULL) && wrote;
        at += wrote;
    }
    ok = ok && FlushFileBuffers(file);
    CloseHandle(file);
    if (!ok) DeleteFileW(path);
    return ok;
}

// Another program, such as one that looks for viruses, may have it open for a moment.
static bool disk_move(const wchar_t *from, const wchar_t *to, bool over) {
    for (int i = 0; i < 20; i++) {
        if (MoveFileExW(from, to, MOVEFILE_WRITE_THROUGH | (over ? MOVEFILE_REPLACE_EXISTING : 0))) return true;
        DWORD why = GetLastError();
        if (why != ERROR_SHARING_VIOLATION && !(why == ERROR_ACCESS_DENIED && !disk_none(from) && (over || disk_none(to)))) return false;
        Sleep(50);
    }
    return false;
}

static bool disk_delete(const wchar_t *path) { return DeleteFileW(path) || GetLastError() == ERROR_FILE_NOT_FOUND || GetLastError() == ERROR_PATH_NOT_FOUND; }
