// How a copied text looks, kept beside the pictures. A part of clipboard.c.

// Keeps how the copied text looks, beside the pictures, when that takes at most `most` bytes: eight bytes with the length of its HTML, that,
// and then its RTF. Writes its number and its bytes.
int64_t bloodcast_clipboard_style(int64_t stamp, uint64_t most, uint8_t *out, size_t cap) {
    if (!open_any() || ours) return 0;
    char **all = NULL;
    size_t n = kinds(&all), html_len = 0, rtf_len = 0;
    bool files = has_files(all, n);
    uint8_t *html = !files && any_of(all, n, HTML) ? read_kind(HTML, most, &html_len, NULL) : NULL, *rtf = !files && any_of(all, n, RTF) ? read_kind(RTF, most, &rtf_len, NULL) : NULL;
    free_kinds(all, n);
    uint64_t size = html ? html_len : 0;
    size_t len = sizeof size + size + (rtf ? rtf_len : 0);
    bool changed = bloodcast_clipboard_stamp() != stamp;
    uint8_t *both = !changed && len > sizeof size && len <= most ? malloc(len) : NULL;
    if (both) {
        memcpy(both, &size, sizeof size);
        if (html) memcpy(both + sizeof size, html, size);
        if (rtf) memcpy(both + sizeof size + size, rtf, rtf_len);
    }
    free(html), free(rtf);
    uint64_t id = both ? keep_picture(both, len) : 0;
    if (!id) return changed ? -1 : 0;
    char *about = bloodcast_format("%llu\t%zu", (unsigned long long)id, len);
    int64_t said = (int64_t)bloodcast_put_text(about, out, cap);
    free(about);
    return said;
}

// Puts a text back on the clipboard with how it looked. Returns 0, with nothing changed, when that is gone.
uint64_t bloodcast_style_copy(uint64_t style, const uint8_t *text, size_t text_len) {
    size_t len;
    const uint8_t *both = bloodcast_picture(style, &len);
    uint64_t size;
    if (!both || len < sizeof size) return 0;
    memcpy(&size, both, sizeof size);
    if (size > len - sizeof size) return 0;
    drop_parts();
    add_part(TEXT, text, text_len);
    if (size) add_part(HTML, both + sizeof size, size);
    if (len > sizeof size + size) add_part(RTF, both + sizeof size + size, len - sizeof size - size);
    return own();
}
