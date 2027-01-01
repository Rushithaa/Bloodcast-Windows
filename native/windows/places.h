// Files and folders by their handles, one folder after another and never through a link, for what an extension may only reach in some of them.
// Only talk.c includes this.
#pragma once
#include "host.h"
#include <bcrypt.h>
#include <shlobj.h>
#include <stdio.h>
#include <winternl.h>

// Of ntifs.h, which the SDK for programs leaves out.
NTSYSAPI NTSTATUS NTAPI NtSetInformationFile(HANDLE file, IO_STATUS_BLOCK *how, void *info, ULONG len, ULONG kind);
enum { RENAMES = 10 };

typedef struct { char *data; size_t len; } Text;

static void text_add(Text *t, const void *more, size_t len) {
    t->data = realloc(t->data, t->len + len + 1);
    if (!t->data) abort();
    if (len) memcpy(t->data + t->len, more, len);
    t->len += len, t->data[t->len] = 0;
}
static void text_end(Text *t) { free(t->data); *t = (Text){}; }

static wchar_t *wide_of(const char *text) { return bc_wide(text, strlen(text)); }
static wchar_t *wide_path_of(const char *text) { return bc_wide_path(text, strlen(text)); }

// Whether `name` is one name, and means on a disk what it says: no stream of a file, and nothing that Windows cuts off or takes for a device.
static bool is_name(const wchar_t *name) {
    size_t n = wcslen(name);
    if (!n || n > 255 || !wcscmp(name, L".") || !wcscmp(name, L"..") || name[n - 1] == L'.' || name[n - 1] == L' ') return false;
    for (size_t i = 0; i < n; i++) if (name[i] < 32 || wcschr(L"<>:\"/\\|?*", name[i])) return false;
    static const wchar_t *const devices[] = { L"CON", L"PRN", L"AUX", L"NUL", L"COM", L"LPT" };
    size_t stem = wcscspn(name, L".");
    for (int i = 0; i < 6; i++) {
        size_t k = wcslen(devices[i]);
        if (!_wcsnicmp(name, devices[i], k) && (stem == k || (i > 3 && stem == k + 1))) return false;
    }
    return true;
}

// Opens `name` in the folder `in`. A link, and whatever else leads to another place, is not followed but refused.
static HANDLE open_in(HANDLE in, const wchar_t *name, ACCESS_MASK rights, ULONG how, ULONG options) {
    if (!is_name(name)) return NULL;
    UNICODE_STRING text;
    RtlInitUnicodeString(&text, name);
    OBJECT_ATTRIBUTES what;
    InitializeObjectAttributes(&what, &text, OBJ_CASE_INSENSITIVE, in, NULL);
    IO_STATUS_BLOCK io;
    HANDLE out = NULL;
    const ULONG usual = options | FILE_SYNCHRONOUS_IO_NONALERT | FILE_OPEN_FOR_BACKUP_INTENT;
    if (NtCreateFile(&out, rights | SYNCHRONIZE | FILE_READ_ATTRIBUTES, &what, &io, NULL, FILE_ATTRIBUTE_NORMAL, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, how, usual | FILE_OPEN_REPARSE_POINT, NULL, 0) < 0) return NULL;
    FILE_ATTRIBUTE_TAG_INFO tag;
    if (!GetFileInformationByHandleEx(out, FileAttributeTagInfo, &tag, sizeof tag)) { CloseHandle(out); return NULL; }
    if (!(tag.FileAttributes & FILE_ATTRIBUTE_REPARSE_POINT)) return out;
    CloseHandle(out);
    // Files that OneDrive has yet to fetch are such points as well, and lead nowhere else.
    if (IsReparseTagNameSurrogate(tag.ReparseTag) || how != FILE_OPEN) return NULL;
    if (NtCreateFile(&out, rights | SYNCHRONIZE | FILE_READ_ATTRIBUTES, &what, &io, NULL, FILE_ATTRIBUTE_NORMAL, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, how, usual, NULL, 0) < 0) return NULL;
    return out;
}

// What is at `path`, which begins with a disk or `//server/share`, or NULL. `file`: it is a file, else a folder.
static HANDLE open_place(const char *path, ACCESS_MASK rights, bool file) {
    wchar_t *all = wide_path_of(path), *rest = NULL;
    if (!all) return NULL;
    wchar_t root[300] = L"";
    if (iswalpha(all[0]) && all[1] == L':' && all[2] == L'\\') swprintf(root, 300, L"%c:\\", all[0]), rest = all + 3;
    else if (all[0] == L'\\' && all[1] == L'\\' && all[2] != L'?' && all[2] != L'.') {
        wchar_t *share = wcschr(all + 2, L'\\'), *end = share ? wcschr(share + 1, L'\\') : NULL;
        if (share && share[1]) rest = end ? end + 1 : share + wcslen(share), swprintf(root, 300, L"%.*ls\\", (int)(end ? end - all : rest - all), all);
    }
    HANDLE at = NULL;
    if (rest) {
        const DWORD walks = FILE_TRAVERSE | FILE_READ_ATTRIBUTES;
        size_t n = wcslen(rest);
        while (n && rest[n - 1] == L'\\') rest[--n] = 0;
        at = CreateFileW(root, *rest ? walks : rights | FILE_READ_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, NULL);
        if (at == INVALID_HANDLE_VALUE || (!*rest && file)) { if (at != INVALID_HANDLE_VALUE) CloseHandle(at); at = NULL; }
        for (wchar_t *name = rest, *next; at && *name; name = next) {
            size_t len = wcscspn(name, L"\\");
            bool last = !name[len];
            next = name + len + !last;
            name[len] = 0;
            if (!len) continue;
            HANDLE one = open_in(at, name, last ? rights : walks, FILE_OPEN, last && file ? FILE_NON_DIRECTORY_FILE : FILE_DIRECTORY_FILE);
            CloseHandle(at);
            at = one;
        }
    }
    free(all);
    return at;
}

static HANDLE folder_at(const char *path) { return open_place(path, FILE_TRAVERSE | FILE_READ_ATTRIBUTES, false); }

// Where an open file or folder really is, such as `\\?\C:\Users`, to free, or NULL.
static wchar_t *real_path(HANDLE file) {
    DWORD n = GetFinalPathNameByHandleW(file, NULL, 0, FILE_NAME_NORMALIZED | VOLUME_NAME_DOS);
    wchar_t *out = n ? calloc((size_t)n + 1, sizeof *out) : NULL;
    if (out && GetFinalPathNameByHandleW(file, out, n + 1, FILE_NAME_NORMALIZED | VOLUME_NAME_DOS)) {
        size_t len = wcslen(out);
        if (len > 7 && out[len - 1] == L'\\') out[len - 1] = 0;
        return out;
    }
    free(out);
    return NULL;
}
static wchar_t *real_path_of(const char *path) {
    wchar_t *wide = wide_path_of(path), *out = NULL;
    HANDLE h = wide ? CreateFileW(wide, FILE_READ_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, NULL) : INVALID_HANDLE_VALUE;
    if (h != INVALID_HANDLE_VALUE) out = real_path(h), CloseHandle(h);
    free(wide);
    return out;
}

// Whether `path` is `parent` or lies in it.
static bool lies_below(const wchar_t *path, const wchar_t *parent) {
    size_t n = wcslen(parent);
    if (n && parent[n - 1] == L'\\') n--;
    return wcslen(path) >= n && CompareStringOrdinal(path, (int)n, parent, (int)n, TRUE) == CSTR_EQUAL && (!path[n] || path[n] == L'\\');
}

static bool write_all(HANDLE file, const void *bytes, size_t len) {
    for (size_t at = 0; at < len;) {
        DWORD n = 0;
        if (!WriteFile(file, (const char *)bytes + at, len - at > 1 << 20 ? 1 << 20 : (DWORD)(len - at), &n, NULL) || !n) return false;
        at += n;
    }
    return true;
}

// A new file for what is on its way. It is gone when it is closed before it has its name.
static HANDLE begin_file(HANDLE folder, wchar_t temp[48]) {
    static volatile LONG number;
    swprintf(temp, 48, L".bloodcast-%lu-%lu", GetCurrentProcessId(), InterlockedIncrement(&number));
    return open_in(folder, temp, GENERIC_WRITE | DELETE, FILE_CREATE, FILE_NON_DIRECTORY_FILE);
}
static void drop_file(HANDLE file) {
    FILE_DISPOSITION_INFO gone = { TRUE };
    SetFileInformationByHandle(file, FileDispositionInfo, &gone, sizeof gone);
    CloseHandle(file);
}
static bool name_file(HANDLE file, const wchar_t *name, bool replaces, bool *taken) {
    size_t len = wcslen(name) * sizeof *name, size = sizeof(FILE_RENAME_INFO) + len;
    FILE_RENAME_INFO *to = calloc(1, size);
    if (!to) abort();
    to->ReplaceIfExists = replaces, to->FileNameLength = (DWORD)len;
    memcpy(to->FileName, name, len);
    IO_STATUS_BLOCK io;
    NTSTATUS how = NtSetInformationFile(file, &io, to, (ULONG)size, RENAMES);
    free(to);
    if (taken) *taken = how == (NTSTATUS)0xC0000035;
    return how >= 0;
}

// Gives the finished `file` the first name that is free, `Name.end`, `Name 2.end` and so on, which is returned to be freed, or NULL.
static char *name_anew(HANDLE file, const wchar_t *wanted) {
    wchar_t clean[256], name[256];
    swprintf(clean, 256, L"%ls", wanted);
    // These have a meaning on Windows, and no file can have them in its name.
    for (wchar_t *c = clean; *c; c++) if (*c < 32 || wcschr(L"<>:\"\\|?*", *c)) *c = L'_';
    const wchar_t *dot = wcsrchr(clean, L'.');
    size_t stem = dot && dot != clean ? (size_t)(dot - clean) : wcslen(clean);
    const wchar_t *end = clean + stem;
    for (int i = 1; i < 1000; i++) {
        wchar_t nth[12] = L"";
        if (i > 1) swprintf(nth, 12, L" %d", i);
        size_t room = 255 - wcslen(nth) - wcslen(end), n = stem < room ? stem : room;
        if (n && n < stem && IS_HIGH_SURROGATE(clean[n - 1])) n--;
        swprintf(name, 256, L"%.*ls%ls%ls", (int)n, clean, nth, end);
        bool taken = false;
        if (!is_name(name)) return NULL;
        if (name_file(file, name, false, &taken)) return bc_utf8(name, NULL);
        if (!taken) return NULL;
    }
    return NULL;
}

// Writes `name` whole or not at all. What is there already is only replaced when it is a plain file with no second name.
static bool keep_file(HANDLE folder, const wchar_t *name, const void *bytes, size_t len) {
    HANDLE old = open_in(folder, name, FILE_READ_ATTRIBUTES, FILE_OPEN, 0);
    if (old) {
        BY_HANDLE_FILE_INFORMATION st;
        bool plain = GetFileInformationByHandle(old, &st) && !(st.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) && st.nNumberOfLinks == 1;
        CloseHandle(old);
        if (!plain) return false;
    }
    wchar_t temp[48];
    HANDLE file = is_name(name) ? begin_file(folder, temp) : NULL;
    if (!file) return false;
    if (write_all(file, bytes, len) && name_file(file, name, old != NULL, NULL)) { CloseHandle(file); return true; }
    drop_file(file);
    return false;
}

// A file without a place for the input or the output of a program. Nothing of it stays.
static HANDLE unnamed_file(void) {
    static volatile LONG number;
    wchar_t dir[MAX_PATH + 1], path[MAX_PATH + 80];
    uint32_t any[2];
    if (!GetTempPathW(MAX_PATH + 1, dir) || BCryptGenRandom(NULL, (PUCHAR)any, sizeof any, BCRYPT_USE_SYSTEM_PREFERRED_RNG)) return NULL;
    swprintf(path, MAX_PATH + 80, L"%lsbloodcast-%lu-%lu-%08x%08x", dir, GetCurrentProcessId(), InterlockedIncrement(&number), any[0], any[1]);
    HANDLE h = CreateFileW(path, GENERIC_READ | GENERIC_WRITE | DELETE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, CREATE_NEW, FILE_ATTRIBUTE_TEMPORARY | FILE_ATTRIBUTE_HIDDEN | FILE_FLAG_DELETE_ON_CLOSE, NULL);
    return h == INVALID_HANDLE_VALUE ? NULL : h;
}
// The same file with a place of its own in it, for another program.
static HANDLE handed(HANDLE file, DWORD rights) {
    HANDLE h = ReOpenFile(file, rights, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, 0);
    if (h == INVALID_HANDLE_VALUE) return NULL;
    SetHandleInformation(h, HANDLE_FLAG_INHERIT, HANDLE_FLAG_INHERIT);
    return h;
}
enum { HANDS_INPUT = GENERIC_READ, HANDS_OUTPUT = FILE_APPEND_DATA | FILE_READ_ATTRIBUTES | SYNCHRONIZE };
static HANDLE handed_bytes(const void *bytes, size_t len) {
    HANDLE file = unnamed_file(), out = file && write_all(file, bytes, len) ? handed(file, HANDS_INPUT) : NULL;
    if (file) CloseHandle(file);
    return out;
}

// --- What an extension may send

enum { MOST_SENT = 100 << 20 };

// Whether an open file that has several names is one of those in `secrets`, by another one.
static bool is_secret(const BY_HANDLE_FILE_INFORMATION *st, const wchar_t *ours) {
    if (st->nNumberOfLinks < 2) return false;
    wchar_t *all = calloc(wcslen(ours) + 300, sizeof *all);
    if (!all) abort();
    swprintf(all, wcslen(ours) + 300, L"%ls\\secrets\\*", ours);
    WIN32_FIND_DATAW one;
    HANDLE list = FindFirstFileW(all, &one);
    bool is = list == INVALID_HANDLE_VALUE && GetLastError() != ERROR_PATH_NOT_FOUND && GetLastError() != ERROR_FILE_NOT_FOUND;
    if (list != INVALID_HANDLE_VALUE) {
        do {
            swprintf(all, wcslen(ours) + 300, L"%ls\\secrets\\%ls", ours, one.cFileName);
            HANDLE h = CreateFileW(all, FILE_READ_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, NULL);
            BY_HANDLE_FILE_INFORMATION other;
            if (h == INVALID_HANDLE_VALUE) continue;
            is = GetFileInformationByHandle(h, &other) && other.dwVolumeSerialNumber == st->dwVolumeSerialNumber && other.nFileIndexHigh == st->nFileIndexHigh && other.nFileIndexLow == st->nFileIndexLow;
            CloseHandle(h);
        } while (!is && FindNextFileW(list, &one));
        FindClose(list);
    }
    free(all);
    return is;
}

// Cuts `up` names off the end of `path`. Returns false when it has not so many.
static bool cut_names(wchar_t *path, int up) {
    while (up--) {
        wchar_t *cut = wcsrchr(path, L'\\');
        if (!cut || cut - path < 7) return false;
        *cut = 0;
    }
    return true;
}

static wchar_t *home_path(void) {
    wchar_t *known = NULL, *out = NULL;
    if (SUCCEEDED(SHGetKnownFolderPath(&FOLDERID_Profile, 0, NULL, &known))) {
        char *text = bc_utf8(known, NULL);
        out = real_path_of(text);
        free(text);
    }
    CoTaskMemFree(known);
    return out;
}

// Opens the file `way` below `root`, or returns NULL. `own` is the folder of the extension, in `extensions` of Bloodcast's: of all that is in
// there only its own `kept` is sent. Nor is the whole home folder one that can be needed. The same rules are in native/sent.h.
static HANDLE file_to_send(const char *root, const char *way, const char *own, int64_t *len) {
    if (!*way || *way == '/' || !*own) return NULL;
    wchar_t *ours = real_path_of(own), *kept = NULL, *top = NULL, *home = home_path(), *at = NULL;
    HANDLE in = folder_at(root), file = NULL;
    size_t room = strlen(root) + strlen(way) + 2;
    char *all = malloc(room);
    if (!all) abort();
    snprintf(all, room, "%s/%s", root, way);
    bool ok = ours && in && (top = real_path(in)) && home;
    bool may_keep = ok && !strcmp(root, own) && !strncmp(way, "kept/", 5);
    if (may_keep) {
        kept = calloc(wcslen(ours) + 8, sizeof *kept);
        if (!kept) abort();
        swprintf(kept, wcslen(ours) + 8, L"%ls\\kept", ours);
    }
    ok = ok && cut_names(ours, 2) && (may_keep || !lies_below(top, ours)) && !(strchr(way, '/') && lies_below(home, top));
    for (const char *c = way; ok && *c; c++) if (*c == '\\') ok = false;
    if (ok) file = open_place(all, GENERIC_READ, true);
    BY_HANDLE_FILE_INFORMATION st;
    ok = file && GetFileType(file) == FILE_TYPE_DISK && GetFileInformationByHandle(file, &st) && (at = real_path(file)) && (kept ? lies_below(at, kept) : !lies_below(at, ours)) && !is_secret(&st, ours);
    if (ok) *len = (int64_t)((uint64_t)st.nFileSizeHigh << 32 | st.nFileSizeLow);
    if (file && (!ok || *len > MOST_SENT)) CloseHandle(file), file = NULL;
    if (in) CloseHandle(in);
    free(all), free(at), free(home), free(top), free(kept), free(ours);
    return file;
}
