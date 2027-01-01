// The clipboard on Windows, with real windows of another process: this program again. It uses the clipboard and the keyboard, so nobody
// should work on the computer meanwhile. Build it with clang and the flags and libraries of package.blood, and native/windows/host.c beside it.
#define TEXTS_FOLDER L"Bloodcast test"
#define HAS_RUNS
#define HAS_COPIES
#include "../../native/windows/clipboard.c"
#include <aclapi.h>

static int failed;
static HWND target;
int64_t bloodcast_target(void) { return (int64_t)(LONG_PTR)target; }

static _Atomic int run_ended;
static char *run_said;
static uint32_t run_code;
uint64_t bc_run_begin(void) { run_ended = 0; return 7; }
void bc_run_end(uint64_t run, const void *printed, size_t len, uint32_t code) {
    free(run_said);
    run_said = calloc(len + 1, 1);
    memcpy(run_said, printed, len);
    run_code = code;
    run_ended = (int)run;
}

static void expect(const char *what, bool ok) {
    printf("%s  %s\n", ok ? "ok  " : "FAIL", what);
    fflush(stdout);
    failed += !ok;
}

static void turn(DWORD ms) {
    for (ULONGLONG until = GetTickCount64() + ms; GetTickCount64() < until; Sleep(2)) for (MSG m; PeekMessageW(&m, NULL, 0, 0, PM_REMOVE);) DispatchMessageW(&m);
}

// --- The other app

static const wchar_t *other_how;

static LRESULT CALLBACK other_turn(HWND w, UINT m, WPARAM a, LPARAM b) {
    if (m == WM_RENDERFORMAT && a == CF_UNICODETEXT) {
        Sleep(wcsstr(other_how, L"slow") ? 2500 : 100);
        SetClipboardData(CF_UNICODETEXT, global_of(L"promised", 18));
        return 0;
    }
    if (m == WM_RENDERFORMAT) return SetClipboardData((UINT)a, global_of("<b>promised</b>", 16)), 0;
    if (m == WM_KEYDOWN && a == 'C' && GetKeyState(VK_CONTROL) < 0 && !wcsstr(other_how, L"nothing")) {
        if (wcsstr(other_how, L"tardy")) Sleep(900);
        const Part parts[] = { { CF_UNICODETEXT, L"quiet words", 24 } };
        put(w, parts, 1, false);
        return 0;
    }
    if (m == WM_DESTROY) PostQuitMessage(0);
    return DefWindowProcW(w, m, a, b);
}

static int other(const wchar_t *how) {
    other_how = how;
    WNDCLASSW kind_of = { .lpfnWndProc = other_turn, .hInstance = GetModuleHandleW(NULL), .lpszClassName = L"Bloodcast test", .hbrBackground = (HBRUSH)(COLOR_WINDOW + 1) };
    RegisterClassW(&kind_of);
    HWND w = CreateWindowExW(0, kind_of.lpszClassName, how, WS_OVERLAPPEDWINDOW | WS_VISIBLE, 100, 100, 400, 200, NULL, NULL, kind_of.hInstance, NULL);
    if (wcsstr(how, L"edit")) {
        HWND edit = CreateWindowExW(0, L"EDIT", L"one two\r\nthree four", WS_CHILD | WS_VISIBLE | ES_MULTILINE | ES_NOHIDESEL, 0, 0, 380, 150, w, NULL, kind_of.hInstance, NULL);
        SetFocus(edit);
        if (!wcsstr(how, L"none")) SendMessageW(edit, EM_SETSEL, 4, 14);
    }
    if (wcsstr(how, L"secret")) {
        HWND edit = CreateWindowExW(0, L"EDIT", L"hunter2", WS_CHILD | WS_VISIBLE | ES_PASSWORD, 0, 0, 380, 50, w, NULL, kind_of.hInstance, NULL);
        SetFocus(edit);
        SendMessageW(edit, EM_SETSEL, 0, -1);
    }
    if (wcsstr(how, L"promise")) {
        open_within(w, 1000);
        EmptyClipboard();
        SetClipboardData(CF_UNICODETEXT, NULL);
        SetClipboardData(kind(KIND_HTML), NULL);
        CloseClipboard();
    }
    if (wcsstr(how, L"late mark")) {
        const Part parts[] = { { CF_UNICODETEXT, L"hush", 10 } };
        put(w, parts, 1, false);
        SetTimer(w, 1, 700, NULL);
    }
    for (MSG m; GetMessageW(&m, NULL, 0, 0) > 0; DispatchMessageW(&m)) if (m.message == WM_TIMER && m.hwnd == w) {
        KillTimer(w, 1);
        open_within(w, 1000);
        mark_open();
        CloseClipboard();
    }
    return 0;
}

static HANDLE other_runs;
static HWND start_other(const wchar_t *how) {
    wchar_t self[MAX_PATH], command[MAX_PATH + 100];
    STARTUPINFOW start = { .cb = sizeof start };
    PROCESS_INFORMATION is;
    GetModuleFileNameW(NULL, self, MAX_PATH);
    swprintf(command, MAX_PATH + 100, L"\"%ls\" --other \"%ls\"", self, how);
    CreateProcessW(NULL, command, NULL, NULL, FALSE, 0, NULL, NULL, &start, &is);
    CloseHandle(is.hThread);
    other_runs = is.hProcess;
    WaitForInputIdle(is.hProcess, 3000);
    HWND w = NULL;
    for (int i = 0; i < 200 && !(w = FindWindowW(L"Bloodcast test", how)); i++) turn(10);
    turn(300);
    return w;
}
static void end_other(void) {
    TerminateProcess(other_runs, 0);
    WaitForSingleObject(other_runs, 2000);
    CloseHandle(other_runs);
}
// Windows lets only the app in front give its place away, or one that got a key.
static bool bring(HWND w) {
    for (int i = 0; i < 20 && GetForegroundWindow() != w; i++) {
        INPUT key[2] = { { .type = INPUT_KEYBOARD, .ki = { .wVk = 0xE8 } }, { .type = INPUT_KEYBOARD, .ki = { .wVk = 0xE8, .dwFlags = KEYEVENTF_KEYUP } } };
        SendInput(2, key, sizeof *key);
        SetForegroundWindow(w);
        turn(50);
    }
    return GetForegroundWindow() == w;
}

// --- What is asked for

static uint8_t got[1 << 20];
static bool ready(uint64_t most, DWORD ms, uint64_t is) {
    int64_t stamp = bloodcast_clipboard_stamp();
    uint64_t said = 0;
    for (ULONGLONG until = GetTickCount64() + ms; !(said = bloodcast_clipboard_ready(stamp, most)) && GetTickCount64() < until;) turn(3);
    return said == is;
}
static const char *got_text(int64_t n) { return n < 0 ? "none" : (got[n] = 0, (const char *)got); }
static const char *text_now(void) { return ready(0, 3000, 1) ? got_text(bloodcast_clipboard_text(bloodcast_clipboard_stamp(), got, sizeof got - 1)) : "late"; }
static const char *files_now(void) { return ready(0, 3000, 1) ? got_text(bloodcast_clipboard_files(bloodcast_clipboard_stamp(), got, sizeof got - 1)) : "late"; }
static const char *picture_now(uint64_t most) { return ready(most, 5000, 1) ? got_text(bloodcast_clipboard_picture(bloodcast_clipboard_stamp(), got, sizeof got - 1)) : "late"; }
static int64_t style_now(void) {
    int64_t n = -2;
    if (!ready(0, 3000, 1)) return -3;
    for (int i = 0; i < 500 && (n = bloodcast_clipboard_style(bloodcast_clipboard_stamp(), 1 << 20, got, sizeof got - 1)) == -2; i++) turn(3);
    return n;
}
static bool put_text(const wchar_t *text, const Part *more, size_t n) {
    Part parts[8] = { { CF_UNICODETEXT, text, (wcslen(text) + 1) * 2 } };
    for (size_t i = 0; i < n; i++) parts[i + 1] = more[i];
    return put(own_window(), parts, n + 1, false);
}
static int64_t selected(void) {
    bloodcast_selected_ask();
    for (int i = 0; i < 600 && !bloodcast_selected_ready(); i++) turn(3);
    int64_t n = bloodcast_selected_text(got, sizeof got - 1);
    got[n > 0 ? n : 0] = 0;
    return n;
}
static uint64_t ids(const char *about) { return strtoull(about, NULL, 10); }

// What net.c does, without a file.
static uint8_t *kept_all;
static size_t kept_len, kept_more;
uint64_t bc_copies_keep(const uint8_t *path, size_t path_len, const uint8_t *text, size_t len, const uint8_t *packed, size_t more) {
    (void)path, (void)path_len;
    if (!(kept_all = malloc(len + more))) return 0;
    memcpy(kept_all, text, len), memcpy(kept_all + len, packed, more);
    kept_len = len, kept_more = more;
    return 1;
}
const uint8_t *bc_copies_opened(size_t *len, const uint8_t **packed, size_t *more) {
    if (kept_all) *len = kept_len, *packed = kept_all + kept_len, *more = kept_more;
    return kept_all;
}
void bc_copies_let_go(void) { free(kept_all), kept_all = NULL; }

static void test_copies(void) {
    expect("the clipboard may be used", !bloodcast_clipboard_denied());
    int64_t before = bloodcast_clipboard_stamp();
    expect("a stamp stays while nothing is copied", before == bloodcast_clipboard_stamp());
    put_text(L"one\r\ntwo \u00e9\U0001F600", NULL, 0);
    expect("and is another one after a copy", bloodcast_clipboard_stamp() > before);
    expect("a text is read, with its lines", !strcmp(text_now(), "one\ntwo \xc3\xa9\xf0\x9f\x98\x80"));
    expect("once", bloodcast_clipboard_text(bloodcast_clipboard_stamp(), got, sizeof got) == -1);
    expect("a text has no files", !strcmp(files_now(), ""));
    ready(0, 3000, 1);
    memset(got, 9, 8);
    expect("one that does not fit tells its length and stays", bloodcast_clipboard_text(bloodcast_clipboard_stamp(), got, 3) == 14 && got[0] == 9 && bloodcast_clipboard_text(bloodcast_clipboard_stamp(), got, 14) == 14);
    int64_t old = bloodcast_clipboard_stamp();
    ready(0, 3000, 1);
    put_text(L"new", NULL, 0);
    expect("another copy is not taken for it", bloodcast_clipboard_text(old, got, sizeof got) == -1 && !strcmp(text_now(), "new"));
    expect("a text has no picture", !strcmp(picture_now(1 << 20), ""));
    static wchar_t cp[] = L"https://example.com/";
    const Part link = { kind(KIND_LINK), cp, sizeof cp };
    put(own_window(), &link, 1, false);
    expect("a link alone is a text", !strcmp(text_now(), "https://example.com/"));
    ready(0, 3000, 1);
    turn(UNWANTED + 1500);
    expect("what nobody comes for is let go", !copied);
}

static void test_secrets(void) {
    const DWORD no = 0, yes = 1;
    const int marks[] = { KIND_NO_MONITOR, KIND_IGNORE, KIND_HISTORY };
    bool all = true;
    for (int i = 0; i < 3; i++) {
        const Part mark = { kind(marks[i]), &no, sizeof no };
        put_text(L"secret", &mark, 1);
        int64_t stamp = bloodcast_clipboard_stamp();
        all &= stamp < 0 && bloodcast_clipboard_ready(stamp, 1 << 20) == 1 && !copied && bloodcast_clipboard_text(stamp, got, sizeof got) == -1 && bloodcast_clipboard_text(-stamp, got, sizeof got) == -1;
    }
    expect("each mark makes a secret, which is not read", all);
    const Part mark = { kind(KIND_HISTORY), &yes, sizeof yes };
    put_text(L"open", &mark, 1);
    expect("one that may be kept is none", bloodcast_clipboard_stamp() > 0);
    put_text(L"password", NULL, 0);
    bloodcast_mark_secret();
    expect("what Bloodcast marks is one", bloodcast_clipboard_stamp() < 0 && IsClipboardFormatAvailable(kind(KIND_NO_MONITOR)) && IsClipboardFormatAvailable(CF_UNICODETEXT));
    expect("a secret is copied with its marks", bloodcast_style_copy(0, (const uint8_t *)"a\nb", 3) == 1 && bloodcast_clipboard_stamp() < 0 && IsClipboardFormatAvailable(CF_UNICODETEXT) && IsClipboardFormatAvailable(kind(KIND_CLOUD)));
    start_other(L"late mark");
    int64_t stamp = bloodcast_clipboard_stamp();
    expect("a mark that is late is not there at first", stamp > 0);
    turn(1000);
    expect("and makes a secret of the same copy", bloodcast_clipboard_stamp() == -stamp && bloodcast_clipboard_text(stamp, got, sizeof got) == -1);
    bloodcast_mark_secret();
    DWORD number = GetClipboardSequenceNumber();
    put_text(L"mine", NULL, 0);
    end_other();
    start_other(L"promise");
    number = GetClipboardSequenceNumber();
    bloodcast_mark_secret();
    expect("what another app copied is not marked", GetClipboardSequenceNumber() == number && bloodcast_clipboard_stamp() > 0);
    end_other();
}

static void test_promises(void) {
    start_other(L"promise");
    int64_t stamp = bloodcast_clipboard_stamp();
    ULONGLONG since = GetTickCount64();
    bloodcast_clipboard_ready(stamp, 0);
    expect("asking waits for nobody", GetTickCount64() - since < 50);
    expect("what is promised is read", !strcmp(text_now(), "promised"));
    ready(0, 3000, 1);
    turn(200);
    expect("and is still the same copy", bloodcast_clipboard_stamp() == stamp);
    end_other();
    start_other(L"slow promise");
    stamp = bloodcast_clipboard_stamp();
    bool held = false;
    uint64_t said = 0;
    for (since = GetTickCount64(); GetTickCount64() - since < 1500 && said != 2;) {
        ULONGLONG at = GetTickCount64();
        said = bloodcast_clipboard_ready(stamp, 0);
        held |= bloodcast_clipboard_stamp() != stamp || GetTickCount64() - at > 50;
        turn(5);
    }
    expect("an app that hangs is told of, and holds up nobody", said == 2 && !held);
    turn(3000);
    end_other();
    put_text(L"after", NULL, 0);
    expect("nor the next copy", !strcmp(text_now(), "after"));
}

static void test_style(void) {
    static const char html[] = "Version:0.9\r\nStartHTML:00000097\r\nEndHTML:00000120\r\nStartFragment:00000097\r\nEndFragment:00000120\r\n<b>four</b>", rtf[] = "{\\rtf1 {\\b four}}";
    const Part looks[] = { { kind(KIND_HTML), html, sizeof html }, { kind(KIND_RTF), rtf, sizeof rtf } };
    put_text(L"four", NULL, 0);
    expect("a plain text has no look", style_now() == 0);
    put_text(L"four", looks, 2);
    expect("the look of a text is kept", style_now() > 0);
    uint64_t id = ids((char *)got), size = 0;
    size_t len = 0;
    const uint8_t *both = bloodcast_picture(id, &len);
    if (both) memcpy(&size, both, 8);
    expect("as its HTML and then its RTF", both && size == sizeof html - 1 && len == 8 + size + sizeof rtf - 1 && !memcmp(both + 8, html, size) && !memcmp(both + 8 + size, rtf, sizeof rtf - 1));
    expect("and the text is there after it", !strcmp(got_text(bloodcast_clipboard_text(bloodcast_clipboard_stamp(), got, sizeof got - 1)), "four"));
    put_text(L"else", NULL, 0);
    int64_t stamp = bloodcast_clipboard_stamp();
    expect("nothing changes when a look is gone", !bloodcast_style_copy(id + 1, (const uint8_t *)"x", 1) && bloodcast_clipboard_stamp() == stamp);
    expect("a text comes back as it looked", bloodcast_style_copy(id, (const uint8_t *)"4\n5", 3) == 1 && !strcmp(text_now(), "4\n5") && style_now() > 0 && ids((char *)got) == id);
    open_within(own_window(), 1000);
    wchar_t *wide = taken(CF_UNICODETEXT, 1 << 20, &len);
    CloseClipboard();
    expect("with the lines that Windows wants", wide && !wcscmp(wide, L"4\r\n5"));
    free(wide);
    bloodcast_pictures_keep((const uint8_t *)"0", 1);
    expect("and is let go", !bloodcast_picture(id, &len));
}

static uint8_t *drawn(UINT w, UINT h, const wchar_t *text, size_t *len) {
    BITMAPINFO about = { .bmiHeader = { .biSize = sizeof(BITMAPINFOHEADER), .biWidth = (LONG)w, .biHeight = (LONG)h, .biPlanes = 1, .biBitCount = 32 } };
    void *dots;
    HDC dc = CreateCompatibleDC(NULL);
    HBITMAP bitmap = CreateDIBSection(dc, &about, DIB_RGB_COLORS, &dots, NULL, 0);
    HFONT font = CreateFontW(-24, 0, 0, 0, FW_NORMAL, 0, 0, 0, 0, 0, 0, CLEARTYPE_QUALITY, 0, L"Segoe UI");
    SelectObject(dc, bitmap), SelectObject(dc, font);
    RECT all = { 0, 0, (LONG)w, (LONG)h }, room = { 20, 10, (LONG)w, (LONG)h };
    FillRect(dc, &all, GetStockObject(WHITE_BRUSH));
    DrawTextW(dc, text, -1, &room, 0);
    GdiFlush();
    *len = sizeof about.bmiHeader + (size_t)w * h * 4;
    uint8_t *out = malloc(*len);
    memcpy(out, &about.bmiHeader, sizeof about.bmiHeader);
    memcpy(out + sizeof about.bmiHeader, dots, (size_t)w * h * 4);
    DeleteDC(dc), DeleteObject(bitmap), DeleteObject(font);
    return out;
}

static wchar_t folder[MAX_PATH];
static char *in_folder(const wchar_t *name) {
    wchar_t path[MAX_PATH];
    swprintf(path, MAX_PATH, L"%ls\\%ls", folder, name);
    return bc_utf8_path(path, NULL);
}
static void write_file(const char *path, const void *bytes, size_t len) {
    wchar_t *wide = bc_wide_path(path, strlen(path));
    FILE *f = _wfopen(wide, L"wb");
    fwrite(bytes, 1, len, f), fclose(f), free(wide);
}

static void test_pictures(void) {
    size_t len;
    uint8_t *dib = drawn(600, 120, L"Bloodcast reads this\nand the second line", &len);
    const Part part = { CF_DIB, dib, len };
    put(own_window(), &part, 1, false);
    expect("a picture that nobody wants is not read", !strcmp(picture_now(0), ""));
    expect("nor one that is too large", !strcmp(picture_now(100), ""));
    const char *about = picture_now(1 << 20);
    uint64_t id = ids(about);
    expect("a bitmap becomes a PNG", id && strstr(about, "\t600\t120\t") && !strcmp(strrchr(about, '\t') + 1, (bloodcast_picture(id, &len), sprintf((char *)got + 900, "%zu", len), (char *)got + 900)));
    const uint8_t *png = bloodcast_picture(id, &len);
    UINT w, h;
    uint8_t *dots = dots_of(png, len, 0, &w, &h);
    expect("with its colors, and all of it is seen", dots && w == 600 && dots[0] == 255 && dots[3] == 255 && !memcmp(dots, dib + 40 + 600 * 119 * 4, 3));
    free(dots);
    put_text(L"else", NULL, 0);
    expect("it is put back in all kinds", bloodcast_picture_copy(id) == 1 && IsClipboardFormatAvailable(kind(KIND_PNG)) && IsClipboardFormatAvailable(CF_DIB) && IsClipboardFormatAvailable(CF_BITMAP));
    expect("and is the same one", ids(picture_now(1 << 20)) == id);
    expect("one that is gone is not put back", !bloodcast_picture_copy(id + 1));

    uint8_t clear[4 * 4 * 4];
    for (int i = 0; i < 16; i++) clear[i * 4] = 10, clear[i * 4 + 1] = 20, clear[i * 4 + 2] = 200, clear[i * 4 + 3] = i < 8 ? 128 : 0;
    size_t v5_len;
    uint8_t *v5 = bitmap_of(clear, 4, 4, true, &v5_len);
    const Part clear_part = { CF_DIBV5, v5, v5_len };
    put(own_window(), &clear_part, 1, false);
    uint64_t clear_id = ids(picture_now(1 << 20));
    png = bloodcast_picture(clear_id, &len);
    dots = png ? dots_of(png, len, 0, &w, &h) : NULL;
    expect("what can be seen through stays so", dots && !memcmp(dots, clear, 32) && dots[63] == 0);
    free(dots), free(v5);

    bool two = bloodcast_read_picture(id, NULL, 0) == 7;
    for (int i = 0; i < 3000 && !run_ended; i++) turn(5);
    printf("      it reads: %s", run_said ? run_said : "");
    expect("the text in it is read, line by line", two && run_ended == 7 && !run_code && run_said && !strcmp(run_said, "Bloodcast reads this\nand the second line\n"));
    expect("no picture is no run", !bloodcast_read_picture(id + 1, NULL, 0) && !bloodcast_read_picture(0, (const uint8_t *)"C:/no such.png", 14));

    char *shot = in_folder(L"shot \u00e9.png"), *bad = in_folder(L"bad.png");
    png = bloodcast_picture(id, &len);
    write_file(shot, png, len), write_file(bad, "no picture", 10);
    bool begun = bloodcast_read_picture(0, (uint8_t *)shot, strlen(shot)) == 7;
    for (int i = 0; i < 3000 && !run_ended; i++) turn(5);
    expect("and that in a file", begun && run_said && strstr(run_said, "second line"));
    bloodcast_read_picture(0, (uint8_t *)bad, strlen(bad));
    for (int i = 0; i < 3000 && !run_ended; i++) turn(5);
    expect("what is no picture fails", run_ended && run_code);

    expect("a file is copied", bloodcast_file_copy((uint8_t *)shot, strlen(shot)) == 1 && !strcmp(files_now(), shot) && IsClipboardFormatAvailable(kind(KIND_PNG)));
    char both[1024];
    sprintf(both, "%s\n%s", shot, bad);
    expect("several are copied", bloodcast_file_copy((uint8_t *)both, strlen(both)) == 1 && !strcmp(files_now(), both));
    strcat(both, ".gone");
    int64_t stamp = bloodcast_clipboard_stamp();
    expect("nothing changes when one is gone", !bloodcast_file_copy((uint8_t *)both, strlen(both)) && bloodcast_clipboard_stamp() == stamp);
    expect("nothing is left on an empty clipboard", bloodcast_clipboard_empty() == 1 && !CountClipboardFormats() && !strcmp(text_now(), ""));

    // Screenshots
    bloodcast_texts_state();
    for (int i = 0; i < 1000 && !has_engine; i++) turn(5);
    expect("this Windows can read pictures", bloodcast_texts_state() == 0 && has_engine == 1);
    char **paths = calloc(3, sizeof *paths);
    paths[0] = _strdup(shot), paths[1] = _strdup(bad);
    bc_read_texts(paths);
    expect("screenshots wait to be read", bloodcast_texts_unread() == 2);
    for (int i = 0; i < 3000 && bloodcast_texts_unread(); i++) turn(5);
    turn(100);
    char *text = bc_text_in(shot, changed_at(shot));
    expect("and their text is known, on one line", text && !strcmp(text, "Bloodcast reads this and the second line "));
    free(text);
    expect("but not of one that changed", !bc_text_in(shot, 5));
    wchar_t *kept = texts_path(false);
    expect("it is kept on the disk", GetFileAttributesW(kept) != INVALID_FILE_ATTRIBUTES);
    for (size_t i = 0; i < known.count; i++) free(known.all[i].path), free(known.all[i].text);
    known.count = 0, known.loaded = false;
    text = bc_text_in(shot, changed_at(shot));
    expect("and is there after a restart", text && strstr(text, "second"));
    free(text);
    PACL list_of = NULL;
    PSECURITY_DESCRIPTOR about_file = NULL;
    GetNamedSecurityInfoW(kept, SE_FILE_OBJECT, DACL_SECURITY_INFORMATION, NULL, NULL, &list_of, NULL, &about_file);
    SECURITY_DESCRIPTOR_CONTROL how = 0;
    DWORD version;
    GetSecurityDescriptorControl(about_file, &how, &version);
    expect("where only this account can open it", list_of && list_of->AceCount == 1 && how & SE_DACL_PROTECTED);
    LocalFree(about_file);
    bloodcast_texts_forget();
    expect("until it is forgotten, on the disk too", GetFileAttributesW(kept) == INVALID_FILE_ATTRIBUTES && !bc_text_in(shot, changed_at(shot)));
    // One that changes is read anew, and what is still being read when they are forgotten goes nowhere.
    paths = calloc(2, sizeof *paths), paths[0] = _strdup(shot);
    bc_read_texts(paths);
    for (int i = 0; i < 3000 && bloodcast_texts_unread(); i++) turn(5);
    turn(100);
    wchar_t *shot_wide = bc_wide_path(shot, strlen(shot));
    HANDLE touched = CreateFileW(shot_wide, FILE_WRITE_ATTRIBUTES, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    FILETIME earlier = { 0, 30000000 };
    bool moved = SetFileTime(touched, NULL, NULL, &earlier);
    CloseHandle(touched), free(shot_wide);
    expect("one that changed is no longer known", moved && !bc_text_in(shot, changed_at(shot)));
    paths = calloc(2, sizeof *paths), paths[0] = _strdup(shot);
    bc_read_texts(paths);
    for (int i = 0; i < 3000 && bloodcast_texts_unread(); i++) turn(5);
    turn(100);
    text = bc_text_in(shot, changed_at(shot));
    expect("until it is read again", text && strstr(text, "second"));
    free(text);
    paths = calloc(2, sizeof *paths), paths[0] = _strdup(shot);
    bc_read_texts(paths);
    bloodcast_texts_forget();
    for (int i = 0; i < 3000 && known.reading; i++) turn(5);
    expect("what is read while they are forgotten is not kept", !known.reading && !known.count && GetFileAttributesW(kept) == INVALID_FILE_ATTRIBUTES);
    *wcsrchr(kept, '\\') = 0;
    RemoveDirectoryW(kept), free(kept);

    // Kept copies
    char list[64];
    sprintf(list, " %llu 12 %llu", id, clear_id);
    expect("copies are kept", bloodcast_copies_keep((uint8_t *)"copies", 6, (uint8_t *)"words of mine", 13, (uint8_t *)list, strlen(list)) == 1 && kept_more > 1000);
    bloodcast_pictures_keep((const uint8_t *)"0", 1);
    expect("they are read again", bloodcast_copies_opened(got, 2) == 13 && !picture_count && bloodcast_copies_opened(got, sizeof got) == 13 && !memcmp(got, "words of mine", 13));
    size_t a = 0, b = 0;
    expect("with their pictures, and once", bloodcast_picture(id, &a) && bloodcast_picture(clear_id, &b) && !bloodcast_copies_opened(got, sizeof got));
    bloodcast_pictures_keep((const uint8_t *)"", 0);
    expect("no picture is left", !picture_count);
    free(shot), free(bad), free(dib);
}

static void test_selected(void) {
    target = NULL;
    expect("without an app nothing is selected", selected() == 0);
    HWND mine = CreateWindowExW(WS_EX_TOPMOST, L"STATIC", L"Bloodcast test palette", WS_POPUP | WS_VISIBLE, 0, 0, 50, 50, NULL, NULL, NULL, NULL);
    put_text(L"before", NULL, 0);
    int64_t stamp = bloodcast_clipboard_stamp();

    target = start_other(L"edit");
    expect("the app comes to the front", bring(target));
    expect("what is selected where the cursor is", selected() > 0 && !strcmp((char *)got, "two\nthree"));
    expect("is told once", bloodcast_selected_text(got, sizeof got) == 0);
    bloodcast_selected_ask();
    while (!bloodcast_selected_ready()) turn(3);
    expect("and not when it is too long", bloodcast_selected_text(got, 3) == -2);
    bring(mine);
    expect("also while the palette is in front", selected() > 0 && !strcmp((char *)got, "two\nthree") && GetForegroundWindow() == mine);
    bloodcast_selected_ask();
    bloodcast_selected_drop();
    expect("what is dropped is not told", bloodcast_selected_text(got, sizeof got) == 0);
    end_other();
    target = start_other(L"edit none");
    bring(target);
    expect("nothing is selected", selected() == 0);
    end_other();
    target = start_other(L"secret");
    bring(target);
    expect("a password is not told", selected() == 0);
    end_other();
    expect("none of this touched the clipboard", bloodcast_clipboard_stamp() == stamp);

    target = start_other(L"quiet");
    bring(target);
    expect("an app that tells nothing copies", selected() == 11 && !strcmp((char *)got, "quiet words"));
    expect("and what was copied before is back, as the same copy", bloodcast_clipboard_stamp() == stamp && !strcmp(text_now(), "before"));
    bring(mine);
    expect("also from behind the palette, which comes back", selected() == 11 && GetForegroundWindow() == mine && bloodcast_clipboard_stamp() == stamp);
    end_other();
    target = start_other(L"quiet tardy");
    bring(target);
    expect("one that copies late is not waited for", selected() == 0);
    turn(1500);
    expect("and its copy goes again", bloodcast_clipboard_stamp() == stamp && !strcmp(text_now(), "before"));
    end_other();
    target = start_other(L"quiet nothing");
    bring(target);
    expect("one that copies nothing has nothing", selected() == 0);
    turn(LATE_COPY);
    expect("and the clipboard is as it was", bloodcast_clipboard_stamp() == stamp && !strcmp(text_now(), "before"));
    expect("only Explorer has files", bloodcast_selected_files(got, sizeof got) == 0);
    end_other();

    char *one = in_folder(L"chosen one.txt"), *two = in_folder(L"chosen two.txt");
    write_file(one, "1", 1), write_file(two, "2", 1);
    PIDLIST_ABSOLUTE in = ILCreateFromPathW(folder), files[2];
    wchar_t *wide[2] = { bc_wide_path(one, strlen(one)), bc_wide_path(two, strlen(two)) };
    for (int i = 0; i < 2; i++) files[i] = ILCreateFromPathW(wide[i]);
    PCUITEMID_CHILD inside[2] = { ILFindLastID(files[0]), ILFindLastID(files[1]) };
    SHOpenFolderAndSelectItems(in, 2, inside, 0);
    HWND explorer = NULL;
    for (int i = 0; i < 1000 && !explorer; i++) {
        turn(10);
        for (HWND w = NULL; !explorer && (w = FindWindowExW(NULL, w, L"CabinetWClass", NULL));) {
            wchar_t title[MAX_PATH] = L"";
            GetWindowTextW(w, title, MAX_PATH);
            if (wcsstr(title, wcsrchr(folder, '\\') + 1)) explorer = w;
        }
    }
    turn(1500);
    target = explorer;
    int64_t n = -9;
    for (int i = 0; i < 5 && n <= 0; i++, turn(500)) {
        bloodcast_selected_ask();
        n = explorer ? bloodcast_selected_files(got, sizeof got) : -8;
    }
    size_t one_len = strlen(one) + 1, two_len = strlen(two) + 1;
    bool order = n > 0 && !strcmp((char *)got, one);
    expect("Explorer tells its files", n == (int64_t)(one_len + two_len) && !strcmp((char *)got + (order ? one_len : two_len), order ? two : one));
    bloodcast_selected_ask();
    expect("and not when they do not fit", bloodcast_selected_files(got, 5) == -2);
    if (explorer) PostMessageW(explorer, WM_CLOSE, 0, 0);
    DestroyWindow(mine);
    for (int i = 0; i < 2; i++) ILFree(files[i]), free(wide[i]);
    ILFree(in), free(one), free(two);
}

int wmain(int argc, wchar_t **argv) {
    if (argc > 2 && !wcscmp(argv[1], L"--other")) return other(argv[2]);
    CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    GetTempPathW(MAX_PATH, folder);
    GetLongPathNameW(folder, folder, MAX_PATH);
    swprintf(folder + wcslen(folder), 60, L"bloodcast clipboard %lu", GetCurrentProcessId());
    CreateDirectoryW(folder, NULL);
    test_copies();
    test_secrets();
    test_promises();
    test_style();
    test_pictures();
    test_selected();
    bloodcast_clipboard_empty();
    for (const wchar_t *const *name = (const wchar_t *const[]){ L"shot \u00e9.png", L"bad.png", L"chosen one.txt", L"chosen two.txt", NULL }; *name; name++) {
        wchar_t path[MAX_PATH];
        swprintf(path, MAX_PATH, L"%ls\\%ls", folder, *name);
        DeleteFileW(path);
    }
    for (int i = 0; i < 20 && !RemoveDirectoryW(folder); i++) turn(200);
    printf(failed ? "%d failed\n" : "all good\n", failed);
    return failed != 0;
}
