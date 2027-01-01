// Starting programs, and the lock that one of an extension runs in: an AppContainer without the right to any network, in a job in which it
// can't start another program. It reaches only what the system gives to every AppContainer, and the folders that Bloodcast opens to it. When
// any of this can't be had it is not started. Only talk.c includes this.
//
// A folder is opened with an entry in its list of rights, for a capability that is made up from the extension, the folder and what may be done
// there. Only a program that Bloodcast starts with that capability can use the entry, so it is worth nothing once the user takes the folder
// away from the extension, and can stay.
#pragma once
#include "places.h"
#include <aclapi.h>
#include <sddl.h>
#include <userenv.h>

enum { MOST_OPENED = 120 };

typedef struct {
    wchar_t name[64];
    PSID sid;
    DWORD count;
    SID_AND_ATTRIBUTES cap[MOST_OPENED];
    BYTE sids[MOST_OPENED][SECURITY_MAX_SID_SIZE];
} Lock;

static bool digest_of(const wchar_t *const *parts, int count, BYTE out[32]) {
    BCRYPT_HASH_HANDLE h = NULL;
    if (BCryptCreateHash(BCRYPT_SHA256_ALG_HANDLE, &h, NULL, 0, NULL, 0, 0)) return false;
    bool ok = true;
    for (int i = 0; i < count; i++) {
        wchar_t *low = _wcsdup(parts[i]);
        if (!low) abort();
        CharLowerW(low);
        ok = ok && !BCryptHashData(h, (PUCHAR)low, (ULONG)((wcslen(low) + 1) * sizeof *low), 0);
        free(low);
    }
    ok = ok && !BCryptFinishHash(h, out, 32, 0);
    BCryptDestroyHash(h);
    return ok;
}

// The lock of the extension in the folder `own`. Each has one of its own, so that none can see what another one does.
static Lock *lock_begin(const wchar_t *own) {
    Lock *l = calloc(1, sizeof *l);
    if (!l) abort();
    BYTE hash[32];
    if (!digest_of(&own, 1, hash)) { free(l); return NULL; }
    wcscpy(l->name, L"Bloodcast.");
    for (int i = 0; i < 16; i++) swprintf(l->name + 10 + 2 * i, 3, L"%02x", hash[i]);
    HRESULT how = CreateAppContainerProfile(l->name, L"Bloodcast extension", L"Runs an extension of Bloodcast", NULL, 0, &l->sid);
    if (how == HRESULT_FROM_WIN32(ERROR_ALREADY_EXISTS)) how = DeriveAppContainerSidFromAppContainerName(l->name, &l->sid);
    if (SUCCEEDED(how) && l->sid) return l;
    free(l);
    return NULL;
}
static void lock_end(Lock *l) {
    if (l && l->sid) FreeSid(l->sid);
    free(l);
}

static bool has_entry(const wchar_t *path, PSID sid, DWORD rights) {
    PACL list = NULL;
    PSECURITY_DESCRIPTOR all = NULL;
    if (GetNamedSecurityInfoW(path, SE_FILE_OBJECT, DACL_SECURITY_INFORMATION, NULL, NULL, &list, NULL, &all)) return false;
    bool has = false;
    for (DWORD i = 0; !has && list && i < list->AceCount; i++) {
        ACCESS_ALLOWED_ACE *one = NULL;
        if (!GetAce(list, i, (void **)&one) || one->Header.AceType != ACCESS_ALLOWED_ACE_TYPE || one->Header.AceFlags & INHERIT_ONLY_ACE) continue;
        has = EqualSid(&one->SidStart, sid) && (one->Mask & rights) == rights;
    }
    LocalFree(all);
    return has;
}

// Whether what lies in `folder` has the entry too: what was moved there keeps the rights that it had before.
static bool inside_has(const wchar_t *folder, PSID sid, DWORD rights) {
    size_t room = wcslen(folder) + 300;
    wchar_t *path = calloc(room, sizeof *path);
    if (!path) abort();
    swprintf(path, room, L"%ls\\*", folder);
    WIN32_FIND_DATAW one;
    HANDLE list = FindFirstFileW(path, &one);
    bool has = true;
    int seen = 0;
    if (list != INVALID_HANDLE_VALUE) {
        do {
            if (!wcscmp(one.cFileName, L".") || !wcscmp(one.cFileName, L"..") || one.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) continue;
            swprintf(path, room, L"%ls\\%ls", folder, one.cFileName);
            has = has_entry(path, sid, rights);
        } while (has && ++seen < 500 && FindNextFileW(list, &one));
        FindClose(list);
    }
    free(path);
    return has;
}

// An open folder hands its entry on to all that is in it, and a file has the same rights under each of its names. So the files in `secrets`
// of Bloodcast take nothing from a folder: one that has a second name somewhere else would be open to the program there.
static bool secrets_keep_shut(const wchar_t *ours) {
    size_t room = wcslen(ours) + 300;
    wchar_t *path = calloc(room, sizeof *path);
    if (!path) abort();
    swprintf(path, room, L"%ls\\secrets\\*", ours);
    WIN32_FIND_DATAW one;
    HANDLE list = FindFirstFileW(path, &one);
    bool ok = list != INVALID_HANDLE_VALUE || GetLastError() == ERROR_PATH_NOT_FOUND || GetLastError() == ERROR_FILE_NOT_FOUND;
    if (list != INVALID_HANDLE_VALUE) {
        do {
            if (one.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
            swprintf(path, room, L"%ls\\secrets\\%ls", ours, one.cFileName);
            PACL now = NULL;
            PSECURITY_DESCRIPTOR all = NULL;
            SECURITY_DESCRIPTOR_CONTROL how = 0;
            DWORD version, error = GetNamedSecurityInfoW(path, SE_FILE_OBJECT, DACL_SECURITY_INFORMATION, NULL, NULL, &now, NULL, &all);
            if (error == ERROR_FILE_NOT_FOUND) continue;
            ok = !error && now && GetSecurityDescriptorControl(all, &how, &version) &&
                 (how & SE_DACL_PROTECTED || !SetNamedSecurityInfoW(path, SE_FILE_OBJECT, DACL_SECURITY_INFORMATION | PROTECTED_DACL_SECURITY_INFORMATION, NULL, NULL, now, NULL));
            if (all) LocalFree(all);
        } while (ok && FindNextFileW(list, &one));
        FindClose(list);
    }
    free(path);
    return ok;
}

// Opens what is at `path` to the programs in the lock. Returns false when its rights are not ours to change.
static bool lock_opens(Lock *l, const wchar_t *path, bool folder, bool writes, bool runs) {
    static SRWLOCK one_at_a_time = SRWLOCK_INIT;
    if (l->count == MOST_OPENED) return false;
    const DWORD rights = FILE_GENERIC_READ | (writes ? FILE_GENERIC_WRITE | (folder ? FILE_DELETE_CHILD : 0) : 0) | (runs ? FILE_GENERIC_EXECUTE : 0);
    BYTE hash[32];
    if (!digest_of((const wchar_t *const[]){ l->name, path, writes ? L"w" : runs ? L"x" : L"r" }, 3, hash)) return false;
    // As the system makes those with a name (S-1-15-3-1024 and the digest of it).
    PSID sid = l->sids[l->count];
    SID_IDENTIFIER_AUTHORITY packages = SECURITY_APP_PACKAGE_AUTHORITY;
    if (!InitializeSid(sid, &packages, 10)) return false;
    *GetSidSubAuthority(sid, 0) = SECURITY_CAPABILITY_BASE_RID;
    *GetSidSubAuthority(sid, 1) = SECURITY_CAPABILITY_APP_RID;
    for (DWORD i = 0; i < 8; i++) memcpy(GetSidSubAuthority(sid, 2 + i), hash + 4 * i, 4);

    AcquireSRWLockExclusive(&one_at_a_time);
    bool ok = has_entry(path, sid, rights) && (!folder || inside_has(path, sid, rights));
    if (!ok) {
        PACL old = NULL, now = NULL;
        PSECURITY_DESCRIPTOR all = NULL;
        SECURITY_DESCRIPTOR_CONTROL how = 0;
        DWORD version;
        EXPLICIT_ACCESSW add = { .grfAccessPermissions = rights, .grfAccessMode = GRANT_ACCESS, .grfInheritance = folder ? SUB_CONTAINERS_AND_OBJECTS_INHERIT : NO_INHERITANCE, .Trustee = { .TrusteeForm = TRUSTEE_IS_SID, .TrusteeType = TRUSTEE_IS_UNKNOWN, .ptstrName = (LPWSTR)sid } };
        // A list that is not there lets everybody in, and with an entry it would only be that one.
        ok = !GetNamedSecurityInfoW(path, SE_FILE_OBJECT, DACL_SECURITY_INFORMATION, NULL, NULL, &old, NULL, &all) && old && GetSecurityDescriptorControl(all, &how, &version) && !SetEntriesInAclW(1, &add, old, &now) &&
             !SetNamedSecurityInfoW((wchar_t *)path, SE_FILE_OBJECT, DACL_SECURITY_INFORMATION | (how & SE_DACL_PROTECTED ? PROTECTED_DACL_SECURITY_INFORMATION : 0), NULL, NULL, now, NULL);
        if (now) LocalFree(now);
        if (all) LocalFree(all);
        ok = ok && has_entry(path, sid, rights);
    }
    ReleaseSRWLockExclusive(&one_at_a_time);
    if (ok) l->cap[l->count++] = (SID_AND_ATTRIBUTES){ sid, SE_GROUP_ENABLED };
    return ok;
}

static bool below_known(const wchar_t *path, const KNOWNFOLDERID *id) {
    wchar_t *at = NULL;
    bool is = SUCCEEDED(SHGetKnownFolderPath(id, 0, NULL, &at)) && lies_below(path + 4, at);
    CoTaskMemFree(at);
    return is;
}

// Where the system and programs are. Every AppContainer can read there what it needs to run.
static bool is_systems(const wchar_t *path) {
    const KNOWNFOLDERID *const ids[] = { &FOLDERID_Windows, &FOLDERID_ProgramFiles, &FOLDERID_ProgramFilesX86, &FOLDERID_ProgramData };
    for (int i = 0; i < 4; i++) if (below_known(path, ids[i])) return true;
    return false;
}

// Whether something at `path` could be started by the system or an app by itself: settings of programs, and hidden ones in the home folder.
// In step with `starts_things` in src/commands/bounds.blood.
static bool starts_things(const wchar_t *path, const wchar_t *home) {
    if (is_systems(path)) return true;
    if (!lies_below(path, home)) return false;
    const wchar_t *rest = path + wcslen(home);
    return !*rest || rest[1] == L'.' || !_wcsnicmp(rest, L"\\AppData", 8) || !_wcsicmp(rest, L"\\bin") || !_wcsnicmp(rest, L"\\bin\\", 5) ||
           below_known(path, &FOLDERID_Startup) || below_known(path, &FOLDERID_StartMenu);
}

// Opens one of the folders, or for a tool also files, that the extension asked for and the user agreed to: `r` or `w` and the path. What
// overlaps the folder of Bloodcast, `ours`, stays shut: a program could rewrite what it may do, or the program of another extension. So do
// the whole home folder and whole disks, and what Bloodcast may not open to others.
static void lock_asked(Lock *l, const char *asked, const wchar_t *ours, const wchar_t *home, bool files) {
    if ((*asked != 'r' && *asked != 'w') || !asked[1]) return;
    bool folder = true;
    HANDLE at = folder_at(asked + 1);
    if (!at && files) at = open_place(asked + 1, FILE_READ_ATTRIBUTES, true), folder = false;
    wchar_t *path = at ? real_path(at) : NULL;
    // `\\?\C:` is a whole disk. Another computer is beyond the lock, whatever its folders say.
    if (path && wcslen(path) > 7 && _wcsnicmp(path, L"\\\\?\\UNC\\", 8) && !lies_below(path, ours) && !lies_below(ours, path) && !lies_below(home, path) && !is_systems(path))
        lock_opens(l, path, folder, *asked == 'w' && !starts_things(path, home), false);
    free(path);
    if (at) CloseHandle(at);
}

// --- Words for a program

static void wide_add(wchar_t **to, size_t *len, const wchar_t *more, size_t n) {
    *to = realloc(*to, (*len + n + 1) * sizeof **to);
    if (!*to) abort();
    memcpy(*to + *len, more, n * sizeof *more);
    *len += n, (*to)[*len] = 0;
}

// The command line that a program takes apart into these again (CommandLineToArgvW).
static wchar_t *line_of(const char *first, char *const *rest) {
    wchar_t *out = NULL;
    size_t len = 0;
    for (size_t i = 0; !i || rest[i - 1]; i++) {
        wchar_t *word = wide_of(i ? rest[i - 1] : first);
        if (!word) { free(out); return NULL; }
        if (i) wide_add(&out, &len, L" ", 1);
        bool plain = *word && !wcspbrk(word, L" \t\n\v\"");
        if (!plain) wide_add(&out, &len, L"\"", 1);
        size_t slashes = 0;
        for (wchar_t *c = word; ; c++) {
            if (*c == L'\\') { slashes++; continue; }
            // Before a quote each of them counts twice.
            size_t n = plain ? slashes : !*c ? slashes * 2 : *c == L'"' ? slashes * 2 + 1 : slashes;
            for (; n; n--) wide_add(&out, &len, L"\\", 1);
            slashes = 0;
            if (!*c) break;
            wide_add(&out, &len, c, 1);
        }
        if (!plain) wide_add(&out, &len, L"\"", 1);
        free(word);
    }
    return out;
}

static wchar_t *system_file(const wchar_t *name) {
    wchar_t dir[MAX_PATH], *out = calloc(MAX_PATH + 100, sizeof *out);
    if (!out) abort();
    GetSystemDirectoryW(dir, MAX_PATH);
    swprintf(out, MAX_PATH + 100, L"%ls\\%ls", dir, name);
    return out;
}

// What the programs in a lock hear of the computer.
static wchar_t *bare_surroundings(void) {
    wchar_t *out = NULL, *home = NULL, dir[MAX_PATH], line[2 * MAX_PATH + 100];
    size_t len = 0;
    GetSystemWindowsDirectoryW(dir, MAX_PATH);
    SHGetKnownFolderPath(&FOLDERID_Profile, 0, NULL, &home);
    swprintf(line, 2 * MAX_PATH + 100, L"HOME=%ls", home ? home : L"");
    for (wchar_t *c = line; *c; c++) if (*c == L'\\') *c = L'/';
    wide_add(&out, &len, line, wcslen(line) + 1);
    wide_add(&out, &len, L"LANG=C.UTF-8", 13);
    // The system starts nothing in an AppContainer without this one, and puts the folder that is for it there.
    wchar_t *local = NULL;
    SHGetKnownFolderPath(&FOLDERID_LocalAppData, 0, NULL, &local);
    swprintf(line, 2 * MAX_PATH + 100, L"LOCALAPPDATA=%ls", local ? local : L"");
    wide_add(&out, &len, line, wcslen(line) + 1);
    CoTaskMemFree(local);
    swprintf(line, 2 * MAX_PATH + 100, L"PATH=%ls\\System32;%ls", dir, dir);
    wide_add(&out, &len, line, wcslen(line) + 1);
    swprintf(line, 2 * MAX_PATH + 100, L"SystemRoot=%ls", dir);
    wide_add(&out, &len, line, wcslen(line) + 1);
    wide_add(&out, &len, L"", 1);
    CoTaskMemFree(home);
    return out;
}

// Those of Bloodcast, without what is only meant for it.
static wchar_t *own_surroundings(void) {
    wchar_t *all = GetEnvironmentStringsW(), *out = NULL;
    size_t len = 0;
    for (wchar_t *one = all; one && *one; one += wcslen(one) + 1) if (_wcsnicmp(one, L"BLOODCAST_", 10)) wide_add(&out, &len, one, wcslen(one) + 1);
    wide_add(&out, &len, L"", 1);
    if (all) FreeEnvironmentStringsW(all);
    return out;
}

// --- Starting

typedef struct {
    const wchar_t *program, *folder;
    wchar_t *line, *surroundings;
    HANDLE in, out, err, job;
    Lock *lock;
    // Not even what the system gives to all packages, only what it gives to the most restricted ones.
    bool tight;
    DWORD flags;
} Start;

static HANDLE new_job(bool ends_with_us, DWORD most_programs, size_t most_memory) {
    HANDLE job = CreateJobObjectW(NULL, NULL);
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION l = { .ProcessMemoryLimit = most_memory, .BasicLimitInformation = { .ActiveProcessLimit = most_programs } };
    l.BasicLimitInformation.LimitFlags = (ends_with_us ? JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE | JOB_OBJECT_LIMIT_DIE_ON_UNHANDLED_EXCEPTION : 0) | (most_programs ? JOB_OBJECT_LIMIT_ACTIVE_PROCESS : 0) | (most_memory ? JOB_OBJECT_LIMIT_PROCESS_MEMORY : 0);
    if (job && !SetInformationJobObject(job, JobObjectExtendedLimitInformation, &l, sizeof l)) CloseHandle(job), job = NULL;
    return job;
}

// For what is in the lock: no clipboard, no windows of others, no end of the session.
static bool job_shuts(HANDLE job) {
    JOBOBJECT_BASIC_UI_RESTRICTIONS ui = { JOB_OBJECT_UILIMIT_DESKTOP | JOB_OBJECT_UILIMIT_DISPLAYSETTINGS | JOB_OBJECT_UILIMIT_EXITWINDOWS | JOB_OBJECT_UILIMIT_GLOBALATOMS | JOB_OBJECT_UILIMIT_HANDLES | JOB_OBJECT_UILIMIT_READCLIPBOARD | JOB_OBJECT_UILIMIT_SYSTEMPARAMETERS | JOB_OBJECT_UILIMIT_WRITECLIPBOARD };
    return SetInformationJobObject(job, JobObjectBasicUIRestrictions, &ui, sizeof ui);
}

// Starts it in its job, with no other handles than its three. Returns the process, or NULL with nothing left of it.
static HANDLE start_program(const Start *s, DWORD *number) {
    SIZE_T size = 0;
    InitializeProcThreadAttributeList(NULL, 7, 0, &size);
    LPPROC_THREAD_ATTRIBUTE_LIST list = malloc(size);
    if (!list) abort();
    HANDLE hands[3], jobs[1] = { s->job };
    size_t n = 0;
    for (int i = 0; i < 3; i++) {
        HANDLE h = i == 0 ? s->in : i == 1 ? s->out : s->err;
        bool twice = !h;
        for (size_t k = 0; k < n; k++) twice = twice || hands[k] == h;
        if (!twice) hands[n++] = h;
    }
    SECURITY_CAPABILITIES can = {};
    DWORD child = PROCESS_CREATION_CHILD_PROCESS_RESTRICTED, packages = PROCESS_CREATION_ALL_APPLICATION_PACKAGES_OPT_OUT;
    DWORD64 guards = PROCESS_CREATION_MITIGATION_POLICY_EXTENSION_POINT_DISABLE_ALWAYS_ON | PROCESS_CREATION_MITIGATION_POLICY_IMAGE_LOAD_NO_REMOTE_ALWAYS_ON | PROCESS_CREATION_MITIGATION_POLICY_IMAGE_LOAD_NO_LOW_LABEL_ALWAYS_ON | PROCESS_CREATION_MITIGATION_POLICY_FONT_DISABLE_ALWAYS_ON;
    bool ok = InitializeProcThreadAttributeList(list, 7, 0, &size);
    const bool begun = ok;
    ok = ok && UpdateProcThreadAttribute(list, 0, PROC_THREAD_ATTRIBUTE_JOB_LIST, jobs, sizeof jobs, NULL, NULL);
    ok = ok && (!n || UpdateProcThreadAttribute(list, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST, hands, n * sizeof *hands, NULL, NULL));
    if (s->lock) {
        can = (SECURITY_CAPABILITIES){ s->lock->sid, s->lock->cap, s->lock->count, 0 };
        ok = ok && UpdateProcThreadAttribute(list, 0, PROC_THREAD_ATTRIBUTE_SECURITY_CAPABILITIES, &can, sizeof can, NULL, NULL);
        ok = ok && UpdateProcThreadAttribute(list, 0, PROC_THREAD_ATTRIBUTE_CHILD_PROCESS_POLICY, &child, sizeof child, NULL, NULL);
        ok = ok && UpdateProcThreadAttribute(list, 0, PROC_THREAD_ATTRIBUTE_MITIGATION_POLICY, &guards, sizeof guards, NULL, NULL);
        ok = ok && (!s->tight || UpdateProcThreadAttribute(list, 0, PROC_THREAD_ATTRIBUTE_ALL_APPLICATION_PACKAGES_POLICY, &packages, sizeof packages, NULL, NULL));
    }
    STARTUPINFOEXW how = { .StartupInfo = { .cb = sizeof how, .dwFlags = n ? STARTF_USESTDHANDLES : 0, .hStdInput = s->in, .hStdOutput = s->out, .hStdError = s->err }, .lpAttributeList = list };
    PROCESS_INFORMATION is = {};
    ok = ok && CreateProcessW(s->program, s->line, NULL, NULL, n > 0, s->flags | EXTENDED_STARTUPINFO_PRESENT | CREATE_UNICODE_ENVIRONMENT, s->surroundings, s->folder, &how.StartupInfo, &is);
    if (begun) DeleteProcThreadAttributeList(list);
    free(list);
    if (!ok) return NULL;
    CloseHandle(is.hThread);
    if (number) *number = is.dwProcessId;
    return is.hProcess;
}
