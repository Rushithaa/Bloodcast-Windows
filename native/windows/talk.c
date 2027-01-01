// Commands and what they print, and what an extension wants: sites, tools, pictures, lines that stay open, and its own program in its lock.
// Blood decides what may be asked for, and when to ask it again. What takes long is done beside the loop, in threads of its own. All that
// they share with it is behind `gate`.
#define _CRT_SECURE_NO_WARNINGS
#define _CRT_NONSTDC_NO_WARNINGS
#include "host.h"
#include "sockets.h"
#include "ask.h"
#include "copies.h"
#include "locked.h"
#include <shellapi.h>
#include <winioctl.h>

static SRWLOCK gate = SRWLOCK_INIT;
static void enter(void) { AcquireSRWLockExclusive(&gate); }
static void leave(void) { ReleaseSRWLockExclusive(&gate); }

// Has the loop take a turn.
static void wake(void) {
    HWND window = bc_palette();
    if (window) PostMessageW(window, WM_NULL, 0, 0);
}

static bool beside(void *(*run)(void *), void *data) {
    pthread_t thread;
    if (pthread_create(&thread, NULL, run, data)) return false;
    pthread_detach(thread);
    return true;
}

static void close_handle(HANDLE *h) {
    if (*h) CloseHandle(*h);
    *h = NULL;
}

// The parts borrow the input. A final empty part still has its own zero byte.
static size_t parts_of(char *bytes, size_t len, char **out, size_t most) {
    size_t n = 0;
    if (len && bytes[len - 1]) return 0;
    for (size_t at = 0; at < len; at += strlen(bytes + at) + 1) {
        if (n == most) return 0;
        out[n++] = bytes + at;
    }
    out[n] = NULL;
    return n;
}

static char *copied(const void *bytes, size_t len) {
    char *out = malloc(len + 1);
    if (!out) abort();
    if (len) memcpy(out, bytes, len);
    out[len] = 0;
    return out;
}

static wchar_t *own_program(void) {
    wchar_t *out = calloc(32768, sizeof *out);
    if (!out) abort();
    GetModuleFileNameW(NULL, out, 32767);
    return out;
}

static HANDLE nowhere(void) {
    SECURITY_ATTRIBUTES inherits = { sizeof inherits, NULL, TRUE };
    HANDLE h = CreateFileW(L"NUL", GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, &inherits, OPEN_EXISTING, 0, NULL);
    return h == INVALID_HANDLE_VALUE ? NULL : h;
}

// --- Runs. A run is named by its number. Other numbers than these may be given to what is opened elsewhere.

enum { MOST_FAILURES = 16, STOPPED = 137, INTERRUPTED = 130 };
#define MOST_KEPT (64ull << 20)
#define MOST_FROM_LOCK (64ull << 20)

typedef struct Run {
    struct Run *next;
    uint64_t number, cut;
    HANDLE process, job, out;
    DWORD id;
    ULONGLONG since;
    int code;
    // `kept`: what it prints is kept until Bloodcast drops it. `window`: it has one of its own, and is no affair of ours once it is there.
    bool kept, window, over, told, dropped, stopped, interrupted;
    // What the lock is made of, for the program of an extension.
    wchar_t *folder, *program, *line;
    char *asked;
    size_t asked_len;
    HANDLE in;
} Run;
static Run *runs;
static uint64_t last_run = 1 << 20, failures[MOST_FAILURES];
static size_t failure_count;

static Run *run_of(uint64_t number) {
    for (Run *r = runs; r; r = r->next) if (r->number == number) return r;
    return NULL;
}

static void run_forget(Run *r) {
    for (Run **at = &runs; *at; at = &(*at)->next) if (*at == r) { *at = r->next; break; }
    close_handle(&r->process), close_handle(&r->job), close_handle(&r->out), close_handle(&r->in);
    free(r->folder), free(r->program), free(r->line), free(r->asked);
    free(r);
}

// The next run that went wrong, as its number * 256 + exit code, or 0.
uint64_t bloodcast_run_failure(void) {
    enter();
    uint64_t first = failure_count ? failures[0] : 0;
    if (first) memmove(failures, failures + 1, --failure_count * sizeof *failures);
    leave();
    return first;
}

// The next run that ended whose output is kept, as its number * 256 + exit code, or 0.
uint64_t bloodcast_run_over(void) {
    enter();
    Run *r = runs, *first = NULL;
    for (; r; r = r->next) if (r->kept && r->over && !r->told && (!first || r->number < first->number)) first = r;
    uint64_t out = 0;
    if (first) first->told = true, out = first->number * 256 + (uint64_t)first->code;
    leave();
    return out;
}

static uint64_t size_of(HANDLE file) {
    LARGE_INTEGER size;
    return file && GetFileSizeEx(file, &size) ? (uint64_t)size.QuadPart : 0;
}

// How many bytes `run` has printed so far. Of one that prints without end only the last part stays on the disk.
uint64_t bloodcast_run_size(uint64_t number) {
    enter();
    Run *r = run_of(number);
    uint64_t size = r && !r->dropped ? size_of(r->out) : 0;
    if (r && size > r->cut + MOST_KEPT) {
        DWORD n;
        uint64_t cut = (size - (1ull << 20)) & ~0xffffull;
        FILE_ZERO_DATA_INFORMATION hole = { .FileOffset.QuadPart = (LONGLONG)r->cut, .BeyondFinalZero.QuadPart = (LONGLONG)cut };
        if (DeviceIoControl(r->out, FSCTL_SET_SPARSE, NULL, 0, NULL, 0, &n, NULL) && DeviceIoControl(r->out, FSCTL_SET_ZERO_DATA, &hole, sizeof hole, NULL, 0, &n, NULL)) r->cut = cut;
    }
    leave();
    return size;
}

// Writes what `run` printed, from the byte `from` on. Returns how many bytes that is.
uint64_t bloodcast_run_read(uint64_t number, uint64_t from, uint8_t *out, size_t cap) {
    enter();
    Run *r = run_of(number);
    OVERLAPPED at = { .Offset = (DWORD)from, .OffsetHigh = (DWORD)(from >> 32) };
    DWORD n = 0;
    if (r && !r->dropped && r->out && !ReadFile(r->out, out, cap > 1 << 30 ? 1 << 30 : (DWORD)cap, &n, &at)) n = 0;
    leave();
    return n;
}

// Forgets what `run` printed.
void bloodcast_run_drop(uint64_t number) {
    enter();
    Run *r = run_of(number);
    if (r && r->kept) {
        if (r->over) run_forget(r);
        else r->dropped = true;
    }
    leave();
}

// `bloodcast --interrupt PROCESS`: sends Ctrl+C to the console that the process has for itself. Only who shares it can do that.
static int interrupt(const wchar_t *process) {
    FreeConsole();
    if (!AttachConsole((DWORD)wcstoul(process, NULL, 10))) return 1;
    SetConsoleCtrlHandler(NULL, TRUE);
    bool sent = GenerateConsoleCtrlEvent(CTRL_C_EVENT, 0);
    // It is on its way for as long as we are there.
    Sleep(100);
    return sent ? 0 : 1;
}

// Ends `run` and what it started, as Ctrl+C in a terminal does, or with `force` without asking. Returns whether it ran.
uint64_t bloodcast_run_stop(uint64_t number, uint64_t force) {
    enter();
    Run *r = run_of(number);
    bool runs_now = r && r->kept && !r->over;
    DWORD id = runs_now ? r->id : 0;
    // What is in the lock has no console.
    if (runs_now && r->asked) force = 1;
    if (runs_now) r->interrupted = !force;
    if (runs_now && force) {
        r->stopped = true;
        if (r->job) TerminateJobObject(r->job, STOPPED);
    }
    leave();
    if (!runs_now || force) return runs_now;
    wchar_t *self = own_program(), line[64];
    swprintf(line, 64, L"bloodcast --interrupt %lu", id);
    STARTUPINFOW how = { .cb = sizeof how };
    PROCESS_INFORMATION is;
    bool asked = CreateProcessW(self, line, NULL, NULL, FALSE, DETACHED_PROCESS, NULL, NULL, &how, &is);
    if (asked) CloseHandle(is.hThread), CloseHandle(is.hProcess);
    free(self);
    return asked;
}

// An exit code of Windows has 32 bits. Of a crash, or a code that would be a success with only 8 of them, something else stays.
static int short_code(DWORD code) {
    if (code == STATUS_CONTROL_C_EXIT) return INTERRUPTED;
    return code && (!(code & 255) || code > 0xFFFF) ? 1 : (int)(code & 255);
}

static void run_ended(Run *r, int code) {
    enter();
    // PowerShell calls it a failure like any other.
    if (r->interrupted && code) code = INTERRUPTED;
    r->code = code;
    r->over = true;
    bool keeps = r->kept && !r->dropped;
    if (!keeps) {
        // How a window fares later on is its own affair. One that is gone at once did not come up.
        if (code && !r->kept && (!r->window || GetTickCount64() - r->since < 3000) && failure_count < MOST_FAILURES) failures[failure_count++] = r->number * 256 + (uint64_t)code;
        run_forget(r);
    } else close_handle(&r->process), close_handle(&r->job);
    leave();
    wake();
}

static void *run_waits(void *data) {
    Run *r = data;
    DWORD code = 1;
    WaitForSingleObject(r->process, INFINITE);
    GetExitCodeProcess(r->process, &code);
    run_ended(r, short_code(code));
    return NULL;
}

static uint64_t run_add(Run *r) {
    enter();
    r->number = ++last_run;
    r->since = GetTickCount64();
    r->next = runs;
    runs = r;
    uint64_t number = r->number;
    leave();
    return number;
}

// A run that is no process, such as the reading of a picture: see host.h.
uint64_t bc_run_begin(void) {
    Run *r = calloc(1, sizeof *r);
    if (!r) abort();
    r->kept = true;
    if (!(r->out = unnamed_file())) { free(r); return 0; }
    return run_add(r);
}

void bc_run_end(uint64_t number, const void *printed, size_t len, uint32_t code) {
    enter();
    Run *r = run_of(number);
    leave();
    if (!r) return;
    if (len && !write_all(r->out, printed, len)) code = 1;
    run_ended(r, short_code(code));
}

static wchar_t *base64_of(const wchar_t *script) {
    DWORD size = (DWORD)(wcslen(script) * sizeof *script), room = 0;
    CryptBinaryToStringW((const BYTE *)script, size, CRYPT_STRING_BASE64 | CRYPT_STRING_NOCRLF, NULL, &room);
    wchar_t *out = calloc((size_t)room + 1, sizeof *out);
    if (!out) abort();
    CryptBinaryToStringW((const BYTE *)script, size, CRYPT_STRING_BASE64 | CRYPT_STRING_NOCRLF, out, &room);
    return out;
}

// The command line that has PowerShell run `script`. Nothing in it can be taken for something else, as it is in base64. One that is too long
// for a line goes through a file that is gone once it was read.
static wchar_t *powershell_line(const wchar_t *flags, const wchar_t *script) {
    wchar_t *text = NULL, *out = NULL;
    size_t len = 0;
    if (wcslen(script) > 11000) {
        wchar_t dir[MAX_PATH + 1], path[MAX_PATH + 80], short_script[2 * MAX_PATH + 300];
        uint32_t any[2];
        if (!GetTempPathW(MAX_PATH + 1, dir) || BCryptGenRandom(NULL, (PUCHAR)any, sizeof any, BCRYPT_USE_SYSTEM_PREFERRED_RNG)) return NULL;
        swprintf(path, MAX_PATH + 80, L"%lsbloodcast-%08x%08x.txt", dir, any[0], any[1]);
        HANDLE file = CreateFileW(path, GENERIC_WRITE, 0, NULL, CREATE_NEW, FILE_ATTRIBUTE_TEMPORARY, NULL);
        if (file == INVALID_HANDLE_VALUE) return NULL;
        bool ok = write_all(file, script, wcslen(script) * sizeof *script);
        CloseHandle(file);
        if (!ok) { DeleteFileW(path); return NULL; }
        wchar_t quoted[2 * MAX_PATH + 160], *to = quoted;
        for (wchar_t *c = path; *c; c++) { if (*c == L'\'') *to++ = *c; *to++ = *c; }
        *to = 0;
        swprintf(short_script, 2 * MAX_PATH + 300, L"$c = [IO.File]::ReadAllText('%ls', [Text.Encoding]::Unicode); Remove-Item -LiteralPath '%ls'; . ([scriptblock]::Create($c))", quoted, quoted);
        text = base64_of(short_script);
    } else text = base64_of(script);
    // Not -EncodedCommand: with that it writes its errors as XML.
    const wchar_t *parts[] = { L"powershell.exe -NoLogo -NoProfile ", flags, L" -Command . ([scriptblock]::Create([Text.Encoding]::Unicode.GetString([Convert]::FromBase64String('", text, L"'))))" };
    for (int i = 0; i < 5; i++) wide_add(&out, &len, parts[i], wcslen(parts[i]));
    free(text);
    return out;
}

static wchar_t *joined(const wchar_t *a, const wchar_t *b, const wchar_t *c) {
    wchar_t *out = NULL;
    size_t len = 0;
    wide_add(&out, &len, a, wcslen(a)), wide_add(&out, &len, b, wcslen(b)), wide_add(&out, &len, c, wcslen(c));
    return out;
}

// Runs `line` with the rights of the user in their home folder.
static uint64_t run_line(wchar_t *line, uint64_t keep, bool window) {
    Run *r = calloc(1, sizeof *r);
    if (!r) abort();
    r->kept = keep > 0, r->window = window;
    wchar_t *program = system_file(L"WindowsPowerShell\\v1.0\\powershell.exe"), *home = NULL, *around = own_surroundings();
    SHGetKnownFolderPath(&FOLDERID_Profile, 0, NULL, &home);
    HANDLE none = window ? NULL : nowhere(), out = NULL;
    if (keep) r->out = unnamed_file(), out = r->out ? handed(r->out, HANDS_OUTPUT) : NULL;
    r->job = new_job(false, 0, 0);
    Start s = { .program = program, .folder = home, .line = line, .surroundings = around, .job = r->job, .flags = window ? CREATE_NEW_CONSOLE : CREATE_NO_WINDOW };
    if (!window) s.in = none, s.out = out ? out : none, s.err = keep == 2 ? out : none;
    // A shell that starts Bloodcast in the background has it ignore Ctrl+C, and what it starts would do the same.
    SetConsoleCtrlHandler(NULL, FALSE);
    if (line && r->job && (window || none) && (!keep || out)) r->process = start_program(&s, &r->id);
    if (none) CloseHandle(none);
    if (out) CloseHandle(out);
    CoTaskMemFree(home);
    free(program), free(around), free(line);
    if (!r->process) { run_forget(r); return 0; }
    uint64_t number = run_add(r);
    if (!beside(run_waits, r)) {
        enter();
        TerminateJobObject(r->job, 1);
        run_forget(r);
        leave();
        return 0;
    }
    return number;
}

static wchar_t *command_of(const uint8_t *command, size_t len) { return !len || memchr(command, 0, len) ? NULL : bc_wide(command, len); }

// Runs `command`, a script for PowerShell, without a window. What it prints goes nowhere, or is kept for `bloodcast_run_read`: with `keep` 1
// its output, with 2 its error messages too, in UTF-8. Returns its run number, or 0 when it did not start. Its code is that of the last thing
// in it, as a shell has it. No profile is read for a command of the user either: one can print things, and is not allowed on most computers.
uint64_t bloodcast_run(uint64_t own_rights, uint64_t keep, const uint8_t *command, size_t len) {
    (void)own_rights;
    wchar_t *text = command_of(command, len);
    if (!text) return 0;
    wchar_t *all = joined(L"$ProgressPreference = 'SilentlyContinue'; [Console]::OutputEncoding = [Text.UTF8Encoding]::new($false); $OutputEncoding = [Console]::OutputEncoding\n", text,
        L"\nif (!$?) { if ($LASTEXITCODE) { exit $LASTEXITCODE }; exit 1 }; exit 0");
    wchar_t *line = powershell_line(L"-NonInteractive -OutputFormat Text", all);
    free(all), free(text);
    return run_line(line, keep, false);
}

// Runs `command` in a new window of the terminal, where it can ask for things, and leaves the user a shell there.
uint64_t bloodcast_run_in_terminal(const uint8_t *command, size_t len) {
    wchar_t *text = command_of(command, len);
    if (!text) return 0;
    wchar_t *quoted = calloc(2 * wcslen(text) + 1, sizeof *quoted);
    if (!quoted) abort();
    // PowerShell takes these for single quotes as well.
    for (wchar_t *c = text, *to = quoted; *c; c++) { if (wcschr(L"'\u2018\u2019\u201a\u201b", *c)) *to++ = *c; *to++ = *c; }
    wchar_t *shown = joined(L"Write-Host ('> ' + '", quoted, L"')\n"), *all = joined(shown, text, L"\n");
    wchar_t *line = powershell_line(L"-NoExit", all);
    free(all), free(shown), free(quoted), free(text);
    return run_line(line, 0, true);
}

// --- What an extension wants, one list of answers for the whole question

// All of it is written out for the program each time that it starts.
enum { MOST_IN_ALL = 16 << 20 };

typedef struct Tool { HANDLE job; bool ended; } Tool;

typedef struct Answer {
    struct Answer *next;
    struct Talk *talk;
    bool pending, discarded;
    Tool *tool;
    int error;
    size_t most;
    // Where it is kept: under a name in the folder of the extension, or as a new file in one that the user chose, with the path of that.
    HANDLE folder, file;
    char *save, *into;
    // What came, or what was said when it was refused, and the headers that were asked for, a line each.
    Text body, head;
} Answer;

typedef struct Talk {
    struct Talk *next;
    uint64_t number;
    Answer *first, **end;
    // The place that the next answer goes to, or NULL for a new one.
    Answer *redo;
    struct Line *lines;
} Talk;
static Talk *talks;
static void talk_hangs_up(Talk *t);

static Talk *talk_of(uint64_t number) {
    for (Talk *t = talks; t; t = t->next) if (t->number == number) return t;
    return NULL;
}

uint64_t bloodcast_talk_open(void) {
    static uint64_t last;
    Talk *t = calloc(1, sizeof *t);
    if (!t) abort();
    t->end = &t->first;
    enter();
    uint64_t number = t->number = ++last;
    t->next = talks;
    talks = t;
    leave();
    return number;
}

uint64_t bloodcast_talk_ready(uint64_t talk) {
    enter();
    Talk *t = talk_of(talk);
    bool ready = t != NULL;
    for (Answer *a = t ? t->first : NULL; a; a = a->next) if (a->pending) ready = false;
    leave();
    return ready;
}

// The answer at a place, once it is there.
static Answer *answer_at(uint64_t talk, uint64_t at) {
    Talk *t = talk_of(talk);
    Answer *a = t ? t->first : NULL;
    while (a && at--) a = a->next;
    return a && !a->pending ? a : NULL;
}

// 0 when what came at the place `at` can be read, the status that a site refused it with, or 1.
uint64_t bloodcast_talk_failed(uint64_t talk, uint64_t at) {
    enter();
    Answer *a = answer_at(talk, at);
    uint64_t out = a ? (uint64_t)-a->error : 1;
    leave();
    return out;
}

static uint64_t give_text(const Text *t, uint8_t *out, size_t cap) {
    if (t->len > cap) return 0;
    if (t->len) memcpy(out, t->data, t->len);
    return t->len;
}

// What came there, or what was said when it was refused.
uint64_t bloodcast_talk_read(uint64_t talk, uint64_t at, uint8_t *out, size_t cap) {
    enter();
    Answer *a = answer_at(talk, at);
    uint64_t n = a ? give_text(&a->body, out, cap) : 0;
    leave();
    return n;
}

uint64_t bloodcast_talk_head(uint64_t talk, uint64_t at, uint8_t *out, size_t cap) {
    enter();
    Answer *a = answer_at(talk, at);
    uint64_t n = a ? give_text(&a->head, out, cap) : 0;
    leave();
    return n;
}

static void replace(Text *t, const void *bytes, size_t len) {
    text_end(t);
    if (len) text_add(t, bytes, len);
}

// The program is told these in place of what was said with a refusal.
void bloodcast_talk_change(uint64_t talk, uint64_t at, const uint8_t *head, size_t head_len, const uint8_t *body, size_t len) {
    enter();
    Answer *a = answer_at(talk, at);
    if (a) replace(&a->head, head, head_len);
    if (a && a->error) replace(&a->body, body, len);
    leave();
}

// What is wanted next answers at the place `at`, in place of what came there.
void bloodcast_talk_redo(uint64_t talk, uint64_t at) {
    enter();
    Answer *a = answer_at(talk, at);
    if (a) a->talk->redo = a;
    leave();
}

static void answer_drop(Answer *a) {
    close_handle(&a->folder);
    if (a->file) drop_file(a->file);
    free(a->into), free(a->save);
    text_end(&a->body), text_end(&a->head);
    free(a);
}

void bloodcast_talk_close(uint64_t talk) {
    enter();
    Talk **at = &talks;
    while (*at && (*at)->number != talk) at = &(*at)->next;
    Talk *t = *at;
    if (t) {
        *at = t->next;
        talk_hangs_up(t);
        for (Answer *a = t->first, *next; a; a = next) {
            next = a->next;
            if (!a->pending) { answer_drop(a); continue; }
            // Who still works for it finds this, and drops it.
            a->discarded = true;
            if (!a->tool) continue;
            a->tool->ended = true;
            if (a->tool->job) TerminateJobObject(a->tool->job, STOPPED);
        }
        free(t);
    }
    leave();
}

// Until `pending` is set nobody else has the place.
static Answer *place(uint64_t talk) {
    enter();
    Talk *t = talk_of(talk);
    Answer *a = t ? t->redo : NULL;
    if (a) {
        t->redo = NULL;
        text_end(&a->body), text_end(&a->head);
        a->error = -1;
    } else if (t) {
        a = calloc(1, sizeof *a);
        if (!a) abort();
        a->error = -1, a->talk = t;
        *t->end = a;
        t->end = &a->next;
    }
    leave();
    return a;
}

// The thread that works for a place ends with this. `code` is that of a site, 200 for other things that went well, or 0.
static void fill(Answer *a, int code, Text *body, Text *head) {
    enter();
    if (a->discarded) answer_drop(a);
    else {
        a->pending = false;
        a->tool = NULL;
        if (head) text_end(&a->head), a->head = *head, *head = (Text){};
        bool well = code >= 200 && code < 300, refused = code >= 300;
        if (a->file) {
            // It is there already, and only gets its name.
            wchar_t *wanted = well ? wide_of(a->save) : NULL;
            char *name = wanted ? name_anew(a->file, wanted) : NULL;
            if (name) CloseHandle(a->file);
            else drop_file(a->file);
            a->file = NULL;
            text_end(body);
            if (name) say(body, a->into), say(body, "/"), say(body, name);
            else well = false;
            free(name), free(wanted);
        }
        size_t all = a->folder ? 0 : body->len;
        for (Answer *one = a->talk->first; one; one = one->next) all += one->body.len;
        if (refused) a->error = -code, a->body = *body, *body = (Text){};
        else if (well && body->len <= a->most && all <= MOST_IN_ALL) {
            wchar_t *name = a->folder ? wide_of(a->save) : NULL;
            if (!a->folder) a->body = *body, *body = (Text){}, a->error = 0;
            else if (name && keep_file(a->folder, name, body->data, body->len)) say(&a->body, a->save), a->error = 0;
            free(name);
        }
        close_handle(&a->folder);
        free(a->save), free(a->into);
        a->save = a->into = NULL;
    }
    leave();
    text_end(body);
    if (head) text_end(head);
    wake();
}

static void pends(Answer *a, Tool *tool) {
    enter();
    a->tool = tool;
    a->pending = true;
    leave();
}

// --- Sites

typedef struct { Answer *to; char *bytes, *part[6 + 4 * MOST_PIECES + 1]; Ask ask; } Question;

static void *question_asks(void *data) {
    Question *q = data;
    ask_site(&q->ask);
    fill(q->to, q->ask.code, &q->ask.body, &q->ask.head);
    free(q->bytes), free(q);
    return NULL;
}

static size_t most_for(const char *more) {
    const char *n = behind(more, "most");
    return n && *n ? (size_t)strtoull(n, NULL, 10) : MOST_CAME;
}

// Where the answer is kept, when it is to be a file. Returns false when it can't be one.
static bool to_file(Answer *a, const char *folder, const char *name, const char *more) {
    if (!*name) return true;
    const bool anew = behind(more, "new") != NULL;
    wchar_t *wide = wide_of(name), temp[48];
    bool ok = wide && *name != '.' && !strchr(name, '/') && strlen(name) <= (anew ? 250 : 100) && (anew || is_name(wide));
    free(wide);
    HANDLE in = ok ? folder_at(folder) : NULL;
    if (!in) return false;
    if (!anew) a->folder = in;
    else {
        a->file = begin_file(in, temp);
        CloseHandle(in);
        if (!a->file) return false;
        a->into = copied(folder, strlen(folder));
    }
    a->save = copied(name, strlen(name));
    return true;
}

static void question_goes(Answer *a, Question *q, size_t count, const char *folder, const char *name, const char *more) {
    const char *keeps = count > 5 ? "" : more;
    if (!to_file(a, folder, name, keeps)) { free(q->bytes), free(q); return; }
    a->most = most_for(more);
    q->to = a;
    q->ask = (Ask){ .part = q->part, .count = count, .most = a->most, .into = a->file };
    pends(a, NULL);
    if (!beside(question_asks, q)) fill(a, 0, &q->ask.body, &q->ask.head), free(q->bytes), free(q);
}

// The address, the method, the headers, the body, a folder and a name to keep the answer under, and what else is wanted, a line each:
// `refusal` what a site says when it refuses, `text` in UTF-8, `most N` so many bytes, `pin KEY` the one key of a device that nobody
// vouches for, `header NAME` that one of the answer, and `new` for a file that never takes the place of another.
void bloodcast_talk_fetch(uint64_t talk, const uint8_t *bytes, size_t len) {
    Answer *a = place(talk);
    Question *q = calloc(1, sizeof *q);
    if (!q) abort();
    q->bytes = copied(bytes, len);
    char *p[8];
    size_t count = a ? parts_of(q->bytes, len, p, 7) : 0;
    if (count < 6) { free(q->bytes), free(q); return; }
    memcpy(q->part, p, 4 * sizeof *p);
    q->part[4] = count > 6 ? p[6] : q->bytes + len;
    question_goes(a, q, 5, p[4], p[5], q->part[4]);
}

// After the six parts come the folder of the extension, what else is wanted, and four for each piece (ask.h).
void bloodcast_talk_send(uint64_t talk, const uint8_t *bytes, size_t len) {
    Answer *a = place(talk);
    Question *q = calloc(1, sizeof *q);
    if (!q) abort();
    q->bytes = copied(bytes, len);
    char *p[9 + 4 * MOST_PIECES];
    size_t count = a ? parts_of(q->bytes, len, p, 8 + 4 * MOST_PIECES) : 0;
    if (count < 12) { free(q->bytes), free(q); return; }
    memcpy(q->part, p, 4 * sizeof *p);
    q->part[4] = p[7], q->part[5] = p[6];
    memcpy(q->part + 6, p + 8, (count - 8) * sizeof *p);
    question_goes(a, q, count - 2, p[4], p[5], q->part[4]);
}

// --- Tools

enum { MOST_FOLDERS = 100, MOST_WORDS = 103 };

typedef struct { Tool tool; Answer *to; char *bytes, *more, *word[MOST_WORDS + 1], *open[MOST_FOLDERS + 1]; size_t opens; bool ours; } Errand;

// Where the program `name` is, among those that only who looks after this computer can change, or NULL.
static wchar_t *tool_path(const char *name) {
    wchar_t *wide = wide_of(name), *out = NULL, *known[4] = {}, *places = NULL;
    if (!wide || !is_name(wide)) { free(wide); return NULL; }
    size_t n = wcslen(wide), len = 0;
    const bool ends = n > 4 && !_wcsicmp(wide + n - 4, L".exe");
    wchar_t dir[MAX_PATH];
    GetSystemDirectoryW(dir, MAX_PATH);
    const wchar_t *const inside[] = { L"", L"\\OpenSSH", L"\\WindowsPowerShell\\v1.0" };
    for (int i = 0; i < 3; i++) wide_add(&places, &len, dir, wcslen(dir)), wide_add(&places, &len, inside[i], wcslen(inside[i])), wide_add(&places, &len, L";", 1);
    // The places of programs that were installed for everybody. Those of the user alone could be changed by anything that runs for them.
    DWORD size = 0;
    const wchar_t *const key = L"SYSTEM\\CurrentControlSet\\Control\\Session Manager\\Environment";
    if (!RegGetValueW(HKEY_LOCAL_MACHINE, key, L"Path", RRF_RT_REG_SZ | RRF_RT_REG_EXPAND_SZ, NULL, NULL, &size)) {
        wchar_t *path = calloc(1, size + 8);
        if (path && !RegGetValueW(HKEY_LOCAL_MACHINE, key, L"Path", RRF_RT_REG_SZ | RRF_RT_REG_EXPAND_SZ, NULL, path, &size)) wide_add(&places, &len, path, wcslen(path));
        free(path);
    }
    const KNOWNFOLDERID *const ids[] = { &FOLDERID_Windows, &FOLDERID_ProgramFiles, &FOLDERID_ProgramFilesX86 };
    for (int i = 0; i < 3; i++) SHGetKnownFolderPath(ids[i], 0, NULL, &known[i]);
    wchar_t *rest = NULL;
    for (wchar_t *one = wcstok(places, L";", &rest); one && !out; one = wcstok(NULL, L";", &rest)) {
        bool safe = !wcsstr(one, L"..");
        for (int i = 0; safe; i++) { if (i == 3) safe = false; else if (known[i] && lies_below(one, known[i])) break; }
        if (!safe) continue;
        size_t room = wcslen(one) + n + 8;
        wchar_t *path = calloc(room, sizeof *path);
        if (!path) abort();
        swprintf(path, room, L"%ls%ls%ls%ls", one, one[wcslen(one) - 1] == L'\\' ? L"" : L"\\", wide, ends ? L"" : L".exe");
        DWORD what = GetFileAttributesW(path);
        if (what != INVALID_FILE_ATTRIBUTES && !(what & FILE_ATTRIBUTE_DIRECTORY)) out = path;
        else free(path);
    }
    for (int i = 0; i < 3; i++) CoTaskMemFree(known[i]);
    free(places), free(wide);
    return out;
}

// The lock for what is asked for. `own` is the real folder of the extension.
static Lock *lock_for(const wchar_t *own, char *const *asked, size_t count, bool files) {
    wchar_t *ours = _wcsdup(own), *home = home_path();
    Lock *l = ours && home && cut_names(ours, 2) && secrets_keep_shut(ours) ? lock_begin(own) : NULL;
    for (size_t i = 0; l && i < count; i++) lock_asked(l, asked[i], ours, home, files);
    free(ours), free(home);
    return l;
}

// Reads what the tool says until it ended and closed its end. Returns whether that went well.
static bool tool_says(HANDLE process, HANDLE pipe, Text *body) {
    char *some = malloc(65536);
    if (!some) abort();
    bool gone = false, ok = true;
    for (;;) {
        DWORD there = 0, n = 0;
        if (!PeekNamedPipe(pipe, NULL, 0, NULL, &there, NULL)) break;
        if (there) {
            if (!ReadFile(pipe, some, 65536, &n, NULL)) break;
            text_add(body, some, n);
            if (body->len > MOST_CAME) { ok = false; break; }
            continue;
        }
        DWORD code = 0;
        if (!gone && WaitForSingleObject(process, 5) == WAIT_OBJECT_0) {
            gone = true;
            // Then nobody waits for what it left running.
            if (!GetExitCodeProcess(process, &code) || code) { ok = false; break; }
        } else if (gone) Sleep(5);
    }
    free(some);
    DWORD code = 1;
    return ok && WaitForSingleObject(process, INFINITE) == WAIT_OBJECT_0 && GetExitCodeProcess(process, &code) && !code;
}

static void *errand_runs(void *data) {
    Errand *e = data;
    // The folder, the input, the tool and what it is told.
    char *const *p = e->word;
    Text body = {};
    wchar_t *program = e->ours ? own_program() : tool_path(p[2]), *folder = NULL, *around = NULL, *line = line_of(p[2], p + 3);
    Lock *lock = NULL;
    bool ok = program && line;
    if (ok && *p[0]) {
        HANDLE in = folder_at(p[0]);
        wchar_t *at = in ? real_path(in) : NULL;
        if (at) folder = _wcsdup(at + 4);
        // Names of other computers begin with two strokes again.
        if (at && !wcsncmp(at, L"\\\\?\\UNC\\", 8)) free(folder), folder = _wcsdup(at + 6), *folder = L'\\';
        free(at);
        if (in) CloseHandle(in);
        ok = folder != NULL;
    }
    if (ok && e->opens) {
        // The first is `kept` of the extension, which it may write in though it is Bloodcast's.
        wchar_t *kept = *e->open[0] == 'w' ? real_path_of(e->open[0] + 1) : NULL, *own = kept ? _wcsdup(kept) : NULL;
        ok = own && cut_names(own, 1) && (lock = lock_for(own, e->open + 1, e->opens - 1, true)) && lock_opens(lock, kept, true, true, false);
        free(own), free(kept);
    }
    around = e->opens ? bare_surroundings() : own_surroundings();
    HANDLE in = ok ? handed_bytes(p[1], strlen(p[1])) : NULL, none = nowhere(), says = NULL, out = NULL;
    ok = ok && in && none && CreatePipe(&says, &out, NULL, 0) && SetHandleInformation(out, HANDLE_FLAG_INHERIT, HANDLE_FLAG_INHERIT);
    HANDLE job = ok ? new_job(true, lock ? 1 : 0, lock || e->ours ? 2048u << 20 : 0) : NULL, process = NULL;
    ok = job && (!lock || job_shuts(job));
    enter();
    e->tool.job = job;
    ok = ok && !e->tool.ended;
    leave();
    Start s = { .program = program, .folder = folder, .line = line, .surroundings = around, .in = in, .out = out, .err = none, .job = job, .lock = lock, .flags = lock ? DETACHED_PROCESS : CREATE_NO_WINDOW };
    if (ok) process = start_program(&s, NULL);
    close_handle(&in), close_handle(&out), close_handle(&none);
    ok = process && tool_says(process, says, &body);
    // Also what it started and left running.
    enter();
    e->tool.job = NULL;
    leave();
    if (job) TerminateJobObject(job, STOPPED), CloseHandle(job);
    close_handle(&process), close_handle(&says);
    // Most tools of Windows write in the letters that its consoles had before there was UTF-8.
    if (ok && body.len && !is_utf8((unsigned char *)body.data, body.len)) into_utf8(&body, GetOEMCP());
    fill(e->to, ok ? 200 : 0, &body, NULL);
    lock_end(lock);
    free(program), free(folder), free(around), free(line), free(e->bytes), free(e->more), free(e);
    return NULL;
}

static void errand_goes(Answer *a, Errand *e) {
    e->to = a;
    a->most = MOST_CAME;
    pends(a, &e->tool);
    if (beside(errand_runs, e)) return;
    fill(a, 0, &(Text){}, NULL);
    free(e->bytes), free(e->more), free(e);
}

// With `more` the tool runs in the lock of the extension: these are its folders and the files that the user chose, each with `r` or `w` in
// front, `kept` first.
void bloodcast_talk_tool(uint64_t talk, const uint8_t *more, size_t more_len, const uint8_t *bytes, size_t len) {
    Answer *a = place(talk);
    Errand *e = calloc(1, sizeof *e);
    if (!e) abort();
    e->bytes = copied(bytes, len), e->more = copied(more, more_len);
    bool ok = a && parts_of(e->bytes, len, e->word, MOST_WORDS) >= 3 && *e->word[2];
    if (ok && more_len) ok = (e->opens = parts_of(e->more, more_len, e->open, MOST_FOLDERS)) > 0;
    if (ok) errand_goes(a, e);
    else free(e->bytes), free(e->more), free(e);
}

void bloodcast_talk_script(uint64_t talk, const uint8_t *bytes, size_t len) {
    (void)bytes, (void)len;
    place(talk); // There is no AppleScript on Windows.
}

// The parts for copies.h go to a process of its own, a line each.
void bloodcast_talk_image(uint64_t talk, const uint8_t *bytes, size_t len) {
    Answer *a = place(talk);
    if (!a || !len || bytes[len - 1] || memchr(bytes, '\n', len)) return;
    Errand *e = calloc(1, sizeof *e);
    if (!e) abort();
    e->bytes = copied(bytes, len), e->more = copied("\0bloodcast\0--altered", 20);
    for (size_t i = 0; i + 1 < len; i++) if (!e->bytes[i]) e->bytes[i] = '\n';
    e->word[0] = e->more, e->word[1] = e->bytes, e->word[2] = e->more + 1, e->word[3] = e->more + 11;
    e->ours = true;
    errand_goes(a, e);
}

// --- The program of an extension

// Before each part a line with its length. For one that failed its number comes first, and the length only when something was said. The
// headers that were asked for stand before it, with their length behind the word.
static void tell_part(Text *to, const void *bytes, size_t len, int error, Text head) {
    char line[100];
    int n = 0;
    if (error) n = snprintf(line, sizeof line, "%d", error);
    if (!error || len) n += snprintf(line + n, sizeof line - (size_t)n, error ? " %zu" : "%zu", len);
    if (head.len) n += snprintf(line + n, sizeof line - (size_t)n, " headers %zu", head.len);
    line[n++] = '\n';
    text_add(to, line, (size_t)n), text_add(to, head.data, head.len), text_add(to, bytes, len);
}

static void *extension_runs(void *data) {
    Run *r = data;
    enum { MOST_ASKED_FOR = MOST_OPENED - 4 };
    char *asked[MOST_ASKED_FOR + 1];
    size_t count = parts_of(r->asked, r->asked_len, asked, MOST_ASKED_FOR);
    wchar_t *kept = joined(r->folder, L"\\kept", L""), *around = bare_surroundings();
    Lock *lock = count || !r->asked_len ? lock_for(r->folder, asked, count, false) : NULL;
    bool ok = lock && lock_opens(lock, r->folder, true, false, false) && lock_opens(lock, kept, true, true, false);
    // Where everybody can read a program anyway, such as below Program Files, its rights are not ours to change.
    if (ok && !lock_opens(lock, r->program, false, false, true)) ok = is_systems(r->program);
    HANDLE out = ok ? handed(r->out, HANDS_OUTPUT) : NULL, none = nowhere(), job = NULL;
    ok = ok && out && none && r->in && (job = new_job(true, 1, 512u << 20)) && job_shuts(job);
    enter();
    r->job = job;
    ok = ok && !r->stopped;
    leave();
    Start s = { .program = r->program + 4, .folder = kept + 4, .line = r->line, .surroundings = around, .in = r->in, .out = out, .err = none, .job = job, .lock = lock, .tight = true, .flags = DETACHED_PROCESS };
    DWORD code = 126;
    HANDLE process = ok ? start_program(&s, &r->id) : NULL;
    close_handle(&out), close_handle(&none);
    if (process) {
        while (WaitForSingleObject(process, 200) == WAIT_TIMEOUT) if (size_of(r->out) > MOST_FROM_LOCK) TerminateJobObject(job, STOPPED);
        GetExitCodeProcess(process, &code);
        CloseHandle(process);
    } else if (!r->stopped) {
        const char *why = lock ? "say Could not start it. Try again\n" : "say AppContainer \xE2\x80\x94 Unavailable\n";
        write_all(r->out, why, strlen(why));
    }
    lock_end(lock);
    free(kept), free(around);
    run_ended(r, r->stopped ? STOPPED : short_code(code));
    return NULL;
}

// Where its program is, as the system calls it: its own, or for an extension that is only a recipe the one of Bloodcast that follows recipes.
static wchar_t *extension_program(HANDLE folder) {
    static const wchar_t *const names[] = { L"run.exe", L"run", L"recipe.txt" };
    HANDLE file = NULL;
    int i = 0;
    for (; i < 3 && !file; i++) file = open_in(folder, names[i], FILE_READ_ATTRIBUTES, FILE_OPEN, FILE_NON_DIRECTORY_FILE);
    wchar_t *out = file ? real_path(file) : NULL;
    if (file) CloseHandle(file);
    if (!out || i < 3) return out;
    free(out);
    wchar_t *self = own_program(), *cut = wcsrchr(self, L'\\');
    if (cut) *cut = 0;
    wchar_t *path = joined(self, L"\\recipe.exe", L"");
    char *text = bc_utf8_path(path, NULL);
    out = real_path_of(text);
    free(text), free(path), free(self);
    return out;
}

// Starts the program in the folder that is the first of `parts`, with the others for its words. It reads the facts and what came so far, and
// gets the folders in `more`, each with `r` or `w` in front. Returns its run number, or 0 when there is none.
uint64_t bloodcast_talk_start(uint64_t talk, const uint8_t *more, size_t more_len, const uint8_t *parts, size_t len, const uint8_t *facts, size_t facts_len) {
    char *bytes = copied(parts, len), *p[13];
    HANDLE folder = parts_of(bytes, len, p, 12) >= 2 ? folder_at(p[0]) : NULL, kept = NULL;
    uint64_t number = 0;
    Run *r = calloc(1, sizeof *r);
    if (!r) abort();
    r->kept = true;
    r->folder = folder ? real_path(folder) : NULL;
    // Only from there: what is below it is what the lock leaves out.
    wchar_t *id = r->folder ? wcsrchr(r->folder, L'\\') : NULL;
    bool ok = id && id - r->folder > 11 && !_wcsnicmp(id - 11, L"\\extensions", 11) && (!more_len || !more[more_len - 1]);
    if (ok) kept = open_in(folder, L"kept", FILE_TRAVERSE, FILE_OPEN_IF, FILE_DIRECTORY_FILE);
    if (kept && (r->program = extension_program(folder))) {
        Text in = {};
        tell_part(&in, facts, facts_len, 0, (Text){});
        enter();
        Talk *t = talk_of(talk);
        for (Answer *a = t ? t->first : NULL; a; a = a->next) tell_part(&in, a->body.data, a->body.len, a->error, a->head);
        leave();
        r->line = line_of("../run", p + 1);
        r->asked = copied(more, more_len), r->asked_len = more_len;
        r->in = handed_bytes(in.data, in.len);
        r->out = unnamed_file();
        text_end(&in);
        if (r->line && r->in && r->out) {
            number = run_add(r);
            if (!beside(extension_runs, r)) number = 0;
        }
    }
    if (!number) { enter(); run_forget(r); leave(); }
    if (kept) CloseHandle(kept);
    if (folder) CloseHandle(folder);
    free(bytes);
    return number;
}

// --- Lines that stay open, and signing in

#include "../converse.h"
#include "../signin.h"

static void signin_wake(void) { wake(); }
static void talk_hangs_up(Talk *t) { lines_end(&t->lines); }

typedef struct { Answer *to; Line *line; size_t len; bool raw; char steps[]; } Speech;

// It has a thread of its own: a device that says nothing must not keep other work waiting.
static void *speak(void *data) {
    Speech *s = data;
    char *said = line_talk(s->line, s->steps, s->len, s->raw);
    line_drop(s->line);
    Text body = {};
    if (said) say(&body, said);
    free(said);
    fill(s->to, said ? 200 : 0, &body, NULL);
    free(s);
    return NULL;
}

// The parts are the address, `bytes` when they are written in hexadecimal, and the steps (converse.h).
void bloodcast_talk_line(uint64_t talk, const uint8_t *bytes, size_t len) {
    Answer *a = place(talk);
    const char *to = (const char *)bytes, *end = to + len, *how = a && len && !bytes[len - 1] ? to + strlen(to) + 1 : end;
    if (how >= end) return;
    const char *steps = how + strlen(how) + 1;
    Speech *s = calloc(1, sizeof *s + (size_t)(end - steps));
    if (!s) abort();
    s->to = a, s->len = (size_t)(end - steps), s->raw = *how;
    memcpy(s->steps, steps, s->len);
    a->most = MOST_CAME;
    enter();
    s->line = line_for(&a->talk->lines, to);
    leave();
    pends(a, NULL);
    if (beside(speak, s)) return;
    line_drop(s->line);
    fill(a, 0, &(Text){}, NULL);
    free(s);
}

// --- Errands of Bloodcast for itself

// A process that was started for one of these never becomes the launcher.
__attribute__((constructor)) static void run_errand(void) {
    int count = 0;
    wchar_t **words = CommandLineToArgvW(GetCommandLineW(), &count);
    if (words && count == 2 && !wcscmp(words[1], L"--altered")) ExitProcess((UINT)alter_picture());
    if (words && count == 3 && !wcscmp(words[1], L"--interrupt")) ExitProcess((UINT)interrupt(words[2]));
    LocalFree(words);
}
