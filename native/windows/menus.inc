// The menus of other apps. Part of windows.c.

// --- The menus of the app in front. Most programs leave them to Windows, where they can be read without opening them. Others draw them
// themselves and tell of them through UI Automation, where what is in a menu is often only there while it is open.

#define MOST_ITEMS 6000
#define DEEPEST 8
// Milliseconds: for all of it, for one answer, and until the palette says that it takes a while.
#define LONGEST 8000
#define ONE_ANSWER 2000
#define SLOW 400

// An item is a place in a menu of Windows, or an element of UI Automation.
typedef struct { HMENU menu; UINT id; int at, above; wchar_t *title; IUIAutomationElement *element; } Item;
typedef struct { uint64_t number; HWND window; ULONGLONG until; size_t count; Text said; bool silent; } Reading;

static _Atomic uint64_t g_menus_asked;
static Item *g_items;
static size_t g_item_count;
static HWND g_menus_of;
static Text g_menus_told;
// When the reading began, or 0 once something was said of it.
static ULONGLONG g_menus_since;

static void free_item(Item *i) { free(i->title); if (i->element) IUIAutomationElement_Release(i->element); }

static bool goes_on(const Reading *r) { return g_menus_asked == r->number && r->count < MOST_ITEMS && GetTickCount64() < r->until; }

static void say_menus(Reading *r, const char *state) {
    AcquireSRWLockExclusive(&g_lock);
    bool newest = g_menus_asked == r->number;
    if (newest) {
        add(&g_menus_told, "%s\n%s", state, r->said.data ? r->said.data : "");
        g_menus_since = 0;
    }
    ReleaseSRWLockExclusive(&g_lock);
    free(r->said.data);
    r->said = (Text){};
    if (newest) wake();
}

typedef struct { unsigned ch, mods; } Keys;

static bool is_word(const wchar_t *text, size_t n, const wchar_t *word) { return wcslen(word) == n && !_wcsnicmp(text, word, n); }

// A shortcut as menus.blood takes it: what macOS has for a key without a letter, and Shift 1, Alt 2, Win 4, no Ctrl 8.
static Keys keys_in(const wchar_t *text) {
    static const struct { const wchar_t *name; unsigned ch; } k[] = {
        {L"Space", 32}, {L"Tab", 9}, {L"Enter", 13}, {L"Return", 13}, {L"Esc", 27}, {L"Escape", 27}, {L"Plus", L'+'}, {L"Minus", L'-'}, {L"Backspace", 8}, {L"Bksp", 8}, {L"Del", 0x7F}, {L"Delete", 0x7F},
        {L"Up", 0xF700}, {L"Down", 0xF701}, {L"Left", 0xF702}, {L"Right", 0xF703}, {L"Up Arrow", 0xF700}, {L"Down Arrow", 0xF701}, {L"Left Arrow", 0xF702}, {L"Right Arrow", 0xF703},
        {L"Home", 0xF729}, {L"End", 0xF72B}, {L"PgUp", 0xF72C}, {L"Page Up", 0xF72C}, {L"PgDn", 0xF72D}, {L"PgDown", 0xF72D}, {L"Page Down", 0xF72D},
    };
    Keys out = {0, 8};
    while (*text) {
        while (*text == L' ') text++;
        // The plus can be the key itself.
        size_t n = *text ? 1 + wcscspn(text + 1, L"+") : 0, whole = n;
        while (n && text[n - 1] == L' ') n--;
        if (!text[whole]) {
            if (n == 1) out.ch = towupper(text[0]);
            else if (n < 4 && (text[0] == L'F' || text[0] == L'f') && iswdigit(text[1])) { int f = _wtoi(text + 1); if (f > 0 && f < 25) out.ch = 0xF703 + (unsigned)f; }
            else for (size_t i = 0; i < sizeof k / sizeof *k; i++) if (is_word(text, n, k[i].name)) out.ch = k[i].ch;
            return out.ch ? out : (Keys){};
        }
        if (is_word(text, n, L"Ctrl") || is_word(text, n, L"Control") || is_word(text, n, L"Strg")) out.mods &= ~8u;
        else if (is_word(text, n, L"Shift") || is_word(text, n, L"Umschalt") || is_word(text, n, L"Maj")) out.mods |= 1;
        else if (is_word(text, n, L"Alt")) out.mods |= 2;
        else if (is_word(text, n, L"Win") || is_word(text, n, L"Windows")) out.mods |= 4;
        else return (Keys){};
        text += whole + 1;
    }
    return (Keys){};
}

static void add_item(Reading *r, Item item, const wchar_t *path, const wchar_t *keys, bool on) {
    AcquireSRWLockExclusive(&g_lock);
    bool newest = g_menus_asked == r->number;
    Item *more = newest ? realloc(g_items, (g_item_count + 1) * sizeof *more) : NULL;
    if (more) { g_items = more; g_items[g_item_count++] = item; }
    ReleaseSRWLockExclusive(&g_lock);
    if (!more) { free_item(&item); return; }
    Keys k = keys_in(keys);
    char *where = line_of(path), *title = line_of(item.title);
    add(&r->said, "%llu\t%s\t%s\t%u\t0\t0\t%u\t%d\n", (unsigned long long)(r->number * MOST_ITEMS + r->count++), where ? where : "", title ? title : "", k.ch, k.mods, on);
    free(where);
    free(title);
}

static wchar_t *inside(const wchar_t *path, const wchar_t *title) {
    size_t n = wcslen(path) + wcslen(title) + 4;
    wchar_t *out = calloc(n, sizeof *out);
    if (!out) abort();
    wcscat(wcscat(wcscpy(out, path), *path ? L" \u203a " : L""), title);
    return out;
}

// What an item is called, for the caller to free, without the signs for its letter. `keys` gets what is written at the right.
static wchar_t *title_of(HMENU menu, int at, wchar_t *keys, size_t cap) {
    wchar_t text[512] = L"", *to = text;
    *keys = 0;
    MENUITEMINFOW is = {.cbSize = sizeof is, .fMask = MIIM_STRING, .dwTypeData = text, .cch = 511};
    if (!GetMenuItemInfoW(menu, (UINT)at, TRUE, &is)) return NULL;
    wchar_t *tab = wcschr(text, L'\t');
    if (tab) { *tab = 0; wcsncpy(keys, tab + 1, cap - 1); keys[cap - 1] = 0; }
    for (const wchar_t *from = text; *from; from++) {
        if (*from == L'&' && from[1]) from++;
        *to++ = *from;
    }
    *to = 0;
    while (to > text && to[-1] == L' ') *--to = 0;
    return *text ? _wcsdup(text) : NULL;
}

// Programs set the ticks and the grey of a menu when it is about to open.
static bool prepare(HWND w, HMENU menu, int at) {
    DWORD_PTR none;
    return SendMessageTimeoutW(w, WM_INITMENUPOPUP, (WPARAM)menu, MAKELPARAM(at, FALSE), SMTO_ABORTIFHUNG, ONE_ANSWER, &none) || GetLastError() != ERROR_TIMEOUT;
}
static void settle(HWND w, HMENU menu) { PostMessageW(w, WM_UNINITMENUPOPUP, (WPARAM)menu, 0); }

static void read_menu(Reading *r, HMENU menu, int above, const wchar_t *path, int deep) {
    if (deep && !prepare(r->window, menu, above)) { r->silent = true; return; }
    int n = GetMenuItemCount(menu);
    for (int i = 0; i < n && !r->silent && goes_on(r); i++) {
        wchar_t keys[64];
        MENUITEMINFOW is = {.cbSize = sizeof is, .fMask = MIIM_FTYPE | MIIM_ID | MIIM_STATE | MIIM_SUBMENU};
        wchar_t *title = GetMenuItemInfoW(menu, (UINT)i, TRUE, &is) && !(is.fType & MFT_SEPARATOR) ? title_of(menu, i, keys, 64) : NULL;
        if (!title) continue;
        if (is.hSubMenu) {
            wchar_t *in = inside(path, title);
            if (deep < DEEPEST) read_menu(r, is.hSubMenu, i, in, deep + 1);
            free(in);
            free(title);
            if (!deep && !r->silent && goes_on(r)) say_menus(r, "more");
        } else add_item(r, (Item){menu, is.wID, i, above, title, NULL}, *path ? path : title, keys, is.fState & MFS_CHECKED);
    }
    if (deep) settle(r->window, menu);
}

static IUnknown *pattern_of(IUIAutomationElement *e, PATTERNID which, const IID *as) {
    IUnknown *out = NULL;
    return SUCCEEDED(IUIAutomationElement_GetCurrentPatternAs(e, which, as, (void **)&out)) ? out : NULL;
}

static void read_elements(Reading *r, IUIAutomationElement *parent, IUIAutomationCondition *every, const wchar_t *path, int deep) {
    IUIAutomationElementArray *all = NULL;
    int n = 0;
    if (FAILED(IUIAutomationElement_FindAll(parent, TreeScope_Children, every, &all)) || !all) return;
    IUIAutomationElementArray_get_Length(all, &n);
    for (int i = 0; i < n && goes_on(r); i++) {
        IUIAutomationElement *e = NULL;
        CONTROLTYPEID type = 0;
        if (FAILED(IUIAutomationElementArray_GetElement(all, i, &e)) || !e) continue;
        IUIAutomationElement_get_CurrentControlType(e, &type);
        if (type == UIA_MenuItemControlTypeId) {
            BSTR title = NULL, keys = NULL;
            enum ToggleState on = ToggleState_Off;
            IUIAutomationElement_get_CurrentName(e, &title);
            IUIAutomationElement_get_CurrentAcceleratorKey(e, &keys);
            IUIAutomationTogglePattern *toggle = (void *)pattern_of(e, UIA_TogglePatternId, &IID_IUIAutomationTogglePattern);
            if (toggle) { IUIAutomationTogglePattern_get_CurrentToggleState(toggle, &on); IUIAutomationTogglePattern_Release(toggle); }
            if (title && *title) {
                size_t before = r->count;
                wchar_t *in = deep ? inside(path, title) : _wcsdup(title);
                if (deep < DEEPEST) read_elements(r, e, every, in, deep + 1);
                free(in);
                if (r->count == before) {
                    IUIAutomationElement_AddRef(e);
                    add_item(r, (Item){.title = _wcsdup(title), .element = e}, path, keys ? keys : L"", on == ToggleState_On);
                }
            }
            SysFreeString(title);
            SysFreeString(keys);
        } else if (deep < DEEPEST) read_elements(r, e, every, path, deep + 1);
        IUIAutomationElement_Release(e);
    }
    IUIAutomationElementArray_Release(all);
}

// Reads the menu bar that the program draws itself. The one of Windows, with Move and Close, is no menu of the program.
static void read_drawn(Reading *r) {
    IUIAutomation2 *ui = NULL;
    if (FAILED(CoCreateInstance(&CLSID_CUIAutomation8, NULL, CLSCTX_INPROC_SERVER, &IID_IUIAutomation2, (void **)&ui))) return;
    IUIAutomation2_put_ConnectionTimeout(ui, ONE_ANSWER);
    IUIAutomation2_put_TransactionTimeout(ui, ONE_ANSWER);
    IUIAutomationElement *top = NULL, *bar = NULL;
    IUIAutomationCondition *is = NULL, *system = NULL, *other = NULL, *both = NULL, *every = NULL;
    VARIANT type = {.vt = VT_I4, .lVal = UIA_MenuBarControlTypeId}, name = {.vt = VT_BSTR, .bstrVal = SysAllocString(L"SystemMenuBar")};
    HRESULT how = IUIAutomation2_ElementFromHandle(ui, r->window, &top);
    if (SUCCEEDED(how) && SUCCEEDED(IUIAutomation2_CreatePropertyCondition(ui, UIA_ControlTypePropertyId, type, &is))
        && SUCCEEDED(IUIAutomation2_CreatePropertyCondition(ui, UIA_AutomationIdPropertyId, name, &system)) && SUCCEEDED(IUIAutomation2_CreateNotCondition(ui, system, &other))
        && SUCCEEDED(IUIAutomation2_CreateAndCondition(ui, is, other, &both)) && SUCCEEDED(IUIAutomation2_CreateTrueCondition(ui, &every))) {
        how = IUIAutomationElement_FindFirst(top, TreeScope_Descendants, both, &bar);
        if (bar) {
            // What is in the bar itself is listed below the name of the app.
            wchar_t *file = file_of(owner_of(r->window)), *app = NULL;
            char *called = name_of(file, NULL);
            app = bc_wide(called, called ? strlen(called) : 0);
            read_elements(r, bar, every, app ? app : L"", 0);
            free(app);
            free(called);
            free(file);
        }
    }
    r->silent = how == (HRESULT)UIA_E_TIMEOUT;
    VariantClear(&name);
    IUnknown *const held[] = {(IUnknown *)bar, (IUnknown *)top, (IUnknown *)both, (IUnknown *)other, (IUnknown *)system, (IUnknown *)is, (IUnknown *)every, (IUnknown *)ui};
    for (size_t i = 0; i < sizeof held / sizeof *held; i++) if (held[i]) IUnknown_Release(held[i]);
}

static HMENU menu_of(HWND *window) {
    HMENU menu = GetMenu(*window);
    HWND over = menu ? NULL : GetAncestor(*window, GA_ROOTOWNER);
    if (over && (menu = GetMenu(over))) *window = over;
    return menu;
}

static DWORD WINAPI read_menus(void *data) {
    Reading *r = data;
    HMENU menu = menu_of(&r->window);
    AcquireSRWLockExclusive(&g_lock);
    if (g_menus_asked == r->number) g_menus_of = r->window;
    ReleaseSRWLockExclusive(&g_lock);
    if (!heard(r->window)) r->silent = true;
    else if (menu && GetMenuItemCount(menu) > 0) read_menu(r, menu, 0, L"", 0);
    else read_drawn(r);
    say_menus(r, r->silent ? "silent" : "done");
    free(r);
    return 0;
}

void bloodcast_menus_drop(void) {
    g_menus_asked++;
    AcquireSRWLockExclusive(&g_lock);
    Item *items = g_items;
    size_t n = g_item_count;
    g_items = NULL;
    g_item_count = 0;
    g_menus_since = 0;
    free(g_menus_told.data);
    g_menus_told = (Text){};
    ReleaseSRWLockExclusive(&g_lock);
    for (size_t i = 0; i < n; i++) free_item(&items[i]);
    free(items);
}

// Starts reading the menus of the app that the palette was opened over. Returns 1, or 0 when there is none. Windows needs no permission.
uint64_t bloodcast_menus_read(void) {
    static CO_MTA_USAGE_COOKIE all;
    // What UI Automation gives is used by more than one thread.
    if (!all) CoIncrementMTAUsage(&all);
    bloodcast_menus_drop();
    HWND w = front_window(bloodcast_target());
    Reading *r = w ? calloc(1, sizeof *r) : NULL;
    if (!r) return 0;
    *r = (Reading){.number = g_menus_asked, .window = w, .until = GetTickCount64() + LONGEST};
    AcquireSRWLockExclusive(&g_lock);
    g_menus_since = GetTickCount64();
    ReleaseSRWLockExclusive(&g_lock);
    if (beside(read_menus, r)) return 1;
    free(r);
    return 0;
}

// Writes what was read since the last time, once: lines of a state, `more`, `slow`, `done` or `silent`, and of items with a number, the menus
// it is in, its title, its key as a character, two zeros, the keys held with it, and whether it has a tick.
uint64_t bloodcast_menus_found(uint8_t *out, size_t cap) {
    AcquireSRWLockExclusive(&g_lock);
    if (g_menus_since && GetTickCount64() - g_menus_since > SLOW) { add(&g_menus_told, "slow\n"); g_menus_since = 0; }
    uint64_t n = g_menus_told.len ? bc_give(g_menus_told.data, g_menus_told.len, out, cap) : 0;
    if (n && n <= cap) { free(g_menus_told.data); g_menus_told = (Text){}; }
    ReleaseSRWLockExclusive(&g_lock);
    return n;
}

typedef struct { Item item; HWND window, palette; char *sorry; } Choice;

static bool choose_listed(HWND w, const Item *i) {
    wchar_t keys[64];
    HMENU bar = GetMenu(w);
    MENUITEMINFOW is = {.cbSize = sizeof is, .fMask = MIIM_ID | MIIM_STATE};
    MENUINFO how = {.cbSize = sizeof how, .fMask = MIM_STYLE};
    if (!IsMenu(i->menu)) return false;
    bool opens = i->menu != bar;
    if (opens && !prepare(w, i->menu, i->above)) return false;
    // It may have moved since, or be another one now.
    int at = -1, n = GetMenuItemCount(i->menu);
    for (int k = 0; k < n && at < 0; k++) {
        int j = (i->at + k) % n;
        wchar_t *title = GetMenuItemInfoW(i->menu, (UINT)j, TRUE, &is) && is.wID == i->id ? title_of(i->menu, j, keys, 64) : NULL;
        if (title && !wcscmp(title, i->title)) at = j;
        free(title);
    }
    bool ok = at >= 0 && !(is.fState & MFS_DISABLED);
    if (ok) {
        bool by_place = bar && GetMenuInfo(bar, &how) && how.dwStyle & MNS_NOTIFYBYPOS;
        ok = by_place ? PostMessageW(w, WM_MENUCOMMAND, (WPARAM)at, (LPARAM)i->menu) : PostMessageW(w, WM_COMMAND, MAKEWPARAM(i->id, 0), 0);
    }
    if (opens) settle(w, i->menu);
    return ok;
}

static bool choose_drawn(IUIAutomationElement *e) {
    BOOL on = FALSE;
    if (FAILED(IUIAutomationElement_get_CurrentIsEnabled(e, &on)) || !on) return false;
    HRESULT how = E_FAIL;
    // One that holds others opens, for the user to go on in it.
    IUIAutomationExpandCollapsePattern *opens = (void *)pattern_of(e, UIA_ExpandCollapsePatternId, &IID_IUIAutomationExpandCollapsePattern);
    enum ExpandCollapseState state = ExpandCollapseState_LeafNode;
    if (opens) {
        IUIAutomationExpandCollapsePattern_get_CurrentExpandCollapseState(opens, &state);
        if (state != ExpandCollapseState_LeafNode) how = IUIAutomationExpandCollapsePattern_Expand(opens);
        IUIAutomationExpandCollapsePattern_Release(opens);
    }
    IUIAutomationInvokePattern *does = FAILED(how) ? (void *)pattern_of(e, UIA_InvokePatternId, &IID_IUIAutomationInvokePattern) : NULL;
    if (does) { how = IUIAutomationInvokePattern_Invoke(does); IUIAutomationInvokePattern_Release(does); }
    IUIAutomationTogglePattern *turns = FAILED(how) ? (void *)pattern_of(e, UIA_TogglePatternId, &IID_IUIAutomationTogglePattern) : NULL;
    if (turns) { how = IUIAutomationTogglePattern_Toggle(turns); IUIAutomationTogglePattern_Release(turns); }
    // It may be showing a question, and answer only after that.
    return SUCCEEDED(how) || how == (HRESULT)UIA_E_TIMEOUT;
}

static DWORD WINAPI choose(void *data) {
    Choice *c = data;
    wait_hidden(c->palette);
    bool ok = IsWindow(c->window);
    if (ok) {
        to_front(c->window);
        ok = c->item.element ? choose_drawn(c->item.element) : choose_listed(c->window, &c->item);
    }
    if (ok) free(c->sorry); else tell_later(c->sorry);
    free_item(&c->item);
    free(c);
    return 0;
}

// Chooses an item once the palette is out of the way, and says `sorry` when that does not work. Returns 1, or 0 when it is not known any more.
uint64_t bloodcast_menus_choose(uint64_t id, const uint8_t *sorry, size_t len) {
    Choice *c = calloc(1, sizeof *c);
    if (!c) abort();
    AcquireSRWLockShared(&g_lock);
    bool known = id / MOST_ITEMS == g_menus_asked && id % MOST_ITEMS < g_item_count;
    if (known) {
        c->item = g_items[id % MOST_ITEMS];
        c->item.title = _wcsdup(c->item.title);
        if (c->item.element) IUIAutomationElement_AddRef(c->item.element);
        c->window = g_menus_of;
    }
    ReleaseSRWLockShared(&g_lock);
    if (known) {
        c->palette = bc_palette();
        c->sorry = calloc(1, len + 1);
        if (c->sorry) memcpy(c->sorry, sorry, len);
        if (beside(choose, c)) return 1;
        free(c->sorry);
        free_item(&c->item);
    }
    free(c);
    return 0;
}
