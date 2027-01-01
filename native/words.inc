// The texts of the native side in the user's language, as tongue.blood hands them over: lines of the English text, a tab
// and the translation. Empty for English.
static char *words_all;
static bool words_right;
static char words_code[16];
static uint32_t words_turn;

void bloodcast_words(const uint8_t *text, size_t len, uint64_t right, const uint8_t *code, size_t code_len) {
    free(words_all);
    words_all = len ? malloc(len + 1) : NULL;
    if (words_all) memcpy(words_all, text, len), words_all[len] = 0;
    words_right = right;
    size_t n = code_len < sizeof words_code ? code_len : 0;
    if (n) memcpy(words_code, code, n);
    words_code[n] = 0;
    words_turn++;
    bloodcast_words_changed();
}

// The language, such as `zh-Hant`, or nothing for English. `turn` is another number after every change.
const char *bloodcast_language(uint32_t *turn) { return *turn = words_turn, words_code; }

// Whether the language is written from right to left.
bool bloodcast_from_right(void) { return words_right; }

// `english` in the user's language, or as it is. Its length goes to `len`, as no zero ends it.
const char *bloodcast_translated(const char *english, size_t *len) {
    size_t n = strlen(english);
    for (const char *line = words_all; line && *line;) {
        const char *end = strchr(line, '\n');
        if (!end) break;
        if (!strncmp(line, english, n) && line[n] == '\t') return *len = (size_t)(end - line) - n - 1, line + n + 1;
        line = end + 1;
    }
    return *len = n, english;
}
