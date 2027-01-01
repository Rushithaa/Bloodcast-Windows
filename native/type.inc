// The letters of Bloodcast, for each thing that words are for. This is the only place that says what they look like.
// type.blood has the same list, in the same order.
enum { TYPE_TEXT, TYPE_NOTE, TYPE_TITLE, TYPE_LABEL, TYPE_LARGE, TYPE_KEY, TYPE_NAME, TYPES };

typedef struct {
    // One of Blood's four: 0 regular, 1 medium, 2 semibold, 3 bold.
    int weight;
    // Digits that are all as wide, so that a number that changes stays where it is.
    bool even;
} TypeLook;

static const TypeLook k_type[TYPES] = {
    [TYPE_TEXT] = {0, false},
    [TYPE_NOTE] = {0, true},
    [TYPE_TITLE] = {1, false},
    [TYPE_LABEL] = {2, false},
    [TYPE_LARGE] = {2, false},
    [TYPE_KEY] = {1, false},
    [TYPE_NAME] = {3, false},
};
