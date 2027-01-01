#!/usr/bin/env python3
"""How Chinese characters are read, for finding names by it, such as 设置 by `shezhi` or `sz`.

    scripts/pinyin.py pinyin_dict.json > languages/pinyin

The file it reads is part of pypinyin (MIT), see THIRD_PARTY.md. What it writes has three lines: the syllables, two signs
for each character from U+4E00 to U+9FFF that say which of them it is, and characters that are often read another way too.
"""
import json
import sys
import unicodedata

FIRST, LAST = 0x4E00, 0x9FFF
# In names of apps and commands these are read either way: 音乐 yinyue, 银行 yinhang, 重启 chongqi.
TWICE = "乐行重长调传藏还会率度都单朝便地得参数种弹降模什省石似相校血折识假觉空量落"
MORE = {"长": "chang", "乐": "yue", "石": "dan", "地": "de", "得": "dei", "什": "shi"}


def plain(reading):
    letters = unicodedata.normalize("NFD", reading.replace("ü", "v").replace("ǖ", "v").replace("ǘ", "v").replace("ǚ", "v").replace("ǜ", "v"))
    return "".join(c for c in letters if "a" <= c <= "z")


def main(path):
    with open(path, encoding="utf-8") as f:
        known = {int(code): list(dict.fromkeys(map(plain, said.split(",")))) for code, said in json.load(f).items()}
    here = [known.get(c, [""]) for c in range(FIRST, LAST + 1)]
    more = [(c, MORE.get(c) or next((r for r in known[ord(c)] if r != known[ord(c)][0]), "")) for c in TWICE]
    syllables = sorted({r[0] for r in here} | {r for _, r in more})
    print(" ".join(s or "-" for s in syllables))
    print("".join(chr(33 + n // 94) + chr(33 + n % 94) for n in (syllables.index(r[0]) for r in here)))
    print(" ".join(c + r for c, r in more if r))


if __name__ == "__main__":
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    main(sys.argv[1])
