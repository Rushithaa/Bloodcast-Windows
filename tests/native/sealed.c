// Checks the sealing against the values in RFC 8439, and that nothing but the same key and the same bytes opens it.
#include "../../native/sealed.h"
#include <stdio.h>

static int failed;
static void expect(const char *what, bool ok) { if (!ok) failed++; if (!ok) printf("FAIL %s\n", what); }

static bool is(const uint8_t *bytes, const char *hex, size_t len) {
    for (size_t i = 0; i < len; i++) {
        unsigned n;
        if (sscanf(hex + 2 * i, "%2x", &n) != 1 || n != bytes[i]) return false;
    }
    return true;
}

static bool sums(uint8_t r, const uint8_t *pad, const uint8_t *in, size_t len, uint8_t first, uint8_t rest) {
    uint8_t once[32] = { r }, tag[16];
    SealSum s = seal_begin(once);
    seal_add(&s, in, len);
    seal_end(&s, pad, tag);
    for (int i = 1; i < 16; i++) if (tag[i] != rest) return false;
    return tag[0] == first;
}

int main(int count, char **args) {
    // `seal KEY NONCE < bytes > sealed`, to compare it with another program.
    if (count == 3) {
        static uint8_t in[1 << 20], out[(1 << 20) + SEAL_MORE];
        uint8_t key[32], nonce[12];
        for (int i = 0; i < 32; i++) sscanf(args[1] + 2 * i, "%2hhx", &key[i]);
        for (int i = 0; i < 12; i++) sscanf(args[2] + 2 * i, "%2hhx", &nonce[i]);
        size_t len = fread(in, 1, sizeof in, stdin);
        seal(key, nonce, in, len, out);
        return fwrite(out, 1, len + SEAL_MORE, stdout) == len + SEAL_MORE ? 0 : 1;
    }
    uint8_t key[32], nonce[12] = { 0, 0, 0, 9, 0, 0, 0, 0x4a }, block[64], full[16], none[16] = {}, two[16] = { 2 }, almost[16];
    for (int i = 0; i < 32; i++) key[i] = (uint8_t)i;
    seal_block(key, nonce, 1, block);
    expect("the block of 2.3.2", is(block, "10f1e7e4d13b5915500fdd1fa32071c4c7d1f4c733c068030422aa9ac3d46c4ed2826446079faa0914c2d705d98b02a2b5129cd1de164eb9cbd083e8a2503c4e", 64));
    // Where the sum passes the prime, as in A.3.
    memset(full, 0xff, 16), memset(almost, 0xff, 16);
    almost[0] = 0xfd;
    expect("the sum of A.3, 7", sums(2, none, full, 16, 3, 0));
    expect("the sum of A.3, 8", sums(2, full, two, 16, 3, 0));
    expect("the sum of A.3, 9", sums(2, none, almost, 16, 0xfa, 0xff));

    for (size_t len = 0; len < 200; len++) {
        uint8_t in[200], out[200 + SEAL_MORE];
        for (size_t i = 0; i < len; i++) in[i] = (uint8_t)(i * 7 + len);
        seal(key, nonce, in, len, out);
        size_t got, wrong = len % (len + SEAL_MORE);
        out[wrong] ^= 1;
        expect("a changed byte is noticed", !unseal(key, out, len + SEAL_MORE, &got));
        out[wrong] ^= 1;
        expect("so is a missing one", !unseal(key, out, len + SEAL_MORE - 1, &got));
        key[31] ^= 1;
        expect("another key opens nothing", !unseal(key, out, len + SEAL_MORE, &got));
        key[31] ^= 1;
        uint8_t *open = unseal(key, out, len + SEAL_MORE, &got);
        expect("the key does", open && got == len && !memcmp(open, in, len));
    }
    if (!failed) puts("sealed ok");
    return failed != 0;
}
