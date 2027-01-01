// Whether the desktop is light or dark, and its accent color. The portal says so and tells of changes. Where there is none,
// the files and settings that other apps go by say it, and they are looked at again now and then.
#include "desktop.h"
#include "settings.h"
#include "window.h"

typedef enum { UNKNOWN, LIGHT, DARK } Ground;

static Ground by_name(char *theme) {
    if (!theme || !*theme) return UNKNOWN;
    return strcasestr(theme, "dark") || strcasestr(theme, "noir") || strcasestr(theme, "black") ? DARK : LIGHT;
}

static Ground named(char *theme) {
    Ground is = by_name(theme);
    free(theme);
    return is;
}

// The color behind the words of KDE's windows, as "35,38,41".
static Ground by_paper(void) {
    char *said = bloodcast_config_entry("kdeglobals", "Colors:Window", "BackgroundNormal");
    int r, g, b;
    Ground is = said && sscanf(said, "%d,%d,%d", &r, &g, &b) == 3 ? (299 * r + 587 * g + 114 * b < 128000 ? DARK : LIGHT) : UNKNOWN;
    free(said);
    return is;
}

static Ground by_gtk(const char *file) {
    char *wish = bloodcast_config_entry(file, "Settings", "gtk-application-prefer-dark-theme");
    bool dark = wish && (*wish == '1' || !strcasecmp(wish, "true"));
    free(wish);
    return dark ? DARK : named(bloodcast_config_entry(file, "Settings", "gtk-theme-name"));
}

static Ground without_portal(void) {
    Ground is = by_name(getenv("GTK_THEME"));
    if (!is && bloodcast_desktop() == DESKTOP_KDE) is = by_paper();
    if (!is) is = named(bloodcast_x_setting("Net/ThemeName"));
    if (!is) is = by_gtk("gtk-4.0/settings.ini");
    if (!is) is = by_gtk("gtk-3.0/settings.ini");
    if (!is) is = by_paper();
    return is;
}

// On the first start of all nothing tells how it was the last time, and the opening should not begin in the wrong look.
static void hear_it_once(void) {
    static bool done;
    if (done) return;
    done = true;
    char *was = bloodcast_settings_known() || !bloodcast_bus() ? NULL : bloodcast_kept("ground");
    const uint64_t until = bloodcast_now_ns() + 800000000;
    while (!was && !bloodcast_settings_known() && bloodcast_bus() && bloodcast_now_ns() < until) bloodcast_pump(20);
    free(was);
}

// Whether the desktop is light. What the user chose instead only Blood has to know: each window is told, see `set_theme`.
uint64_t bloodcast_appear(uint64_t how) { return hear_it_once(), (void)how, bloodcast_desktop_colors() >> 24; }

// Whether the desktop is light, as 1 << 24, and its accent color below that, or 0 for one it does not say.
uint64_t bloodcast_desktop_colors(void) {
    static Ground other, last;
    static uint64_t looked;
    const char *scheme = bloodcast_setting("color-scheme"), *accent = bloodcast_setting("accent-color");
    Ground is = scheme && *scheme == '1' ? DARK : scheme && *scheme == '2' ? LIGHT : UNKNOWN;
    // Before the desktop has answered, it is as it was the last time.
    if (!is && !last && !bloodcast_settings_known() && bloodcast_bus()) {
        char *was = bloodcast_kept("ground");
        is = !was ? UNKNOWN : *was == 'd' ? DARK : LIGHT;
        free(was);
    }
    // One without a wish of its own still has a theme.
    if (!is) is = by_name((char *)bloodcast_setting("gtk-theme"));
    if (!is) {
        const uint64_t now = bloodcast_now_ns();
        if (!looked || now - looked > 1000000000ull) looked = now, other = without_portal();
        is = other;
    }
    // A desktop is light unless it is told otherwise. Somebody who has put their own together, and set nothing, gets the
    // look that Bloodcast is known for.
    if (!is) is = bloodcast_desktop() == DESKTOP_OTHER || bloodcast_desktop() == DESKTOP_XFCE ? DARK : LIGHT;
    if (is != last && bloodcast_settings_known()) {
        last = is;
        bloodcast_keep("ground", is == DARK ? "dark" : "light");
    }
    return (is == LIGHT ? 1u << 24 : 0) | (accent ? (uint32_t)strtoul(accent, NULL, 16) & 0xFFFFFF : 0);
}
