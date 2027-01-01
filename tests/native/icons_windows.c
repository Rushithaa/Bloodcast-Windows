// Checks native/windows/icons.c on this Windows. From the top of the repository:
//   clang -std=gnu23 -DUNICODE -D_UNICODE -DCOBJMACROS -DNOMINMAX -Wno-unused-parameter -o icons_windows.exe tests/native/icons_windows.c native/windows/icons.c native/windows/host.c
//     -luser32 -lgdi32 -lshell32 -lole32 -luuid -ladvapi32 -ldwmapi -lshlwapi -lwinhttp -lwindowscodecs -lruntimeobject -ld2d1 -ldwrite
// It works in a folder of its own, puts the background and the look of the desktop back, and leaves what it drew in the folder that
// BLOODCAST_TEST_SHOW names. With BLOODCAST_TEST_SITE it also asks for that picture.
#include "../../native/windows/host.h"
#include <math.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <stdio.h>

#define LATER UINT64_MAX
uint64_t bloodcast_draw_icon(uint64_t, uint64_t, float, float, float, uint32_t, const uint8_t *, size_t, uint8_t *, size_t);
uint64_t bloodcast_thumb(const uint8_t *, size_t, float, float, float, float, uint8_t *, size_t);
uint64_t bloodcast_extension_thumb(const uint8_t *, size_t, float, float, float, float, uint32_t, uint8_t *, size_t);
uint64_t bloodcast_icon_kept(const uint8_t *, size_t, const uint8_t *, size_t, uint8_t *, size_t);
void bloodcast_icon_keep(const uint8_t *, size_t, const uint8_t *, size_t, const uint8_t *, size_t);
void bloodcast_icons_made(const uint8_t *, size_t);
uint64_t bloodcast_icons_asked(uint8_t *, size_t);
void bloodcast_icon_ahead(float, float, const uint8_t *, size_t);
void bloodcast_forget_icons(void);
void bloodcast_check_icons(void);
uint64_t bloodcast_icons_outdated(void);
uint64_t bloodcast_emoji_known(const uint8_t *, size_t, uint8_t *, size_t);
uint64_t bloodcast_wallpaper(const uint8_t *, size_t, const uint8_t *, size_t);
uint64_t bloodcast_appear(uint64_t);
uint64_t bloodcast_desktop_colors(void);
uint64_t bloodcast_photograph(uint64_t, const uint8_t *, size_t);
uint64_t bloodcast_looking(void);
void bloodcast_look(const uint8_t *, size_t);

#define T(s) (const uint8_t *)(s), strlen(s)
static int failed;
static char home[MAX_PATH]; // with `/`
static uint8_t px[512 * 512 * 4];

#define expect(what, ...) expect_(what, (__VA_ARGS__))
static void expect_(const char *what, bool ok) { printf("%s %s\n", ok ? "PASS" : "FAIL", what); fflush(stdout); failed += !ok; }

static void pump(DWORD ms) {
    const ULONGLONG until = GetTickCount64() + ms;
    MSG m;
    do {
        while (PeekMessageW(&m, NULL, 0, 0, PM_REMOVE)) TranslateMessage(&m), DispatchMessageW(&m);
        MsgWaitForMultipleObjects(0, NULL, FALSE, 10, QS_ALLINPUT);
    } while (GetTickCount64() < until);
}

static char *in_home(const char *name) {
    static char out[4][MAX_PATH * 2];
    static int i;
    char *to = out[i++ % 4];
    snprintf(to, sizeof *out, "%s/%s", home, name);
    return to;
}

static void put(const char *path, const void *bytes, size_t len) {
    FILE *f = fopen(path, "wb");
    if (f) fwrite(bytes, 1, len, f), fclose(f);
}

static size_t bitmap(uint8_t *out, int w, int h, uint32_t color) {
    BITMAPFILEHEADER f = { 0x4D42, 54 + (DWORD)(w * h * 4), 0, 0, 54 };
    BITMAPINFOHEADER i = { sizeof i, w, h, 1, 32, BI_RGB };
    memcpy(out, &f, 14), memcpy(out + 14, &i, 40);
    for (int n = 0; n < w * h; n++) memcpy(out + 54 + n * 4, &color, 4);
    return 54 + (size_t)(w * h) * 4;
}

// What was drawn, as a picture over grey, to look at.
static void show(const char *name, int w, int h) {
    const char *to = getenv("BLOODCAST_TEST_SHOW");
    if (!to) return;
    uint8_t *all = malloc(54 + (size_t)(w * h) * 4);
    char path[MAX_PATH * 2];
    size_t len = bitmap(all, w, h, 0);
    for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) {
        const uint8_t *p = px + (y * w + x) * 4;
        for (int k = 0; k < 3; k++) all[54 + ((h - 1 - y) * w + x) * 4 + k] = (uint8_t)((p[2 - k] * p[3] + 96 * (255 - p[3])) / 255);
    }
    snprintf(path, sizeof path, "%s/%s.bmp", to, name);
    put(path, all, len);
    free(all);
}

static size_t seen(size_t count) { size_t n = 0; for (size_t i = 0; i < count; i++) n += px[i * 4 + 3] > 40; return n; }
static size_t colors(size_t count) { size_t n = 0; for (size_t i = 0; i < count; i++) { const uint8_t *p = px + i * 4; n += p[3] > 200 && abs(p[0] - p[2]) > 40; } return n; }

static uint64_t icon(const char *name, float box, float scale) {
    uint64_t is = LATER;
    for (int i = 0; i < 400 && is == LATER; i++) { is = bloodcast_draw_icon(0, 20, box, box, scale, 0, T(name), px, sizeof px); pump(1); }
    return is;
}

static uint64_t thumb(const char *name, float w, float h, float scale) {
    uint64_t is = 0;
    for (int i = 0; i < 500 && !is; i++) { is = bloodcast_thumb(T(name), w, h, scale, 6, px, sizeof px); pump(10); }
    return is;
}

static uint64_t open_picture(const char *name, float w, float h, float scale, uint32_t ink) {
    uint64_t is = 0;
    for (int i = 0; i < 1500 && !is; i++) { is = bloodcast_extension_thumb(T(name), w, h, scale, 6, ink, px, sizeof px); pump(10); }
    return is;
}

static uint8_t copied[54 + 20 * 20 * 4];
const uint8_t *bloodcast_picture(uint64_t id, size_t *len) { *len = id == 7 ? sizeof copied : 0; return id == 7 ? copied : NULL; }

static void icons(void) {
    expect("a sign has the size and the color that were asked for", bloodcast_draw_icon(1, 0, 16, 16, 2, 0x3366CC, T("search"), px, sizeof px) == 32 && seen(1024) > 60 && px[0] == 0x33 && px[1] == 0x66 && px[2] == 0xCC);
    expect("a sign on a tile fills more", bloodcast_draw_icon(5, 0, 26, 14, 2, 0xFFFFFF, T("trash"), px, sizeof px) == 52 && seen(52 * 52) > 0);
    show("tile", 52, 52);
    expect("a picture that has no room is none", bloodcast_draw_icon(1, 0, 16, 16, 1, 0, T("search"), px, 1023) == 0);
    expect("the icon of an app", icon("C:/Windows/System32/notepad.exe", 26, 2) == 52 && seen(52 * 52) > 800 && colors(52 * 52) > 100);
    show("notepad", 52, 52);
    expect("a large one", icon("C:/Windows/explorer.exe", 96, 2) == 192 && seen(192 * 192) > 12000);
    show("explorer", 192, 192);
    expect("a folder's", icon("C:/Windows", 26, 1) == 26 && seen(26 * 26) > 200);
    show("folder", 26, 26);
    expect("our own", icon("", 80, 1) == 80 && seen(6400) > 3000);
    show("own", 80, 80);
    expect("the settings of Windows", icon("ms-settings:display", 32, 1) == 32 && seen(1024) > 100);
    show("settings", 32, 32);
    icon("C:/Nowhere/nothing.exe", 32, 1);
    const size_t none = seen(1024);
    expect("a file that is gone has a sign", none > 20 && none < 700 && !colors(1024));
    IShellItem *apps = NULL, *one = NULL;
    IEnumShellItems *each = NULL;
    size_t tried = 0, drawn = 0;
    CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    SHCreateItemFromParsingName(L"shell:AppsFolder", NULL, &IID_IShellItem, (void **)&apps);
    if (apps) IShellItem_BindToHandler(apps, NULL, &BHID_EnumItems, &IID_IEnumShellItems, (void **)&each);
    while (each && tried < 40 && IEnumShellItems_Next(each, 1, &one, NULL) == S_OK) {
        wchar_t *id = NULL;
        char name[1000], *path;
        if (SUCCEEDED(IShellItem_GetDisplayName(one, SIGDN_PARENTRELATIVEPARSING, &id)) && (path = strstr(path = bc_utf8(id, NULL), "://") ? path : bc_utf8_path(id, NULL))) {
            snprintf(name, sizeof name, "shell:AppsFolder/%s", path);
            tried++;
            const bool ok = icon(name, 32, 1) == 32 && (seen(1024) > 150 || colors(1024));
            if (!ok) printf("     none for %s\n", name);
            drawn += ok;
        }
        IShellItem_Release(one);
    }
    printf("     %zu of %zu installed apps\n", drawn, tried);
    expect("installed apps have their icons", tried > 0 && drawn == tried);
    bloodcast_icon_ahead(32, 1, T("C:/Windows/regedit.exe"));
    pump(600);
    expect("one that was made ahead is there at once", bloodcast_draw_icon(0, 0, 32, 32, 1, 0, T("C:/Windows/regedit.exe"), px, sizeof px) == 32);
    bloodcast_icon_ahead(33, 1, T("C:/Windows/regedit.exe"));
    bloodcast_forget_icons();
    expect("a forgotten one is made anew", bloodcast_draw_icon(0, 0, 33, 33, 1, 0, T("C:/Windows/regedit.exe"), px, sizeof px) == LATER);
    bloodcast_check_icons();
    pump(50), bloodcast_icons_outdated();
    expect("icons are not outdated by themselves", bloodcast_icons_outdated() == 0);
    SHChangeNotify(SHCNE_ASSOCCHANGED, SHCNF_IDLIST | SHCNF_FLUSH, NULL, NULL);
    pump(1500);
    const bool once = bloodcast_icons_outdated() == 1;
    expect("they are, once, when other apps open files", once && bloodcast_icons_outdated() == 0);
}

static void kept(void) {
    uint8_t some[16 * 16 * 4], got[sizeof some] = {};
    for (size_t i = 0; i < sizeof some; i++) some[i] = (uint8_t)(i * 7);
    const char *name = in_home("app.lnk");
    put(name, "one", 3);
    expect("nothing is kept at first", bloodcast_icon_kept(T("0 16"), T(name), NULL, 0) == 0);
    bloodcast_icon_keep(T("0 16"), T(name), some, sizeof some);
    expect("an icon is kept", bloodcast_icon_kept(T("0 16"), T(name), NULL, 0) == 16 && bloodcast_icon_kept(T("0 16"), T(name), got, sizeof got) == 16 && !memcmp(some, got, sizeof got));
    expect("but not for another size", bloodcast_icon_kept(T("0 17"), T(name), NULL, 0) == 0);
    put(name, "other", 5);
    expect("nor for an app that changed", bloodcast_icon_kept(T("0 16"), T(name), NULL, 0) == 0);
    bloodcast_icons_made(T("0 16\tone\n0 16\ttwo\n"));
    FILE *f = NULL;
    for (int i = 0; i < 300 && !f; i++) pump(20), f = fopen(in_home("asked"), "rb");
    char said[64] = "";
    if (f) fread(said, 1, 63, f), fclose(f);
    expect("another Bloodcast hears which icons to make", !strcmp(said, "0 16\tone\n0 16\ttwo\n"));
}

static void emoji(void) {
    static const char lines[] = "😀\n👍🏽\n👨‍👩‍👧\n❤️\n🇺🇸\n→\n\U000E0FFF\n🏳️‍🌈\n1️⃣";
    uint8_t known[16] = { 9, 9, 9, 9, 9, 9, 9, 9, 9, 9 };
    expect("each line of emoji is answered", bloodcast_emoji_known(T(lines), known, sizeof known) == 9 && known[9] == 9);
    printf("     face %d skin %d family %d heart %d flag %d arrow %d none %d rainbow %d key %d\n", known[0], known[1], known[2], known[3], known[4], known[5], known[6], known[7], known[8]);
    expect("those that every Windows has are known", known[0] && known[1] && known[3] && known[5] && !known[6]);
    bool whole = true;
    const char *each[] = { "😀", "👍🏽", "❤️", "🫡", "🏆" };
    for (int i = 0; i < 5; i++) {
        if (bloodcast_draw_icon(2, 0, 40, 28, 2, 0, T(each[i]), px, sizeof px) != 80) { if (i != 3) whole = false; continue; }
        int left = 80, right = 0, top = 80, low = 0;
        for (int y = 0; y < 80; y++) for (int x = 0; x < 80; x++) if (px[(y * 80 + x) * 4 + 3] > 20) left = min(left, x), right = max(right, x + 1), top = min(top, y), low = max(low, y + 1);
        whole &= abs(max(right - left, low - top) - 56) <= 2 && abs(left + right - 80) <= 2 && abs(top + low - 80) <= 2 && colors(6400) > 300;
        char name[16];
        snprintf(name, sizeof name, "emoji%d", i);
        show(name, 80, 80);
    }
    expect("an emoji is in color, in the middle and as large as it should be", whole);
    expect("what is no emoji is not drawn", bloodcast_draw_icon(2, 0, 40, 28, 2, 0, T("\U000E0FFF"), px, sizeof px) == 0);
}

static void pictures(void) {
    static uint8_t all[54 + 200 * 100 * 4];
    const char *name = in_home("picture.bmp");
    put(name, all, bitmap(all, 200, 100, 0xFF2040E0));
    expect("the picture of a file", thumb(name, 50, 50, 2) == 1);
    show("thumb", 100, 100);
    const uint8_t *middle = px + (50 * 100 + 50) * 4;
    expect("has its colors, its shape and round corners", middle[0] == 0x20 && middle[1] == 0x40 && middle[2] == 0xE0 && middle[3] == 255 && !px[(20 * 100 + 50) * 4 + 3] && px[(28 * 100 + 50) * 4 + 3] == 255 && px[(25 * 100) * 4 + 3] < 128);
    put(name = in_home("small.bmp"), all, bitmap(all, 10, 10, 0xFF2040E0));
    expect("a small one is not blown up", thumb(name, 50, 50, 2) == 1 && seen(10000) > 300 && seen(10000) <= 400);
    put(name = in_home("plain.xyz"), "text", 4);
    expect("a file without a picture has none", thumb(name, 50, 50, 1) == 2 && thumb("C:/Nowhere/nothing.png", 50, 50, 1) == 2);
    bitmap(copied, 20, 20, 0xFF11AA33);
    expect("a copied picture", thumb("#7", 20, 20, 1) == 1 && px[(10 * 20 + 10) * 4] == 0x11 && px[(10 * 20 + 10) * 4 + 1] == 0xAA && thumb("#8", 20, 20, 1) == 2);
    CreateDirectoryA(in_home("kept"), NULL), CreateDirectoryA(in_home("kept/in"), NULL), CreateDirectoryA(in_home("else"), NULL);
    static const char sign[] = "<svg xmlns=\"http://www.w3.org/2000/svg\" viewBox=\"0 0 24 24\"><circle cx=\"12\" cy=\"12\" r=\"10\"/></svg>";
    static const char drawing[] = "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"40\" height=\"20\"><rect width=\"20\" height=\"20\" fill=\"#ff0000\"/><rect x=\"20\" width=\"20\" height=\"20\" fill=\"#0000ff\"/></svg>";
    put(in_home("kept/in/sign.svg"), T(sign)), put(in_home("kept/drawing.svg"), T(drawing)), put(in_home("else/secret.svg"), T(drawing)), put(in_home("kept/photo.bmp"), all, bitmap(all, 30, 30, 0xFF2040E0));
    char at[MAX_PATH * 2];
#define KEPT(what) (snprintf(at, sizeof at, "%s/kept\n%s", home, what), at)
    expect("a drawing of an extension", open_picture(KEPT("drawing.svg"), 80, 80, 1, 0x00FF00) == 1 && px[(40 * 80 + 20) * 4] == 255 && px[(40 * 80 + 60) * 4 + 2] == 255 && !px[(10 * 80 + 40) * 4 + 3]);
    show("drawing", 80, 80);
    expect("its sign in one color gets the ink", open_picture(KEPT("in/sign.svg"), 80, 80, 1, 0x22CC44) == 1 && px[(40 * 80 + 40) * 4] == 0x22 && px[(40 * 80 + 40) * 4 + 1] == 0xCC && !px[(10 * 80 + 40) * 4 + 3]);
    show("sign", 80, 80);
    expect("and a tile in a row", open_picture(KEPT("in/sign.svg"), 22, 22, 2, 0xFFFFFF) == 1 && px[(22 * 44 + 2) * 4 + 3] > 0 && px[(22 * 44 + 22) * 4 + 3] == 255);
    show("sign_row", 44, 44);
    expect("its picture of points", open_picture(KEPT("photo.bmp"), 30, 30, 1, 0) == 1 && px[(15 * 30 + 15) * 4 + 2] == 0xE0);
    static const char *const bad[] = { "../else/secret.svg", "in/../drawing.svg", "..\\else\\secret.svg", "gone.svg", "in", "drawing.svg:x", "in/", ". /x", "jump/secret.svg", "" };
    wchar_t *from = bc_wide_path(T(in_home("kept/jump"))), *to = bc_wide_path(T(in_home("else"))), line[1200];
    _snwprintf(line, 1200, L"cmd /c mklink /J \"%ls\" \"%ls\" >nul", from, to);
    _wsystem(line);
    expect("a junction was made", GetFileAttributesW(from) != INVALID_FILE_ATTRIBUTES);
    bool shut = true;
    for (size_t i = 0; i < sizeof bad / sizeof *bad; i++) if (open_picture(KEPT(bad[i]), 30, 30, 1, 0) != 2) shut = false, printf("     opened %s\n", bad[i]);
    expect("nothing outside of its folder is read", shut);
    RemoveDirectoryW(from);
    expect("nor a site without encryption", open_picture("http://example.com/a.png", 30, 30, 1, 0) == 2);
    const char *site = getenv("BLOODCAST_TEST_SITE");
    if (site) { expect("a picture on a site", open_picture(site, 100, 100, 1, 0) == 1 && seen(10000) > 500); show("site", 100, 100); }
}

static void wallpaper(void) {
    static uint8_t all[54 + 320 * 200 * 4];
    IDesktopWallpaper *desk = NULL;
    wchar_t *was = NULL, *is = NULL;
    DESKTOP_WALLPAPER_POSITION how = DWPOS_FILL;
    if (FAILED(CoCreateInstance(&CLSID_DesktopWallpaper, NULL, CLSCTX_ALL, &IID_IDesktopWallpaper, (void **)&desk))) return expect("there is a desktop", false);
    IDesktopWallpaper_GetWallpaper(desk, NULL, &was), IDesktopWallpaper_GetPosition(desk, &how);
    put(in_home("kept/back.gif"), all, bitmap(all, 320, 200, 0xFF705030));
    put(in_home("kept/back.webp"), all, bitmap(all, 320, 200, 0xFF307050));
    put(in_home("kept/back.png"), "no picture", 10);
    char at[MAX_PATH * 2];
    const char *to = in_home("own/wallpapers");
    expect("what is no picture is no background", bloodcast_wallpaper(T(KEPT("back.png")), T(to)) == 0 && bloodcast_wallpaper(T(KEPT("gone.png")), T(to)) == 0 && bloodcast_wallpaper(T(KEPT("photo.bmp")), T(to)) == 0);
    bool set = true;
    for (int i = 0; i < 10; i++) set &= bloodcast_wallpaper(T(KEPT("back.gif")), T(to)) == 1;
    expect("a picture is the background", set && SUCCEEDED(IDesktopWallpaper_GetWallpaper(desk, NULL, &is)) && is && wcsstr(is, L"\\own\\wallpapers\\wallpaper-"));
    WIN32_FIND_DATAA one;
    int count = 0;
    HANDLE each = FindFirstFileA(in_home("own/wallpapers/wallpaper-*"), &one);
    for (BOOL more = each != INVALID_HANDLE_VALUE; more; more = FindNextFileA(each, &one)) count++;
    FindClose(each);
    expect("only the last eight are kept", count == 8);
    expect("one that not every Windows shows is written anew", bloodcast_wallpaper(T(KEPT("back.webp")), T(to)) == 1 && SUCCEEDED(IDesktopWallpaper_GetWallpaper(desk, NULL, &is)) && wcsstr(is, L".png"));
    IDesktopWallpaper_SetPosition(desk, how);
    IDesktopWallpaper_SetWallpaper(desk, NULL, was ? was : L"");
    IDesktopWallpaper_Release(desk);
}

static void looks(void) {
    static const wchar_t key[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize", value[] = L"AppsUseLightTheme";
    DWORD was = 1, size = sizeof was;
    const bool had = RegGetValueW(HKEY_CURRENT_USER, key, value, RRF_RT_REG_DWORD, NULL, &was, &size) == ERROR_SUCCESS;
    bool follows = true;
    printf("     desktop colors %llx\n", bloodcast_desktop_colors());
    for (DWORD i = 0; i < 2; i++) {
        const DWORD to = i ^ !!was;
        RegSetKeyValueW(HKEY_CURRENT_USER, key, value, REG_DWORD, &to, sizeof to);
        SendMessageTimeoutW(HWND_BROADCAST, WM_SETTINGCHANGE, 0, (LPARAM)L"ImmersiveColorSet", SMTO_ABORTIFHUNG, 1000, NULL);
        pump(700);
        printf("     light %lu: %llx\n", to, bloodcast_desktop_colors());
        follows &= bloodcast_desktop_colors() >> 24 == to && bloodcast_appear(0) == to && bloodcast_appear(1) == to;
    }
    if (had) RegSetKeyValueW(HKEY_CURRENT_USER, key, value, REG_DWORD, &was, sizeof was); else RegDeleteKeyValueW(HKEY_CURRENT_USER, key, value);
    SendMessageTimeoutW(HWND_BROADCAST, WM_SETTINGCHANGE, 0, (LPARAM)L"ImmersiveColorSet", SMTO_ABORTIFHUNG, 1000, NULL);
    expect("light and dark follow the desktop", follows);
}

static LRESULT CALLBACK red(HWND w, UINT m, WPARAM a, LPARAM b) {
    if (m != WM_PAINT) return DefWindowProcW(w, m, a, b);
    PAINTSTRUCT p;
    RECT r;
    HDC on = BeginPaint(w, &p);
    HBRUSH with = CreateSolidBrush(RGB(210, 40, 60));
    GetClientRect(w, &r), FillRect(on, &r, with), DeleteObject(with), EndPaint(w, &p);
    return 0;
}

static void windows(void) {
    expect("without a window there is no picture", bloodcast_photograph(0, T(in_home("none.png"))) == 0);
    const WNDCLASSW kind = { .lpfnWndProc = red, .hInstance = GetModuleHandleW(NULL), .lpszClassName = L"TestPalette" };
    RegisterClassW(&kind);
    HWND palette = CreateWindowExW(WS_EX_TOPMOST, L"TestPalette", L"Bloodcast", WS_POPUP | WS_VISIBLE, 200, 200, 300, 200, NULL, NULL, kind.hInstance, NULL);
    pump(500);
    const char *to = in_home("palette.png");
    bool ok = bloodcast_photograph(0, T(to)) == 1 && thumb(to, 300, 200, 1) == 1;
    expect("a picture of the palette", ok && px[(100 * 300 + 150) * 4] == 210 && px[(100 * 300 + 150) * 4 + 1] == 40);
    HWND other = CreateWindowExW(WS_EX_TOPMOST, L"BUTTON", L"", WS_POPUP | WS_VISIBLE, 200, 200, 300, 200, NULL, NULL, kind.hInstance, NULL);
    pump(300);
    to = in_home("behind.png");
    ok = bloodcast_photograph(0, T(to)) == 1 && thumb(to, 300, 200, 1) == 1;
    expect("also when another window is in front of it", ok && px[(100 * 300 + 150) * 4] == 210);
    DestroyWindow(other);
    expect("the settings are not open", bloodcast_photograph(1, T(in_home("none.png"))) == 0);
    HWND settings = CreateWindowExW(0, L"TestPalette", L"Settings", WS_POPUP | WS_VISIBLE, 600, 200, 100, 80, NULL, NULL, kind.hInstance, NULL);
    pump(300);
    to = in_home("settings.png");
    expect("the settings", bloodcast_photograph(1, T(to)) == 1 && thumb(to, 100, 80, 1) == 1 && px[(40 * 100 + 50) * 4 + 3] == 255);
    DestroyWindow(settings);
    SetForegroundWindow(palette);
    HWND before = GetForegroundWindow();
    expect("nothing is looked at", bloodcast_looking() == 0);
    bloodcast_look(T(in_home("picture.bmp")));
    pump(1500);
    HWND look = FindWindowW(L"BloodcastLook", L"picture.bmp");
    expect("a file is looked at, and the keyboard stays", bloodcast_looking() == (before == palette ? 1 : 2) && look && IsWindowVisible(look) && GetForegroundWindow() == before);
    RECT r;
    GetClientRect(look, &r);
    HDC dc = GetDC(look);
    const COLORREF middle = GetPixel(dc, r.right / 2, r.bottom / 2);
    ReleaseDC(look, dc);
    expect("its picture is there", GetRValue(middle) == 0x20 && GetBValue(middle) == 0xE0);
    bloodcast_look(T(in_home("plain.xyz")));
    pump(800);
    expect("the next one takes its place", FindWindowW(L"BloodcastLook", L"plain.xyz") == look);
    SendMessageW(look, WM_CLOSE, 0, 0);
    expect("its own button closes it", bloodcast_looking() == 0);
    bloodcast_look(T(in_home("picture.bmp")));
    bloodcast_look(NULL, 0);
    expect("and so does an empty path", bloodcast_looking() == 0);
    DestroyWindow(palette);
}

int main(void) {
    char temp[MAX_PATH];
    GetTempPathA(MAX_PATH, temp);
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    if (getenv("BLOODCAST_TEST_HOME")) {
        const size_t len = (size_t)bloodcast_icons_asked(px, sizeof px);
        char to[MAX_PATH * 2], fresh[MAX_PATH * 2];
        snprintf(to, sizeof to, "%s/asked", getenv("BLOODCAST_TEST_HOME")), snprintf(fresh, sizeof fresh, "%s.new", to);
        put(fresh, px, len);
        return !MoveFileA(fresh, to);
    }
    snprintf(home, sizeof home, "%sbloodcast-icons-%lu", temp, GetCurrentProcessId());
    for (char *c = home; *c; c++) if (*c == '\\') *c = '/';
    CreateDirectoryA(home, NULL);
    SetEnvironmentVariableA("LOCALAPPDATA", home), SetEnvironmentVariableA("BLOODCAST_TEST_HOME", home);
    SetEnvironmentVariableA("BLOODCAST_VERIFY_DIR", NULL);
    expect("this is not the one that makes icons", bloodcast_icons_asked(px, sizeof px) == 0);
    kept(), icons(), emoji(), pictures(), wallpaper(), looks(), windows();
    char line[MAX_PATH + 32];
    snprintf(line, sizeof line, "rmdir /s /q \"%s\"", home);
    for (char *c = line + 12; *c; c++) if (*c == '/') *c = '\\';
    system(line);
    printf(failed ? "%d failed\n" : "all passed\n", failed);
    return failed != 0;
}
