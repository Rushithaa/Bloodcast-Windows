// Files that only the user's own account can open. Part of clipboard.c.
#include <sddl.h>

// For a new file: nobody else may do anything with it, whatever its folder says. To be freed with `LocalFree`.
static PSECURITY_DESCRIPTOR only_mine(void) {
    HANDLE token;
    PSECURITY_DESCRIPTOR out = NULL;
    wchar_t *sid = NULL, said[256];
    union { TOKEN_USER user; uint8_t room[sizeof(TOKEN_USER) + SECURITY_MAX_SID_SIZE]; } about;
    DWORD size;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token)) return NULL;
    if (GetTokenInformation(token, TokenUser, &about, sizeof about, &size) && ConvertSidToStringSidW(about.user.User.Sid, &sid)) {
        swprintf(said, 256, L"O:%lsD:P(A;;FA;;;%ls)", sid, sid);
        if (!ConvertStringSecurityDescriptorToSecurityDescriptorW(said, SDDL_REVISION_1, &out, NULL)) out = NULL;
        LocalFree(sid);
    }
    CloseHandle(token);
    return out;
}

static wchar_t *half_of(const wchar_t *path) {
    size_t size = wcslen(path) + 5;
    wchar_t *half = calloc(size, sizeof *half);
    if (half) swprintf(half, size, L"%ls.new", path);
    return half;
}

// Writes it beside its place first, so that there is always a whole one.
static bool write_mine(const wchar_t *path, const void *bytes, size_t len) {
    wchar_t *half = half_of(path);
    SECURITY_ATTRIBUTES how = { .nLength = sizeof how, .lpSecurityDescriptor = only_mine() };
    HANDLE f = INVALID_HANDLE_VALUE;
    if (half && how.lpSecurityDescriptor) {
        DeleteFileW(half);
        f = CreateFileW(half, GENERIC_WRITE, 0, &how, CREATE_NEW, FILE_ATTRIBUTE_NOT_CONTENT_INDEXED, NULL);
    }
    bool ok = f != INVALID_HANDLE_VALUE;
    if (ok) {
        size_t at = 0;
        DWORD n = 1;
        while (at < len && n && WriteFile(f, (const uint8_t *)bytes + at, (DWORD)(len - at > 1 << 20 ? 1 << 20 : len - at), &n, NULL)) at += n;
        ok = at == len && FlushFileBuffers(f);
        ok = CloseHandle(f) && ok && MoveFileExW(half, path, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH);
        if (!ok) DeleteFileW(half);
    }
    LocalFree(how.lpSecurityDescriptor);
    free(half);
    return ok;
}

static bool delete_one(const wchar_t *path) {
    if (DeleteFileW(path)) return true;
    DWORD why = GetLastError();
    return why == ERROR_FILE_NOT_FOUND || why == ERROR_PATH_NOT_FOUND;
}

// Deletes it, and what was left of writing it.
static bool delete_mine(const wchar_t *path) {
    wchar_t *half = half_of(path);
    bool ok = delete_one(path);
    ok = half && delete_one(half) && ok;
    free(half);
    return ok;
}
