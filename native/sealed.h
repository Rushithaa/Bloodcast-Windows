// Seals bytes with a key so that nobody can read or change them without it: ChaCha20 and Poly1305 as RFC 8439 puts them together.
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

enum { SEAL_KEY = 32, SEAL_NONCE = 12, SEAL_TAG = 16, SEAL_MORE = SEAL_NONCE + SEAL_TAG };

static uint32_t seal_word(const uint8_t *p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }
static void seal_put(uint8_t *p, uint64_t n, int bytes) { for (int i = 0; i < bytes; i++) p[i] = (uint8_t)(n >> 8 * i); }

static void seal_quarter(uint32_t *a, uint32_t *b, uint32_t *c, uint32_t *d) {
#define TURN(x, by) ((x) << (by) | (x) >> (32 - (by)))
    *a += *b; *d = TURN(*d ^ *a, 16);
    *c += *d; *b = TURN(*b ^ *c, 12);
    *a += *b; *d = TURN(*d ^ *a, 8);
    *c += *d; *b = TURN(*b ^ *c, 7);
#undef TURN
}

static void seal_block(const uint8_t key[SEAL_KEY], const uint8_t nonce[SEAL_NONCE], uint32_t count, uint8_t out[64]) {
    uint32_t s[16] = { 0x61707865, 0x3320646e, 0x79622d32, 0x6b206574 }, x[16];
    for (int i = 0; i < 8; i++) s[4 + i] = seal_word(key + 4 * i);
    s[12] = count;
    for (int i = 0; i < 3; i++) s[13 + i] = seal_word(nonce + 4 * i);
    memcpy(x, s, sizeof x);
    for (int i = 0; i < 10; i++) {
        for (int k = 0; k < 4; k++) seal_quarter(&x[k], &x[4 + k], &x[8 + k], &x[12 + k]);
        for (int k = 0; k < 4; k++) seal_quarter(&x[k], &x[4 + (k + 1) % 4], &x[8 + (k + 2) % 4], &x[12 + (k + 3) % 4]);
    }
    for (int i = 0; i < 16; i++) seal_put(out + 4 * i, x[i] + s[i], 4);
}

// The same makes a secret of a text and a text of the secret.
static void seal_mix(const uint8_t key[SEAL_KEY], const uint8_t nonce[SEAL_NONCE], const uint8_t *in, uint8_t *out, size_t len) {
    uint8_t block[64];
    uint32_t count = 1;
    for (size_t at = 0; at < len; at += 64) {
        seal_block(key, nonce, count++, block);
        for (size_t i = 0; i < 64 && at + i < len; i++) out[at + i] = in[at + i] ^ block[i];
    }
}

// Poly1305 counts in five parts of 26 bits.
typedef struct { uint32_t r[5], h[5]; } SealSum;

static void seal_add(SealSum *s, const uint8_t *in, size_t len) {
    const uint32_t *r = s->r, most = 0x3ffffff;
    uint32_t *h = s->h;
    while (len) {
        // What is left over is filled up with zeros, as the RFC has it for each part.
        uint8_t b[16] = {};
        size_t n = len < 16 ? len : 16;
        memcpy(b, in, n);
        in += n, len -= n;
        h[0] += seal_word(b) & most;
        h[1] += seal_word(b + 3) >> 2 & most;
        h[2] += seal_word(b + 6) >> 4 & most;
        h[3] += seal_word(b + 9) >> 6;
        h[4] += seal_word(b + 12) >> 8 | 1u << 24;
        uint64_t d[5];
        for (int i = 0; i < 5; i++) {
            d[i] = 0;
            for (int k = 0; k < 5; k++) d[i] += (uint64_t)h[k] * (k <= i ? r[i - k] : r[5 + i - k] * 5);
        }
        uint64_t carry = 0;
        for (int i = 0; i < 5; i++) {
            d[i] += carry;
            carry = d[i] >> 26;
            h[i] = (uint32_t)d[i] & most;
        }
        h[0] += (uint32_t)carry * 5;
        h[1] += h[0] >> 26;
        h[0] &= most;
    }
}

static SealSum seal_begin(const uint8_t once[32]) {
    return (SealSum){ .r = { seal_word(once) & 0x3ffffff, seal_word(once + 3) >> 2 & 0x3ffff03, seal_word(once + 6) >> 4 & 0x3ffc0ff, seal_word(once + 9) >> 6 & 0x3f03fff, seal_word(once + 12) >> 8 & 0x00fffff } };
}

static void seal_end(SealSum *s, const uint8_t pad[16], uint8_t tag[SEAL_TAG]) {
    uint32_t *h = s->h, g[5], carry = 0, most = 0x3ffffff;
    for (int round = 0; round < 2; round++) {
        for (int i = 0; i < 5; i++) {
            h[i] += carry;
            carry = h[i] >> 26;
            h[i] &= most;
        }
        carry *= 5;
    }
    h[0] += carry;
    // Less the prime, unless it is below that already.
    carry = 5;
    for (int i = 0; i < 5; i++) {
        g[i] = h[i] + carry;
        carry = g[i] >> 26;
        g[i] &= most;
    }
    uint32_t take = 0u - carry;
    for (int i = 0; i < 5; i++) h[i] = (h[i] & ~take) | (g[i] & take);
    uint32_t whole[4] = { h[0] | h[1] << 26, h[1] >> 6 | h[2] << 20, h[2] >> 12 | h[3] << 14, h[3] >> 18 | h[4] << 8 };
    uint64_t sum = 0;
    for (int i = 0; i < 4; i++) {
        sum += (uint64_t)whole[i] + seal_word(pad + 4 * i);
        seal_put(tag + 4 * i, (uint32_t)sum, 4);
        sum >>= 32;
    }
}

static void seal_tag(const uint8_t key[SEAL_KEY], const uint8_t nonce[SEAL_NONCE], const uint8_t *body, size_t len, uint8_t tag[SEAL_TAG]) {
    uint8_t once[64], sizes[16] = {};
    seal_block(key, nonce, 0, once);
    SealSum s = seal_begin(once);
    seal_add(&s, body, len);
    seal_put(sizes + 8, len, 8);
    seal_add(&s, sizes, sizeof sizes);
    seal_end(&s, once + 16, tag);
}

// Writes `nonce`, which must never be used twice with a key, the sealed bytes and their tag: `len` and SEAL_MORE bytes.
static void seal(const uint8_t key[SEAL_KEY], const uint8_t nonce[SEAL_NONCE], const uint8_t *in, size_t len, uint8_t *out) {
    memcpy(out, nonce, SEAL_NONCE);
    seal_mix(key, nonce, in, out + SEAL_NONCE, len);
    seal_tag(key, nonce, out + SEAL_NONCE, len, out + SEAL_NONCE + len);
}

// Opens what `seal` wrote, in its place, and returns where its first byte is. NULL with another key or when anything was changed.
static uint8_t *unseal(const uint8_t key[SEAL_KEY], uint8_t *all, size_t size, size_t *len) {
    if (size < SEAL_MORE) return NULL;
    *len = size - SEAL_MORE;
    uint8_t tag[SEAL_TAG], differs = 0, *body = all + SEAL_NONCE;
    seal_tag(key, all, body, *len, tag);
    for (int i = 0; i < SEAL_TAG; i++) differs |= tag[i] ^ body[*len + (size_t)i];
    if (differs) return NULL;
    seal_mix(key, all, body, body, *len);
    return body;
}
