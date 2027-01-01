// What a photo says about itself (Exif 2.3, in the APP1 part of a JPEG), as JSON under the names that macOS has for it. Every place in it
// is checked against its length, since anybody can write one.
#pragma once
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

typedef struct { const uint8_t *at; size_t len; bool little; FILE *out; } Exif;

static uint32_t exif_number(const Exif *e, size_t at, int bytes) {
    if (at > e->len || (size_t)bytes > e->len - at) return 0;
    uint32_t n = 0;
    for (int i = 0; i < bytes; i++) n |= (uint32_t)e->at[at + (size_t)i] << 8 * (e->little ? i : bytes - 1 - i);
    return n;
}

static void exif_text(FILE *out, const uint8_t *bytes, size_t len) {
    fputc('"', out);
    for (size_t i = 0; i < len && bytes[i]; i++) {
        // Exif only knows ASCII. Anything else could break the letters around it.
        if (bytes[i] < 32 || bytes[i] > 126) fputc('?', out);
        else { if (bytes[i] == '"' || bytes[i] == '\\') fputc('\\', out); fputc(bytes[i], out); }
    }
    fputc('"', out);
}

static const struct { int group; uint16_t tag; const char *name; } EXIF_TAGS[] = {
    { 0, 0x010F, "Make" }, { 0, 0x0110, "Model" }, { 0, 0x0112, "Orientation" }, { 0, 0x011A, "XResolution" }, { 0, 0x011B, "YResolution" }, { 0, 0x0131, "Software" }, { 0, 0x0132, "DateTime" },
    { 0, 0x013B, "Artist" }, { 0, 0x8298, "Copyright" },
    { 1, 0x829A, "ExposureTime" }, { 1, 0x829D, "FNumber" }, { 1, 0x8822, "ExposureProgram" }, { 1, 0x8827, "ISOSpeedRatings" }, { 1, 0x9003, "DateTimeOriginal" }, { 1, 0x9004, "DateTimeDigitized" },
    { 1, 0x9204, "ExposureBiasValue" }, { 1, 0x9207, "MeteringMode" }, { 1, 0x9209, "Flash" }, { 1, 0x920A, "FocalLength" }, { 1, 0xA002, "PixelXDimension" }, { 1, 0xA003, "PixelYDimension" },
    { 1, 0xA403, "WhiteBalance" }, { 1, 0xA405, "FocalLenIn35mmFilm" }, { 1, 0xA433, "LensMake" }, { 1, 0xA434, "LensModel" },
    { 2, 1, "LatitudeRef" }, { 2, 2, "Latitude" }, { 2, 3, "LongitudeRef" }, { 2, 4, "Longitude" }, { 2, 5, "AltitudeRef" }, { 2, 6, "Altitude" }, { 2, 16, "ImgDirectionRef" }, { 2, 17, "ImgDirection" }, { 2, 29, "DateStamp" },
};

// One value: a number, a fraction, a text, or an angle in degrees, minutes and seconds.
static void exif_value(const Exif *e, int group, uint16_t tag, int type, uint32_t count, size_t at) {
    static const int sizes[] = { 0, 1, 1, 2, 4, 8, 1, 1, 2, 4, 8 };
    if (type == 2) { exif_text(e->out, e->at + at, count); return; }
    if (type == 5 || type == 10) {
        double all = 0, part = 1;
        for (uint32_t i = 0; i < (group == 2 && (tag == 2 || tag == 4) ? 3 : 1) && i < count; i++, part *= 60) {
            uint32_t over = exif_number(e, at + i * 8 + 4, 4), n = exif_number(e, at + i * 8, 4);
            if (over) all += (type == 10 ? (double)(int32_t)n / (int32_t)over : (double)n / over) / part;
        }
        fprintf(e->out, "%.10g", all);
        return;
    }
    uint32_t n = exif_number(e, at, sizes[type]);
    fprintf(e->out, tag == 0x8827 ? "[%u]" : "%u", n);
}

// One list of tags. `to` gets where the two others are.
static bool exif_list(const Exif *e, size_t at, int group, uint32_t to[2]) {
    static const int sizes[] = { 0, 1, 1, 2, 4, 8, 1, 1, 2, 4, 8 };
    uint32_t count = exif_number(e, at, 2);
    bool any = false;
    for (uint32_t i = 0; i < count && at + 2 + (i + 1) * 12 <= e->len; i++) {
        size_t one = at + 2 + i * 12;
        uint16_t tag = (uint16_t)exif_number(e, one, 2);
        uint32_t type = exif_number(e, one + 2, 2), many = exif_number(e, one + 4, 4);
        if (!group && (tag == 0x8769 || tag == 0x8825)) to[tag == 0x8825] = exif_number(e, one + 8, 4);
        if (!type || type > 10 || !many || many > 4000) continue;
        size_t long_ = (size_t)sizes[type] * many, from = long_ > 4 ? exif_number(e, one + 8, 4) : one + 8;
        if (from > e->len || long_ > e->len - from) continue;
        for (size_t k = 0; k < sizeof EXIF_TAGS / sizeof *EXIF_TAGS; k++) {
            if (EXIF_TAGS[k].group != group || EXIF_TAGS[k].tag != tag) continue;
            fprintf(e->out, "%s\"%s\":", any ? "," : "", EXIF_TAGS[k].name);
            exif_value(e, group, tag, (int)type, many, from);
            any = true;
        }
    }
    return any;
}

// Writes `,"TIFF":{…},"Exif":{…},"GPS":{…}` for what the JPEG in `bytes` says. Nothing for anything else.
static void exif_write(const uint8_t *bytes, size_t len, FILE *out) {
    if (len < 4 || bytes[0] != 0xFF || bytes[1] != 0xD8) return;
    for (size_t at = 2; at + 4 <= len && bytes[at] == 0xFF && bytes[at + 1] != 0xDA;) {
        size_t part = (size_t)bytes[at + 2] << 8 | bytes[at + 3];
        if (part < 2 || part > len - at - 2) return;
        if (bytes[at + 1] == 0xE1 && part >= 16 && !memcmp(bytes + at + 4, "Exif\0\0", 6)) {
            Exif e = { bytes + at + 10, part - 8, bytes[at + 10] == 'I', out };
            uint32_t to[2] = { 0, 0 };
            static const char *const names[] = { "TIFF", "Exif", "GPS" };
            for (int group = 0; group < 3; group++) {
                uint32_t from = group ? to[group - 1] : exif_number(&e, 4, 4);
                if (!from) continue;
                fprintf(out, ",\"%s\":{", names[group]);
                exif_list(&e, from, group, to);
                fputc('}', out);
            }
            return;
        }
        at += part + 2;
    }
}
