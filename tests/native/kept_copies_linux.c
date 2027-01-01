// The key of the kept copies in a keyring that is made up: one that is open, one that asks the user first, and one that is not there.
#include "../../native/linux/kept_copies.c"
#include "bus.inc"

const uint8_t *bloodcast_picture(uint64_t id, size_t *len) { (void)id; *len = 0; return NULL; }
void bloodcast_pictures_unpack(const uint8_t *bytes, size_t len) { (void)bytes, (void)len; }

static struct { bool has, locked, agrees, broken, marked; int asked, made, label; char key[100]; } *there;

static bool is(DBusMessage *call, const char *kind, const char *name) {
    char whose[80];
    snprintf(whose, sizeof whose, "org.freedesktop.Secret.%s", kind);
    return dbus_message_is_method_call(call, whose, name);
}

static DBusMessage *keyring(DBusConnection *bus, DBusMessage *call) {
    const char *item = "/item/1", *none = "/", *prompt = "/prompt/1", *const list[] = { item }, *const *some = list, *way = "/session/1";
    DBusMessageIter all, in, bytes;
    if (is(call, "Service", "OpenSession")) {
        DBusMessage *answer = dbus_message_new_method_return(call);
        const char *nothing = "";
        dbus_message_iter_init_append(answer, &all);
        dbus_message_iter_open_container(&all, DBUS_TYPE_VARIANT, "s", &in);
        dbus_message_iter_append_basic(&in, DBUS_TYPE_STRING, &nothing);
        dbus_message_iter_close_container(&all, &in);
        dbus_message_iter_append_basic(&all, DBUS_TYPE_OBJECT_PATH, &way);
        return answer;
    }
    if (there->broken) return dbus_message_new_error(call, DBUS_ERROR_FAILED, "no");
    if (is(call, "Service", "SearchItems")) {
        there->marked = dbus_message_has_signature(call, "a{ss}");
        return answer_of(call, DBUS_TYPE_ARRAY, DBUS_TYPE_OBJECT_PATH, &some, there->has && !there->locked, DBUS_TYPE_ARRAY, DBUS_TYPE_OBJECT_PATH, &some, there->has && there->locked, DBUS_TYPE_INVALID);
    }
    if (is(call, "Service", "Unlock")) return answer_of(call, DBUS_TYPE_ARRAY, DBUS_TYPE_OBJECT_PATH, &some, !there->locked, DBUS_TYPE_OBJECT_PATH, there->locked ? &prompt : &none, DBUS_TYPE_INVALID);
    if (is(call, "Prompt", "Prompt")) {
        there->asked++;
        dbus_connection_send(bus, dbus_message_new_method_return(call), NULL);
        // Somebody else's comes first.
        for (int i = 0; i < 2; i++) {
            DBusMessage *say = dbus_message_new_signal(i ? prompt : "/prompt/2", "org.freedesktop.Secret.Prompt", "Completed");
            dbus_bool_t no = i ? !there->agrees : there->agrees;
            dbus_message_iter_init_append(say, &all);
            dbus_message_iter_append_basic(&all, DBUS_TYPE_BOOLEAN, &no);
            dbus_message_iter_open_container(&all, DBUS_TYPE_VARIANT, "s", &in);
            dbus_message_iter_append_basic(&in, DBUS_TYPE_STRING, &(const char *){ "" });
            dbus_message_iter_close_container(&all, &in);
            dbus_connection_send(bus, say, NULL);
            dbus_message_unref(say);
        }
        if (there->agrees) there->locked = false;
        return NULL;
    }
    if (is(call, "Collection", "CreateItem")) {
        const char *bits;
        int n;
        if (there->locked || !dbus_message_has_signature(call, "a{sv}(oayays)b")) return dbus_message_new_error(call, DBUS_ERROR_FAILED, "no");
        dbus_message_iter_init(call, &all), dbus_message_iter_next(&all);
        dbus_message_iter_recurse(&all, &in), dbus_message_iter_next(&in), dbus_message_iter_next(&in);
        dbus_message_iter_recurse(&in, &bytes);
        dbus_message_iter_get_fixed_array(&bytes, &bits, &n);
        snprintf(there->key, sizeof there->key, "%.*s", n, bits);
        there->has = true, there->made++;
        return answer_of(call, DBUS_TYPE_OBJECT_PATH, &item, DBUS_TYPE_OBJECT_PATH, &none, DBUS_TYPE_INVALID);
    }
    if (is(call, "Item", "GetSecret") && !there->locked) {
        DBusMessage *answer = dbus_message_new_method_return(call);
        const char *key = there->key, *kind = "text/plain";
        dbus_message_iter_init_append(answer, &all);
        dbus_message_iter_open_container(&all, DBUS_TYPE_STRUCT, NULL, &in);
        dbus_message_iter_append_basic(&in, DBUS_TYPE_OBJECT_PATH, &way);
        for (int i = 0; i < 2; i++) {
            dbus_message_iter_open_container(&in, DBUS_TYPE_ARRAY, "y", &bytes);
            dbus_message_iter_append_fixed_array(&bytes, DBUS_TYPE_BYTE, &key, i ? (int)strlen(key) : 0);
            dbus_message_iter_close_container(&in, &bytes);
        }
        dbus_message_iter_append_basic(&in, DBUS_TYPE_STRING, &kind);
        dbus_message_iter_close_container(&all, &in);
        return answer;
    }
    if (is(call, "Item", "Delete") && !there->locked) {
        there->has = false;
        return answer_of(call, DBUS_TYPE_OBJECT_PATH, &none, DBUS_TYPE_INVALID);
    }
    return dbus_message_new_error(call, DBUS_ERROR_FAILED, "no");
}

int main(void) {
    alarm(50);
    uint8_t key[SEAL_KEY] = {}, again[SEAL_KEY] = {};
    there = shared(sizeof *there);
    expect("kept copies: without a keyring no key is given out", copies_key(key, true) == -1);
    pid_t child = stand_in(SECRETS, keyring);
    expect("kept copies: a keyring without one says so, and none is made only to read", copies_key(key, false) == 0 && there->marked && !there->made);
    expect("kept copies: one is made to write, and is the same the next time", copies_key(key, true) == 1 && there->made == 1 && copies_key(again, true) == 1 && !memcmp(key, again, sizeof key) && there->made == 1 && !there->asked);
    there->locked = true;
    expect("kept copies: one that is locked is not given out when the user refuses, and no other is made", copies_key(again, true) == -1 && there->asked == 1 && there->made == 1);
    there->agrees = true;
    memset(again, 0, sizeof again);
    expect("kept copies: but when the user agrees", copies_key(again, false) == 1 && !memcmp(key, again, sizeof key));
    there->broken = true;
    expect("kept copies: a keyring that fails is not one without a key", copies_key(again, true) == -1);
    there->broken = false;
    strcpy(there->key, "0123");
    expect("kept copies: nor is a part of one a key", copies_key(again, false) == -1);
    memset(there->key, 'x', 64), there->key[64] = 0;
    expect("kept copies: nor are other letters", copies_key(again, false) == -1);
    there->locked = true;
    copies_forget_key();
    expect("kept copies: it is forgotten, also when the keyring has to be opened for that", !there->has && copies_key(again, false) == 0);
    there->locked = true, there->agrees = false;
    expect("kept copies: in a locked keyring none is made without the user", copies_key(again, true) == -1 && there->made == 1);
    gone(child);
    return failed != 0;
}
