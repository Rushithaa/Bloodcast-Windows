// What native/windows/net.c does, on a Windows that somebody is signed in to. Files are made in a folder of its own. The clipboard is changed, and for
// a moment a window and the color picker are on the screen. With `online` it also asks GitHub and the exchange rates.
//   clang -std=gnu23 -DUNICODE -D_UNICODE -DCOBJMACROS -DNOMINMAX tests/native/net_windows.c -o net_windows.exe <the libraries in package.blood>
#define COPIES_NAME L"Bloodcast test/Kept copies"
#include "../../native/windows/host.c"
#include "../../native/windows/net.c"

static int failed;
#define CHECK(is) ((is) ? (void)0 : (void)(failed++, printf("FAILED %s:%d: %s\n", __FILE__, __LINE__, #is)))
#define S(text) (const uint8_t *)(text), strlen(text)

uint64_t bloodcast_market_index(const uint8_t *bytes, size_t size, uint64_t arm) { (void)arm; return size == 6 && !memcmp(bytes, "sample", 6) ? 42 : 0; }
uint64_t bloodcast_market_names(const uint8_t *bytes, size_t size, uint64_t arm) { return bloodcast_market_index(bytes, size, arm) ? 43 : 0; }

static char base[600];
static bool trash_works;
static char trashed[700];
uint64_t bloodcast_trash(const uint8_t *path, size_t len) {
    if (!trash_works) return 0;
    char to[700];
    static int n;
    snprintf(trashed, sizeof trashed, "%.*s", (int)len, path);
    snprintf(to, sizeof to, "%s/trash%d", base, ++n);
    wchar_t *a = disk_path(trashed), *b = disk_path(to);
    bool ok = MoveFileW(a, b);
    free(a), free(b);
    snprintf(trashed, sizeof trashed, "%s", to);
    return ok;
}

static char *at(const char *name) {
    static char all[8][700];
    static int turn;
    char *out = all[turn++ % 8];
    snprintf(out, sizeof all[0], "%s/%s", base, name);
    return out;
}
static void folder_at(const char *name) { wchar_t *w = disk_path(at(name)); CHECK(CreateDirectoryW(w, NULL)); free(w); }
static void file_at(const char *name, const void *bytes, size_t size) { wchar_t *w = disk_path(at(name)); DeleteFileW(w); CHECK(disk_write(w, bytes, size)); free(w); }
static void text_at(const char *name, const char *text) { file_at(name, text, strlen(text)); }
static bool is_there(const char *name) { wchar_t *w = disk_path(at(name)); bool is = !disk_none(w); free(w); return is; }
static bool has(const char *name, const char *text) {
    size_t n = 0;
    wchar_t *w = disk_path(at(name));
    char *all = disk_read(CreateFileW(w, GENERIC_READ, 7, NULL, OPEN_EXISTING, 0, NULL), 1 << 20, &n, NULL);
    bool same = all && n == strlen(text) && !memcmp(all, text, n);
    free(w), free(all);
    return same;
}

static void turn(void) {
    MSG m;
    while (PeekMessageW(&m, NULL, 0, 0, PM_REMOVE)) TranslateMessage(&m), DispatchMessageW(&m);
    Sleep(5);
}
#define UNTIL(is, ms) do { ULONGLONG end = GetTickCount64() + (ms); while (!(is) && GetTickCount64() < end) turn(); } while (0)

// --- The internet

static int64_t answer(int64_t (*ask)(uint8_t *, size_t), char *out, size_t cap) {
    int64_t n = -1;
    UNTIL((n = ask((uint8_t *)out, cap - 1)) >= 0, 40000);
    out[n > 0 ? n : 0] = 0;
    return n;
}

static void internet(bool online) {
    static char out[2 << 20];
    got_latest("{\"body\": \"\\\"tag_name\\\": \\\"v9\\\"\", \"tag_name\": \"v0.1.10\"}", 50, 200, NULL);
    CHECK(answer(bloodcast_latest, out, 32) == 7 && !strcmp(out, "v0.1.10"));
    CHECK(bloodcast_latest((uint8_t *)out, 32) == -1);
    for (int i = 0; i < 3; i++) {
        bloodcast_ask_rates(S(((const char *[]){ "http://example.org/", "https://127.0.0.1:9/", "no address" })[i]));
        CHECK(answer(bloodcast_rates, out, sizeof out) == 0);
    }
    CHECK(bloodcast_log_size() == -1);
    uint64_t n = bloodcast_shipped_log((uint8_t *)out, 262144);
    CHECK(n > 1000 && !bloodcast_shipped_log((uint8_t *)out, 10));
    printf("shipped log: %llu bytes\n", n);
    if (!online) return;
    bloodcast_ask_latest(S("https://api.github.com/repos/ChloeVPin/Bloodcast/releases/latest"));
    CHECK(answer(bloodcast_latest, out, 32) > 0);
    printf("latest of the original: %s\n", out);
    bloodcast_ask_latest(S("https://api.github.com/repos/Rushithaa/Bloodcast-Windows/releases/latest"));
    CHECK(answer(bloodcast_latest, out, 32) > 0);
    printf("latest of this one: %s\n", out);
    bloodcast_ask_rates(S("https://api.frankfurter.dev/v2/rates?base=EUR"));
    CHECK(answer(bloodcast_rates, out, sizeof out) > 100 && strstr(out, "USD"));
    printf("rates: %.60s\n", out);
    bloodcast_ask_log(S("https://api.github.com/repos/ChloeVPin/Bloodcast/releases?per_page=30"));
    int64_t size = -1;
    UNTIL((size = bloodcast_log_size()) >= 0, 40000);
    CHECK(size > 1000 && bloodcast_log((uint8_t *)out, sizeof out) == (uint64_t)size && bloodcast_log_size() == -1);
    printf("log: %lld bytes\n", size);
}

// --- The market

static int64_t market(const char *place, const char *recipe, size_t n, size_t size, unsigned change) {
    if (!bloodcast_market_begin(S(place), S(at("home")), (const uint8_t *)recipe, n, size, change)) return 0;
    UNTIL(bloodcast_market_size() != MARKET_RUNNING, 20000);
    int64_t how = bloodcast_market_size();
    if (how > 0 && !n) CHECK(bloodcast_market_catalog() == (change == 2 ? 43u : 42u));
    if (how > 0 && n) CHECK(bloodcast_market_share() == 1000);
    bloodcast_market_finish(0);
    return how;
}
static size_t recipe_for(char *out, size_t cap, const char *id, const char *path, const char *bytes) {
    char hex[65];
    market_digest(bytes, strlen(bytes), hex);
    return (size_t)snprintf(out, cap, "%s%c%s%c%s%cname Pens%cterms", id, 0, path, 0, hex, 0, 0);
}
static void old_folder(const char *name) {
    wchar_t *w = disk_path(at(name));
    HANDLE h = CreateFileW(w, FILE_WRITE_ATTRIBUTES, 7, NULL, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, NULL);
    FILETIME then = { 0, 30000000 };
    CHECK(SetFileTime(h, NULL, NULL, &then));
    CloseHandle(h), free(w);
}

static void markets(void) {
    char recipe[400];
    folder_at("home"), folder_at("store"), folder_at("store/bin"), folder_at("home/secrets");
    text_at("store/signed.txt", "sample");
    text_at("store/bin/recipe.txt", "one");
    CHECK(market(at("store"), "", 0, 0, 0) == 6 && market(at("store"), "", 0, 0, 2) == 6);
    CHECK(market(at("nowhere"), "", 0, 0, 0) == MARKET_DAMAGED);
    size_t n = recipe_for(recipe, sizeof recipe, "pens", "bin/recipe.txt", "one");
    CHECK(market(at("store"), recipe, n, 4, 0) == MARKET_DAMAGED && !is_there("home/extensions/pens"));
    text_at("home/secrets/pens.txt", "of an earlier one");
    CHECK(market(at("store"), recipe, n, 3, 0) == 3);
    CHECK(has("home/extensions/pens/recipe.txt", "one") && has("home/extensions/pens/about.txt", "name Pens") && has("home/extensions/pens/license.txt", "terms") && is_there("home/extensions/pens/kept"));
    CHECK(!is_there("home/secrets/pens.txt") && has("home/secrets/pens.before.txt", "of an earlier one"));
    // Not in the place of one that is there.
    CHECK(market(at("store"), recipe, n, 3, 0) == MARKET_WRITE);
    text_at("home/extensions/pens/kept/mine", "saved"), text_at("home/extensions/pens/settings.txt", "set");
    text_at("store/bin/recipe.txt", "second");
    n = recipe_for(recipe, sizeof recipe, "pens", "bin/recipe.txt", "second");
    CHECK(market(at("store"), recipe, n, 6, 1) == 6);
    CHECK(has("home/extensions/pens/recipe.txt", "second") && has("home/extensions/pens/kept/mine", "saved") && has("home/extensions/pens/settings.txt", "set"));
    // What was changed by hand stays.
    text_at("home/extensions/pens/recipe.txt", "by hand");
    CHECK(market(at("store"), recipe, n, 6, 1) == MARKET_WRITE && has("home/extensions/pens/recipe.txt", "by hand") && has("home/extensions/pens/kept/mine", "saved"));
    text_at("home/extensions/pens/recipe.txt", "second"), text_at("home/extensions/pens/own", "?");
    CHECK(market(at("store"), recipe, n, 6, 1) == MARKET_WRITE && is_there("home/extensions/pens/own"));
    // The computer stopped between the two moves of an update.
    wchar_t *a = disk_path(at("home/extensions/pens")), *b = disk_path(at("home/extensions/.before-pens-00000000-00000000"));
    CHECK(MoveFileW(a, b));
    folder_at("home/extensions/.install-pens-00000000-00000001"), folder_at("home/extensions/.install-pens-00000000-00000001/kept");
    text_at("home/extensions/.install-pens-00000000-00000001/kept/newer", "n");
    wchar_t *kept = disk_path(at("home/extensions/.before-pens-00000000-00000000/kept/mine")), *dir = disk_path(at("home/extensions/.before-pens-00000000-00000000/kept"));
    CHECK(DeleteFileW(kept) && RemoveDirectoryW(dir));
    free(a), free(b), free(kept), free(dir);
    old_folder("home/extensions/.before-pens-00000000-00000000"), old_folder("home/extensions/.install-pens-00000000-00000001");
    CHECK(market(at("store"), "", 0, 0, 0) == 6);
    CHECK(has("home/extensions/pens/recipe.txt", "second") && has("home/extensions/pens/kept/newer", "n") && !is_there("home/extensions/.install-pens-00000000-00000001") && !is_there("home/extensions/.before-pens-00000000-00000000"));
    CHECK(!bloodcast_market_begin(S(at("store")), S(at("home")), (const uint8_t *)recipe, recipe_for(recipe, sizeof recipe, "../x", "bin/recipe.txt", "second"), 6, 0));
    n = recipe_for(recipe, sizeof recipe, "nul", "bin/recipe.txt", "second");
    CHECK(market(at("store"), recipe, n, 6, 0) == MARKET_WRITE);
    // The trash, alone and with what it was told in secret.
    text_at("home/secrets/pens.txt", "secret");
    CHECK(!bloodcast_market_trash(S(at("home")), S("pens")) && has("home/secrets/pens.txt", "secret") && has("home/extensions/pens/recipe.txt", "second"));
    trash_works = true;
    CHECK(bloodcast_market_trash(S(at("home")), S("pens")) && !is_there("home/secrets/pens.txt") && !is_there("home/extensions/pens"));
    CHECK(has("trash1/secrets/pens.txt", "secret") && has("trash1/extensions/pens/recipe.txt", "second"));
    n = recipe_for(recipe, sizeof recipe, "pens", "bin/recipe.txt", "second");
    CHECK(market(at("store"), recipe, n, 6, 0) == 6 && bloodcast_market_trash(S(at("home")), S("pens")) && has("trash2/recipe.txt", "second"));
    CHECK(!bloodcast_market_trash(S(at("home")), S("pens")) && !bloodcast_market_trash(S(at("home")), S("..")));
    // The user's own cache is left alone: this looks for no list that is in it, and for none online.
    CHECK(market("https://127.0.0.1:9", "", 0, 0, 1) == MARKET_NETWORK);
    CHECK(bloodcast_market_begin(S("https://127.0.0.1:9"), S(at("home")), S(""), 0, 1) && bloodcast_market_defer() && !bloodcast_market_defer());
    CHECK(market(at("store"), "", 0, 0, 0) == 6);
    MarketJob cached = { .place = at("a list"), .data = "sample", .size = 6 };
    char name[65];
    market_digest(cached.place, strlen(cached.place), name);
    market_cache_write(at("cache"), name, &cached), market_cache_write(at("cache"), name, &cached);
    char path[80];
    snprintf(path, sizeof path, "cache/%s", name);
    CHECK(has(path, "sample"));
}

// --- Folders, copies and pictures

static char *listed(uint64_t dated, const char *path) {
    static char out[100000];
    uint64_t n = 0;
    bloodcast_list_folder(dated, S(path));
    UNTIL((n = bloodcast_folder((uint8_t *)out, sizeof out - 1)), 5000);
    out[n] = 0;
    return out;
}

static void folders(void) {
    folder_at("list"), folder_at("list/Ünder"), text_at("list/日本.txt", "x"), text_at("list/hidden", "x");
    wchar_t *hidden = disk_path(at("list/hidden"));
    SetFileAttributesW(hidden, FILE_ATTRIBUTE_HIDDEN);
    free(hidden);
    char *all = listed(0, at("list"));
    CHECK(!strncmp(all, "+\n", 2) && strstr(all, "\ndÜnder\n") && strstr(all, "\nf日本.txt\n") && !strstr(all, "hidden"));
    all = listed(1, at("list"));
    char *file = strstr(all, "\nf");
    CHECK(file && llabs(strtoll(file + 2, NULL, 10) - (long long)time(NULL)) < 60 && strstr(file, "\t日本.txt\n"));
    CHECK(!strcmp(listed(0, at("list/none")), "?\n") && !strcmp(listed(0, at("list/日本.txt")), "?\n"));
    CHECK(strstr(listed(0, "C:/"), "\ndWindows\n"));
    char deep[1200];
    snprintf(deep, sizeof deep, "deep");
    for (int i = 0; i < 6; i++) folder_at(deep), snprintf(deep + strlen(deep), sizeof deep - strlen(deep), "/%060d", i);
    folder_at(deep);
    snprintf(deep + strlen(deep), sizeof deep - strlen(deep), "/end");
    folder_at(deep);
    *strrchr(deep, '/') = 0;
    CHECK(!strcmp(listed(0, at(deep)), "+\ndend\n"));
    bloodcast_list_folder(0, S(at("list"))), bloodcast_list_folder(0, NULL, 0);
    CHECK(!bloodcast_folder(NULL, 0));
    uint8_t out[20];
    CHECK(bloodcast_backup_files(S("x"), out, 20) == 9 && !memcmp(out, "elsewhere", 9));
}

static uint64_t ended(void) { bloodcast_copies_wait(); return bloodcast_copies_state(); }

static void copies_kept(void) {
    size_t len, more;
    const uint8_t *packed, *text;
    const char *path = at("copies");
    CredDeleteW(COPIES_NAME, CRED_TYPE_GENERIC, 0);
    CHECK(bloodcast_copies_open(S(path)) && ended() == COPIES_DONE && !bc_copies_opened(&len, &packed, &more));
    struct { uint64_t size; char bytes[8]; } picture = { 8, "picture" };
    CHECK(bc_copies_keep(S(path), S("the copied text"), (uint8_t *)&picture, sizeof picture) && ended() == COPIES_DONE && !is_there("copies.new"));
    size_t n = 0;
    wchar_t *w = disk_path(path);
    char *raw = disk_read(CreateFileW(w, GENERIC_READ, 7, NULL, OPEN_EXISTING, 0, NULL), 4096, &n, NULL);
    bool plain = false;
    for (size_t i = 0; raw && i + 6 < n; i++) plain |= !memcmp(raw + i, "copied", 6);
    CHECK(raw && n > 40 && !plain);
    CHECK(bloodcast_copies_open(S(path)) && ended() == COPIES_DONE && (text = bc_copies_opened(&len, &packed, &more)) && len == 15 && !memcmp(text, "the copied text", 15) && more == sizeof picture && !memcmp(packed, &picture, more));
    bc_copies_let_go();
    if (raw) raw[n - 1] ^= 1, file_at("copies", raw, n);
    CHECK(bloodcast_copies_open(S(path)) && ended() == COPIES_DAMAGED);
    text_at("copies", "");
    CHECK(bloodcast_copies_open(S(path)) && ended() == COPIES_DAMAGED);
    CHECK(bc_copies_keep(S(path), S("again"), NULL, 0) && ended() == COPIES_DONE);
    CHECK(bloodcast_copies_drop(S(path)) == 1 && !is_there("copies"));
    bloodcast_copies_wait();
    CREDENTIALW *kept = NULL;
    CHECK(!CredReadW(COPIES_NAME, CRED_TYPE_GENERIC, 0, &kept));
    free(raw), free(w);
}

static void kept_pictures(void) {
    static const uint8_t gif[] = "GIF89a\1\0\1\0\200\0\0\0\200\377\0\0\0!\371\4\0\0\0\0\0,\0\0\0\0\1\0\1\0\0\2\2D\1\0;";
    folder_at("own"), folder_at("own/in");
    file_at("own/in/a.gif", gif, sizeof gif - 1), text_at("own/no.gif", "GIF89a but nothing else that could be read"), file_at("outside.gif", gif, sizeof gif - 1);
    char name[900];
    DWORD before = GetClipboardSequenceNumber();
    for (int i = 0; i < 5; i++) {
        snprintf(name, sizeof name, "%s\n%s", at("own"), ((const char *[]){ "no.gif", "none.gif", "../outside.gif", "in/../in/a.gif", "in\\a.gif" })[i]);
        CHECK(!bloodcast_kept_copy(S(name)));
    }
    CHECK(GetClipboardSequenceNumber() == before);
    snprintf(name, sizeof name, "%s\nin/a.gif", at("own"));
    CHECK(bloodcast_kept_copy(S(name)));
    CHECK(open_clipboard());
    HGLOBAL is = GetClipboardData(RegisterClipboardFormatW(L"GIF")), png = GetClipboardData(RegisterClipboardFormatW(L"PNG")), dib = GetClipboardData(CF_DIBV5);
    CHECK(is && GlobalSize(is) >= sizeof gif - 1 && !memcmp(GlobalLock(is), gif, sizeof gif - 1));
    CHECK(png && !memcmp(GlobalLock(png), "\211PNG", 4));
    BITMAPV5HEADER *head = dib ? GlobalLock(dib) : NULL;
    CHECK(head && head->bV5Width == 1 && *(uint32_t *)(head + 1) == 0xff0080ff);
    if (head) printf("the pixel: %08x\n", *(uint32_t *)(head + 1));
    CHECK(GetClipboardData(CF_BITMAP));
    CloseClipboard();
}

// --- This computer

static void computer(void) {
    for (int i = 0; i < 7; i++) {
        char out[1024];
        uint64_t n = bloodcast_machine((uint64_t)i, (uint8_t *)out, sizeof out - 1);
        out[n] = 0;
        printf("fact %d: %s\n", i, out);
        CHECK(n || i < 2);
        if (n) CHECK(strchr(out, '\t') || i == 4);
    }
    CHECK(bloodcast_stay_awake(1) && bloodcast_stay_awake(1) && awake && bloodcast_stay_awake(0) && !awake);
    bloodcast_keep_time(1), CHECK(timing), bloodcast_keep_time(0), CHECK(!timing);
    CHECK(bloodcast_events_right() == 1 && bloodcast_events(NULL, 0) == NO_CALENDAR);
}

static void sound(void) {
    char out[20000];
    uint64_t n = 0;
    bloodcast_sounds_ask(0, NULL, 0);
    UNTIL((n = bloodcast_sounds_told((uint8_t *)out, sizeof out - 1)), 3000);
    out[n] = 0;
    printf("devices: %s\n", out);
    CHECK(!strncmp(out, "here\n", 5) || !strcmp(out, "none"));
    bool plays = strstr(out, "\nout\t");
    bloodcast_sounds_ask(1, S("{0.0.0.00000000}.{00000000-0000-0000-0000-000000000000}"));
    UNTIL((n = bloodcast_sounds_told((uint8_t *)out, sizeof out - 1)), 3000);
    CHECK(n == 4 && !memcmp(out, "gone", 4));
    float before = 0;
    BOOL mute = 0;
    CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    IAudioEndpointVolume *v = volume_of(false);
    CHECK(plays == (v != NULL));
    if (!v) { CHECK(bloodcast_volume(0, 30) == -2 && bloodcast_volume(3, 0) == -2); printf("no device to play through\n"); return; }
    IAudioEndpointVolume_GetMasterVolumeLevelScalar(v, &before), IAudioEndpointVolume_GetMute(v, &mute);
    IAudioEndpointVolume_SetMute(v, FALSE, NULL);
    CHECK(bloodcast_volume(0, 30) == 30 && bloodcast_volume(1, 10) == 40 && bloodcast_volume(2, 15) == 25 && bloodcast_volume(2, 90) == 0 && bloodcast_volume(1, 95) == 95 && bloodcast_volume(1, 20) == 100);
    CHECK(bloodcast_volume(3, 0) == -1 && bloodcast_volume(2, 50) == -1 && bloodcast_volume(3, 2) == 50 && bloodcast_volume(3, 1) == -1 && bloodcast_volume(1, 1) == 51);
    IAudioEndpointVolume_SetMasterVolumeLevelScalar(v, before, NULL), IAudioEndpointVolume_SetMute(v, mute, NULL);
    printf("the volume went up, down and silent\n");
    printf("microphone: %lld\n", bloodcast_volume(4, 2));
}

static void press(WORD key) {
    INPUT in[2] = { { .type = INPUT_KEYBOARD, .ki.wVk = key }, { .type = INPUT_KEYBOARD, .ki = { .wVk = key, .dwFlags = KEYEVENTF_KEYUP } } };
    SendInput(2, in, sizeof *in);
}
static LRESULT CALLBACK colored(HWND window, UINT message, WPARAM w, LPARAM l) {
    if (message == WM_ERASEBKGND) {
        RECT r;
        GetClientRect(window, &r);
        HBRUSH brush = CreateSolidBrush(RGB(0x12, 0x34, 0x56));
        FillRect((HDC)w, &r, brush);
        DeleteObject(brush);
        return 1;
    }
    return DefWindowProcW(window, message, w, l);
}
static HWND picker(void) { return FindWindowW(L"BloodcastPicker", NULL); }

static void colors(void) {
    SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    WNDCLASSW kind = { .lpfnWndProc = colored, .hInstance = GetModuleHandleW(NULL), .lpszClassName = L"BloodcastColored" };
    RegisterClassW(&kind);
    HWND window = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, kind.lpszClassName, L"", WS_POPUP | WS_VISIBLE, 100, 100, 200, 200, NULL, NULL, kind.hInstance, NULL);
    SetForegroundWindow(window);
    int64_t rgb = -2;
    UNTIL(false, 300);
    SetCursorPos(200, 200);
    CHECK(bloodcast_picked_color() == -2 && bloodcast_pick_color());
    UNTIL(picker(), 3000);
    UNTIL(false, 200);
    CHECK(picker());
    press(VK_RIGHT), press(VK_RETURN);
    UNTIL((rgb = bloodcast_picked_color()) != -2, 3000);
    printf("color: %06llx\n", rgb);
    CHECK(rgb == 0x123456 && bloodcast_picked_color() == -2);
    CHECK(bloodcast_pick_color());
    UNTIL(picker(), 3000);
    UNTIL(false, 200);
    press(VK_ESCAPE);
    UNTIL((rgb = bloodcast_picked_color()) != -2, 3000);
    CHECK(rgb == -1);
    CHECK(bloodcast_pick_color());
    UNTIL(picker(), 3000);
    UNTIL(false, 200);
    INPUT click[2] = { { .type = INPUT_MOUSE, .mi.dwFlags = MOUSEEVENTF_LEFTDOWN }, { .type = INPUT_MOUSE, .mi.dwFlags = MOUSEEVENTF_LEFTUP } };
    SendInput(2, click, sizeof *click);
    UNTIL((rgb = bloodcast_picked_color()) != -2, 3000);
    CHECK(rgb == 0x123456);
    DestroyWindow(window);
}

static void clear(const wchar_t *folder) {
    wchar_t *all = disk_under(folder, L"*");
    WIN32_FIND_DATAW e;
    HANDLE look = FindFirstFileW(all, &e);
    for (bool more = look != INVALID_HANDLE_VALUE; more; more = FindNextFileW(look, &e)) {
        if (!wcscmp(e.cFileName, L".") || !wcscmp(e.cFileName, L"..")) continue;
        wchar_t *one = disk_under(folder, e.cFileName);
        if (e.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) clear(one);
        else DeleteFileW(one);
        free(one);
    }
    if (look != INVALID_HANDLE_VALUE) FindClose(look);
    free(all);
    RemoveDirectoryW(folder);
}

int main(int count, char **args) {
    setvbuf(stdout, NULL, _IONBF, 0);
    SetConsoleOutputCP(CP_UTF8);
    wchar_t temp[400];
    GetTempPathW(300, temp);
    swprintf(temp + wcslen(temp), 90, L"bloodcast-net-%lu", GetCurrentProcessId());
    CreateDirectoryW(temp, NULL);
    char *to = bc_utf8_path(temp, NULL);
    snprintf(base, sizeof base, "%s", to);
    free(to);
    if (count > 1 && !strcmp(args[1], "media")) return printf("media: %llu\n", bloodcast_media(count > 2 ? strtoull(args[2], NULL, 10) : 0)), 0;
    internet(count > 1 && !strcmp(args[1], "online"));
    markets();
    folders();
    copies_kept();
    kept_pictures();
    computer();
    sound();
    colors();
    printf("media: %llu\n", bloodcast_media(0));
    wchar_t *all = disk_path(base), *whole = malloc(2000);
    swprintf(whole, 1000, L"\\\\?\\%ls", all);
    clear(whole);
    free(all), free(whole);
    printf(failed ? "%d failed\n" : "all is well\n", failed);
    return failed != 0;
}
