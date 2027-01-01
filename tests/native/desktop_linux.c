// Reads made-up desktop files the way windows, the launcher and the default apps do. Nothing is started.
#include "../../native/linux/launch.c"
#include <assert.h>

static char home[1024];
static int bad;
const char *bloodcast_home(void) { return home; }
const char *bloodcast_data_home(void) { return home; }
const char *bloodcast_config_home(void) { return home; }

static void lay(const char *name, const char *text) {
    char path[2048];
    snprintf(path, sizeof path, "%s/%s", home, name);
    for (char *c = path + strlen(home) + 1; (c = strchr(c, '/')); *c++ = '/') *c = 0, mkdir(path, 0755);
    FILE *f = fopen(path, "w");
    assert(f && fputs(text, f) >= 0 && fclose(f) == 0);
}

static void is(const char *what, const char *got, const char *wanted) {
    bool same = got && !strcmp(got, wanted);
    printf("%s desktop: %s\n", same ? "ok  " : "FAIL", what);
    if (!same) printf("     got <%s>, wanted <%s>\n", got ?: "nothing", wanted);
    bad |= !same;
}

// What an Exec line as it stands in the file starts, its words between bars.
uint64_t bloodcast_file_facts(const uint8_t *bytes, size_t len, uint8_t *out, size_t cap);
static void starts(const char *exec, const char *what, const char *wanted) {
    char *text = bloodcast_format("[Desktop Entry]\nName=Draw\nIcon=draw\nExec=%s\n", exec), *line = bloodcast_entry(text, "Desktop Entry", "Exec", false);
    Words words = {};
    Text all = {};
    take_apart(&words, line, what, text, "/a/draw.desktop");
    for (size_t i = 0; i < words.n; i++) {
        if (i) bloodcast_add(&all, "|");
        bloodcast_add(&all, words.words[i]);
    }
    is(exec, all.data, wanted);
    free_words(&words);
    free(all.data), free(line), free(text);
}

// The name in the user's language, and what a file of a made-up kind is called. Each in a process of its own, as the language is read once.
static void called(const char *language, const char *lang, const char *text, const char *wanted) {
    fflush(stdout);
    pid_t pid = fork();
    if (!pid) {
        setenv("LANGUAGE", language, 1), setenv("LANG", lang, 1);
        unsetenv("LC_ALL"), unsetenv("LC_MESSAGES");
        char *what = bloodcast_format("LANGUAGE=%s LANG=%s", language, lang);
        is(what, bloodcast_entry(text, "Desktop Entry", "Name", true), wanted);
        char facts[4096] = "", *path = bloodcast_format("%s/a.made-up", home);
        size_t n = bloodcast_file_facts((const uint8_t *)path, strlen(path), (uint8_t *)facts, sizeof facts - 1);
        assert(n < sizeof facts);
        char *kind = strstr(facts, "Kind\t");
        if (kind) kind += 5, kind[strcspn(kind, "\n")] = 0;
        is("  and the kind of a file", kind, wanted);
        fflush(stdout);
        _exit(bad);
    }
    int how = 1;
    waitpid(pid, &how, 0);
    bad |= how != 0;
}

static void app_of(const char *window, const char *wanted) {
    const char *path = bloodcast_app_of(window);
    is(window, path ? path + strlen(home) + sizeof "/applications/" - 1 : NULL, wanted);
}

int main(int count, char **args) {
    assert(count == 2 && snprintf(home, sizeof home, "%s", args[1]) < (int)sizeof home);
    starts("draw --new %U", NULL, "draw|--new");
    starts("draw %f", "/a/b c.txt", "draw|/a/b c.txt");
    starts("draw %u", "/a/b c.txt", "draw|file:///a/b%20c.txt");
    starts("draw", "/a/b.txt", "draw|/a/b.txt");
    starts("draw --open=%f 100%% %i %c %k", NULL, "draw|--open=|100%|--icon|draw|Draw|/a/draw.desktop");
    starts("\"/opt/Some App/draw\" \"a \\\\\"b\\\\\" \\\\$c \\\\\\\\d\" \"\"", NULL, "/opt/Some App/draw|a \"b\" $c \\d|");
    starts("sh -c 'draw \"$HOME/a b\" && echo \\\\\\\\' %f", NULL, "sh|-c|draw \"$HOME/a b\" && echo \\\\");
    starts("env WINEPREFIX=\"/home/ann/.wine\" wine C:\\\\\\\\ProgramData\\\\\\\\Start\\\\ Menu\\\\\\\\Draw.lnk", NULL, "env|WINEPREFIX=/home/ann/.wine|wine|C:\\ProgramData\\Start Menu\\Draw.lnk");

    lay("a.made-up", "");
    lay("mime/globs2", "50:image/x-made-up:*.made-up\n");
    lay("mime/image/x-made-up.xml", "<comment>Files</comment><comment xml:lang=\"de\">Dateien</comment><comment xml:lang=\"sr\">Датотеке</comment><comment xml:lang=\"sr@latin\">Datoteke</comment>"
        "<comment xml:lang=\"ca\">Fitxers</comment><comment xml:lang=\"ca@valencia\">Arxius</comment>");
    const char *both = "[Desktop Entry]\nName=Files\nName[de]=Dateien\nName[sr]=Датотеке\nName[sr@latin]=Datoteke\nName[ca]=Fitxers\nName[ca@valencia]=Arxius\nName[fr]=\n";
    called("", "sr_RS.UTF-8@latin", both, "Datoteke");
    called("", "sr_RS@latin", both, "Datoteke");
    called("", "sr_RS.UTF-8", both, "Датотеке");
    called("", "ca_ES.UTF-8@valencia", both, "Arxius");
    called("", "ca_ES.UTF-8@", both, "Fitxers");
    called("", "ca_ES.UTF-8@euro", both, "Fitxers");
    called("sr@latin:sr:en", "de_DE.UTF-8", both, "Datoteke");
    called("en_US:en:de", "de_DE.UTF-8", both, "Files");
    called("en", "de_DE.UTF-8", both, "Files");
    called("de", "C", both, "Files");
    called("", "fr_FR.UTF-8", both, "Files");

    lay("applications/org.telegram.desktop.desktop", "[Desktop Entry]\nType=Application\nName=Telegram\nExec=Telegram -- %u\n");
    lay("applications/Suite 2.0/draw.desktop", "[Desktop Entry]\nType=Application\nName=Draw\nExec=\"/opt/Suite 2.0/suite draw\" %U\n");
    lay("applications/wine/Programs/Maker/Suite/Tools/paint.desktop", "[Desktop Entry]\nType=Application\nName=Paint\nExec=env A=\"b c\" paint\n");
    lay("applications/one.desktop", "[Desktop Entry]\nType=Application\nName=One\nExec=one\nMimeType=image/x-made-up;\n");
    lay("applications/two.desktop", "[Desktop Entry]\nType=Application\nName=Two\nExec=two\nMimeType=image/x-made-up;\n");
    lay("applications/mimeinfo.cache", "[MIME Cache]\nimage/x-made-up=one.desktop;two.desktop;\n");
    lay("applications/made-mimeapps.list", "[Default Applications]\nimage/x-made-up=gone.desktop;two.desktop\n");
    char loop[2048];
    snprintf(loop, sizeof loop, "%s/applications/loop", home);
    assert(!symlink(".", loop));
    app_of("org.telegram.desktop", "org.telegram.desktop.desktop");
    app_of("suite draw", "Suite 2.0/draw.desktop");
    app_of("paint", "wine/Programs/Maker/Suite/Tools/paint.desktop");
    setenv("XDG_CURRENT_DESKTOP", "Made", 1);
    char *apps[4];
    size_t n = bloodcast_apps_for("image/x-made-up", apps, 4);
    is("the usual app of the desktop", n == 2 ? strrchr(apps[0], '/') + 1 : NULL, "two.desktop");

    // A letter from the web can be called so, and would start what it likes.
    lay("Downloads/Invoice.desktop", "[Desktop Entry]\nType=Application\nName=Invoice\nExec=draw\n");
    char *letter = bloodcast_format("%s/Downloads/Invoice.desktop", home), *app = bloodcast_format("%s/applications/one.desktop", home), *around = bloodcast_format("%s/applications/../Downloads/Invoice.desktop", home);
    if (getuid()) is("a downloaded one starts nothing", is_trusted(letter) || is_trusted(around) ? "starts" : "text", "text");
    is("an installed one does", is_trusted(app) ? "starts" : "text", "starts");
    assert(!chmod(letter, 0755));
    is("and one that was marked as a program", is_trusted(letter) ? "starts" : "text", "starts");
    free(letter), free(app), free(around);
    return bad;
}
