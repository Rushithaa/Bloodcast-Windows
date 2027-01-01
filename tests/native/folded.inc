// What is found without its accents, whatever its case, as `plain` has it in search_tests.blood too: each word, and how it is typed.
static const char *const k_folded[][2] = {
    { "Ședință Țară", "sedinta tara" }, { "Œuvre cœur", "oeuvre coeur" }, { "Encyclopædia ÆRØ", "encyclopaedia aero" }, { "Straße STRAẞE", "strasse strasse" }, { "Nǐ hǎo", "ni hao" }, { "Ơn Ước Việt", "on uoc viet" }, { "IJs Ĳs", "ijs ijs" },
    { "Ґанок Ѐ", "ґанок е" }, { "ҚАЗАҚ Ёлка", "қазақ елка" }, { "Əli", "əli" }, { "ΎΔΩΡ Ώρα", "υδωρ ωρα" }, { "أحمد مَدرسة", "احمد مدرسه" }, { "ا\u0654ب الرسائل", "اب الرسايل" }, { "फ़िल्में घड़ी", "फिल्में घडी" }, { "โน้ต", "โนต" }, { "10\u202F\u00A0AM so\u00ADft", "10  am soft" }, { "\u1112\u1161\u11AB\u1100\u1173\u11AF", "한글" }, { "\u30AB\u3099 \u30CF\u309A", "ガ パ" },
    { "か a\u3099", "か a\u3099" }, { "\u0643\u0640\u062A\u0627\u0628", "\u0643\u062A\u0627\u0628" },
};

static int wrongly_folded(void) {
    int bad = 0;
    for (size_t i = 0; i < sizeof k_folded / sizeof *k_folded; i++) {
        char folded[256];
        fold(k_folded[i][0], folded, sizeof folded);
        if (strcmp(folded, k_folded[i][1])) printf("FAIL  files: %s is compared as %s, not as %s\n", k_folded[i][0], folded, k_folded[i][1]), bad = 1;
    }
    return bad;
}
