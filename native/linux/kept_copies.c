// The key of the kept copies, in the keyring of the desktop: GNOME Keyring, KWallet or another one behind org.freedesktop.secrets.
#include "clipboard.h"
#include "../kept_copies.h"

#define SECRETS "org.freedesktop.secrets"
#define COLLECTION "/org/freedesktop/secrets/aliases/default"
// The user may have to type the keyring's password.
enum { ANSWER_MS = 5000, PATIENCE_S = 120 };

static void wake(void *unused) { (void)unused; bloodcast_wake_loop(); }
static void copies_wake(void) { bloodcast_on_main(wake, NULL); }

static DBusMessage *call_to(const char *path, const char *kind, const char *name) {
    char *whose = bloodcast_format("org.freedesktop.Secret.%s", kind);
    DBusMessage *call = dbus_message_new_method_call(SECRETS, path, whose, name);
    free(whose);
    return call;
}

static DBusMessage *ask(DBusConnection *bus, DBusMessage *call) {
    DBusMessage *answer = call ? dbus_connection_send_with_reply_and_block(bus, call, ANSWER_MS, NULL) : NULL;
    if (call) dbus_message_unref(call);
    return answer;
}

// Lets the keyring ask the user, when it says that it has to. Returns whether the user agreed.
static bool prompted(DBusConnection *bus, const char *prompt) {
    if (!prompt || !strcmp(prompt, "/")) return true;
    dbus_bus_add_match(bus, "type='signal',interface='org.freedesktop.Secret.Prompt',member='Completed'", NULL);
    const char *window = "";
    DBusMessage *call = call_to(prompt, "Prompt", "Prompt");
    if (call) dbus_message_append_args(call, DBUS_TYPE_STRING, &window, DBUS_TYPE_INVALID);
    DBusMessage *answer = ask(bus, call);
    if (!answer) return false;
    dbus_message_unref(answer);
    for (int i = 0; i < PATIENCE_S * 10 && dbus_connection_read_write(bus, 100); i++) {
        for (DBusMessage *m; (m = dbus_connection_pop_message(bus));) {
            dbus_bool_t dismissed = TRUE;
            DBusMessageIter at;
            bool ours = dbus_message_is_signal(m, "org.freedesktop.Secret.Prompt", "Completed") && dbus_message_has_path(m, prompt);
            if (ours && dbus_message_iter_init(m, &at) && dbus_message_iter_get_arg_type(&at) == DBUS_TYPE_BOOLEAN) dbus_message_iter_get_basic(&at, &dismissed);
            dbus_message_unref(m);
            if (ours) return !dismissed;
        }
    }
    return false;
}

static bool unlocked(DBusConnection *bus, const char *path) {
    DBusMessage *call = call_to("/org/freedesktop/secrets", "Service", "Unlock");
    const char *const *all = &path;
    if (call) dbus_message_append_args(call, DBUS_TYPE_ARRAY, DBUS_TYPE_OBJECT_PATH, &all, 1, DBUS_TYPE_INVALID);
    DBusMessage *answer = ask(bus, call);
    if (!answer) return false;
    char **open = NULL;
    int count = 0;
    const char *prompt = NULL;
    bool ok = dbus_message_get_args(answer, NULL, DBUS_TYPE_ARRAY, DBUS_TYPE_OBJECT_PATH, &open, &count, DBUS_TYPE_OBJECT_PATH, &prompt, DBUS_TYPE_INVALID) && prompted(bus, prompt);
    dbus_free_string_array(open);
    dbus_message_unref(answer);
    return ok;
}

static void add_pair(DBusMessageIter *list, const char *name, const char *is) {
    DBusMessageIter pair;
    dbus_message_iter_open_container(list, DBUS_TYPE_DICT_ENTRY, NULL, &pair);
    dbus_message_iter_append_basic(&pair, DBUS_TYPE_STRING, &name);
    dbus_message_iter_append_basic(&pair, DBUS_TYPE_STRING, &is);
    dbus_message_iter_close_container(list, &pair);
}

// By what it is found again.
static void add_marks(DBusMessageIter *to) {
    DBusMessageIter list;
    dbus_message_iter_open_container(to, DBUS_TYPE_ARRAY, "{ss}", &list);
    add_pair(&list, "application", "io.github.chloevpin.bloodcast");
    add_pair(&list, "what", "kept copies");
    dbus_message_iter_close_container(to, &list);
}

// Finds the key. Returns its path, to free, or NULL, and then whether the keyring answered at all.
static char *find(DBusConnection *bus, bool *answered) {
    DBusMessage *call = call_to("/org/freedesktop/secrets", "Service", "SearchItems");
    DBusMessageIter at;
    if (call) dbus_message_iter_init_append(call, &at), add_marks(&at);
    DBusMessage *answer = ask(bus, call);
    char **open = NULL, **shut = NULL, *path = NULL;
    int opens = 0, shuts = 0;
    *answered = answer && dbus_message_get_args(answer, NULL, DBUS_TYPE_ARRAY, DBUS_TYPE_OBJECT_PATH, &open, &opens, DBUS_TYPE_ARRAY, DBUS_TYPE_OBJECT_PATH, &shut, &shuts, DBUS_TYPE_INVALID);
    if (*answered && opens) path = strdup(open[0]);
    else if (*answered && shuts) {
        if (unlocked(bus, shut[0])) path = strdup(shut[0]);
        else *answered = false;
    }
    dbus_free_string_array(open), dbus_free_string_array(shut);
    if (answer) dbus_message_unref(answer);
    return path;
}

// The way to the keyring. What is said goes from one program of this user to another on the same computer, so it is `plain`.
static char *session(DBusConnection *bus) {
    DBusMessage *call = call_to("/org/freedesktop/secrets", "Service", "OpenSession");
    const char *how = "plain", *nothing = "";
    if (call) {
        DBusMessageIter at, value;
        dbus_message_iter_init_append(call, &at);
        dbus_message_iter_append_basic(&at, DBUS_TYPE_STRING, &how);
        dbus_message_iter_open_container(&at, DBUS_TYPE_VARIANT, "s", &value);
        dbus_message_iter_append_basic(&value, DBUS_TYPE_STRING, &nothing);
        dbus_message_iter_close_container(&at, &value);
    }
    DBusMessage *answer = ask(bus, call);
    char *path = NULL;
    DBusMessageIter at;
    if (answer && dbus_message_iter_init(answer, &at) && dbus_message_iter_next(&at) && dbus_message_iter_get_arg_type(&at) == DBUS_TYPE_OBJECT_PATH) {
        const char *is;
        dbus_message_iter_get_basic(&at, &is);
        path = strdup(is);
    }
    if (answer) dbus_message_unref(answer);
    return path;
}

// The key is kept as 64 digits, since not every keyring takes bytes that are no text.
static bool read_key(DBusConnection *bus, const char *item, const char *through, uint8_t key[SEAL_KEY]) {
    DBusMessage *call = call_to(item, "Item", "GetSecret");
    if (call) dbus_message_append_args(call, DBUS_TYPE_OBJECT_PATH, &through, DBUS_TYPE_INVALID);
    DBusMessage *answer = ask(bus, call);
    DBusMessageIter at, parts, bytes;
    bool ok = answer && dbus_message_iter_init(answer, &at) && dbus_message_iter_get_arg_type(&at) == DBUS_TYPE_STRUCT;
    if (ok) {
        dbus_message_iter_recurse(&at, &parts);
        ok = dbus_message_iter_next(&parts) && dbus_message_iter_next(&parts) && dbus_message_iter_get_arg_type(&parts) == DBUS_TYPE_ARRAY && dbus_message_iter_get_element_type(&parts) == DBUS_TYPE_BYTE;
    }
    if (ok) {
        const char *digits = NULL;
        int count = 0;
        dbus_message_iter_recurse(&parts, &bytes);
        dbus_message_iter_get_fixed_array(&bytes, &digits, &count);
        ok = digits && count == 2 * SEAL_KEY;
        for (int i = 0; ok && i < SEAL_KEY; i++) {
            char two[3] = { digits[2 * i], digits[2 * i + 1] }, *end;
            key[i] = (uint8_t)strtoul(two, &end, 16);
            ok = end == two + 2;
        }
    }
    if (answer) dbus_message_unref(answer);
    return ok;
}

static bool write_key(DBusConnection *bus, const char *through, const uint8_t key[SEAL_KEY]) {
    char digits[2 * SEAL_KEY + 1];
    for (int i = 0; i < SEAL_KEY; i++) snprintf(digits + 2 * i, 3, "%02x", key[i]);
    const char *names[] = { "org.freedesktop.Secret.Item.Label", "org.freedesktop.Secret.Item.Attributes" }, *label = "Bloodcast, kept copies", *kind = "text/plain", *said = digits;
    DBusMessage *call = unlocked(bus, COLLECTION) ? call_to(COLLECTION, "Collection", "CreateItem") : NULL;
    if (!call) return false;
    DBusMessageIter at, list, pair, value, secret, bytes;
    dbus_message_iter_init_append(call, &at);
    dbus_message_iter_open_container(&at, DBUS_TYPE_ARRAY, "{sv}", &list);
    for (int i = 0; i < 2; i++) {
        dbus_message_iter_open_container(&list, DBUS_TYPE_DICT_ENTRY, NULL, &pair);
        dbus_message_iter_append_basic(&pair, DBUS_TYPE_STRING, &names[i]);
        dbus_message_iter_open_container(&pair, DBUS_TYPE_VARIANT, i ? "a{ss}" : "s", &value);
        if (i) add_marks(&value);
        else dbus_message_iter_append_basic(&value, DBUS_TYPE_STRING, &label);
        dbus_message_iter_close_container(&pair, &value);
        dbus_message_iter_close_container(&list, &pair);
    }
    dbus_message_iter_close_container(&at, &list);
    const char *none = "";
    dbus_bool_t replace = TRUE;
    dbus_message_iter_open_container(&at, DBUS_TYPE_STRUCT, NULL, &secret);
    dbus_message_iter_append_basic(&secret, DBUS_TYPE_OBJECT_PATH, &through);
    dbus_message_iter_open_container(&secret, DBUS_TYPE_ARRAY, "y", &bytes);
    dbus_message_iter_append_fixed_array(&bytes, DBUS_TYPE_BYTE, &none, 0);
    dbus_message_iter_close_container(&secret, &bytes);
    dbus_message_iter_open_container(&secret, DBUS_TYPE_ARRAY, "y", &bytes);
    dbus_message_iter_append_fixed_array(&bytes, DBUS_TYPE_BYTE, &said, 2 * SEAL_KEY);
    dbus_message_iter_close_container(&secret, &bytes);
    dbus_message_iter_append_basic(&secret, DBUS_TYPE_STRING, &kind);
    dbus_message_iter_close_container(&at, &secret);
    dbus_message_iter_append_basic(&at, DBUS_TYPE_BOOLEAN, &replace);
    DBusMessage *answer = ask(bus, call);
    const char *item, *prompt;
    bool ok = answer && dbus_message_get_args(answer, NULL, DBUS_TYPE_OBJECT_PATH, &item, DBUS_TYPE_OBJECT_PATH, &prompt, DBUS_TYPE_INVALID) && prompted(bus, prompt);
    if (answer) dbus_message_unref(answer);
    return ok;
}

// The loop listens to Bloodcast's own connection, so this thread has another one.
static DBusConnection *to_keyring(void) {
    DBusConnection *bus = dbus_bus_get_private(DBUS_BUS_SESSION, NULL);
    if (bus) dbus_connection_set_exit_on_disconnect(bus, FALSE);
    return bus;
}

static int copies_key(uint8_t key[SEAL_KEY], bool make) {
    DBusConnection *bus = to_keyring();
    if (!bus) return -1;
    bool answered = false;
    char *through = session(bus), *item = through ? find(bus, &answered) : NULL;
    int how = -1;
    if (item) how = read_key(bus, item, through, key) ? 1 : -1;
    else if (answered && !make) how = 0;
    else if (answered && getentropy(key, SEAL_KEY) == 0) how = write_key(bus, through, key) ? 1 : -1;
    free(item), free(through);
    dbus_connection_close(bus);
    dbus_connection_unref(bus);
    return how;
}

static void copies_forget_key(void) {
    DBusConnection *bus = to_keyring();
    if (!bus) return;
    bool answered;
    char *item = find(bus, &answered);
    DBusMessage *answer = item ? ask(bus, call_to(item, "Item", "Delete")) : NULL;
    if (answer) dbus_message_unref(answer);
    free(item);
    dbus_connection_close(bus);
    dbus_connection_unref(bus);
}

// Keeps `text`, and the pictures and looks with the numbers in `ids`, which has a space before and after each.
uint64_t bloodcast_copies_keep(const uint8_t *path, size_t path_len, const uint8_t *text, size_t len, const uint8_t *ids, size_t ids_len) {
    Text packed = {};
    char *all = bloodcast_text_of(ids, ids_len), *rest = all;
    for (char *one; (one = strsep(&rest, " "));) {
        size_t size;
        const uint8_t *bytes = *one ? bloodcast_picture(strtoull(one, NULL, 10), &size) : NULL;
        if (!bytes) continue;
        uint64_t n = size;
        bloodcast_add_bytes(&packed, &n, sizeof n);
        bloodcast_add_bytes(&packed, bytes, size);
    }
    free(all);
    uint64_t begun = copies_keep(path, path_len, text, len, (const uint8_t *)packed.data, packed.len);
    free(packed.data);
    return begun;
}

// Writes the text that was read and takes the pictures over. When it does not fit it only returns the length.
uint64_t bloodcast_copies_opened(uint8_t *out, size_t cap) {
    size_t len, more;
    const uint8_t *packed, *text = copies_opened(&len, &packed, &more);
    if (!text || len > cap) return text ? len : 0;
    memcpy(out, text, len);
    bloodcast_pictures_unpack(packed, more);
    copies_let_go();
    return len;
}
