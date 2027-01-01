// Checks native/linux/digest.h against known values, and at the lengths where the end needs another block. It needs nothing of Linux.
#include "../../native/linux/digest.h"
#include <stdio.h>
#include <stdlib.h>

static int g_failed;
static void is(const char *what, const void *data, size_t size, const char *want) {
    uint8_t out[32];
    char hex[65];
    digest_of(data, size, out);
    for (int i = 0; i < 32; i++) snprintf(hex + 2 * i, 3, "%02x", out[i]);
    if (strcmp(hex, want)) printf("FAIL  the digest of %s\n      got %s\n", what, hex), g_failed = 1;
}

int main(void) {
    is("nothing", "", 0, "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");
    is("abc", "abc", 3, "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
    is("56 letters", "abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq", 56, "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1");
    char *many = malloc(1000000);
    if (!many) return 1;
    memset(many, 'a', 1000000);
    is("55 letters", many, 55, "9f4390f8d30c2dd92ec9f095b65e2b9ae9b0a925a5258e241c9f1e910f734318");
    is("63 letters", many, 63, "7d3e74a05d7db15bce4ad9ec0658ea98e3f06eeecf16b4c6fff2da457ddc2f34");
    is("64 letters", many, 64, "ffe054fe7ae0cb6dc65c3af9b61d5209f439851db43d0ba5997337df154668eb");
    is("65 letters", many, 65, "635361c48bb9eab14198e76ea8ab7f1a41685d6ad62aa9146d301d4f17eb0ae0");
    is("119 letters", many, 119, "31eba51c313a5c08226adf18d4a359cfdfd8d2e816b13f4af952f7ea6584dcfb");
    is("120 letters", many, 120, "2f3d335432c70b580af0e8e1b3674a7c020d683aa5f73aaaedfdc55af904c21c");
    is("a million letters", many, 1000000, "cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0");
    free(many);
    if (!g_failed) printf("ok   a digest is right at every length\n");
    return g_failed;
}
