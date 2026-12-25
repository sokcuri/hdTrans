#!/usr/bin/env python3
"""Writes src/core/dict/builtin/extra/name_parts.tsv, the surnames and given names of two or three kanji that the
dictionaries have only inside the full names of the name dictionaries.

  tools/name-parts.py [DICTS] [OUT]
  tools/name-parts.py --check [DICTS]
  tools/name-parts.py --self-test

A person row of names.*.tsv whose key is kanji and whose Korean is two words gives its given name when its head is
a person row with the first word as its Korean, and its surname when its tail is a person row with the second. A row
that also parts into two other persons gives none (大月悠: 大月 and 悠, not 大 and 月悠). A part takes the Korean most of
its full names give it, and is left out when

  - its full names give it another Korean as often;
  - a dictionary has it as a key, in the new forms of its kanji too, which the engine reads old forms by (橫田: 横田);
  - it holds an old form JIS X 0208 lacks (三士郞), which the engine reads as the new one;
  - its Korean is that of the surname without its last kanji, or of the given name without its first (大月悠 오츠키);
  - it ends in the kanji of a place (市, 区, 町, 県), or holds a number and one kanji;
  - it ends the name of a firm or a group after a person's name (川崎重工);
  - it is a word and a prefix, or a word of two kanji and one more (今鳥, 元夢見, 三姉妹);
  - its Korean holds a syllable no Japanese sound is written with (대원).

A row says whether one full name gives the part or more: one is weak evidence, which the registry takes only where it
has no other name reading. The registry reads a part only where the mention itself shows the person (spec LEX-8401); it is no dictionary
row. A Korean that opens the first consonant weakly (가) where the reading opens it with か, た or ち takes the strong
one, as the names of the registry are written. Run it again when the dictionaries change; --check exits 1 when the
table differs (ctest dicts.name-parts), --self-test tries the rules on rows of its own (ctest tools.name-parts).
"""
import collections
import re
import sys
from pathlib import Path

KANJI = "[一-鿿々ヶ]"
PLACE_TAILS = "市区町県"
NUMBERS = set("〇一二三四五六七八九十百千万億")
STRONG = {0: 15, 3: 16, 12: 14}  # ㄱ ㅋ, ㄷ ㅌ, ㅈ ㅊ
VOWELS = {0, 2, 5, 8, 9, 12, 13, 17, 18, 20}  # ㅏ ㅑ ㅔ ㅗ ㅘ ㅛ ㅜ ㅠ ㅡ ㅣ
FINALS = {0, 4, 19}  # none, ㄴ, ㅅ
VOICELESS = {0: "かきくけこ", 3: "たてと", 12: "ちつ"}


def head_kana(here):
    """The kana that names read each kanji with at their head or on its first on reading."""
    out = {}
    for name in ("name_kana.tsv", "name_heads.tsv", "kanji_on.tsv"):
        for line in (here / "src/core/dict/builtin/extra" / name).read_text(encoding="utf-8").splitlines():
            cols = line.split("\t")
            if len(cols) > 1 and cols[1]:
                out.setdefault(cols[0], cols[1])
    return out


def strong(ko, kana):
    """ko with a weak first consonant made strong where kana opens voiceless."""
    code = ord(ko[0]) - 0xAC00
    if not kana or not 0 <= code < 11172:
        return ko
    initial = code // 588
    if initial in STRONG and kana[0] in VOICELESS[initial]:
        return chr(0xAC00 + STRONG[initial] * 588 + code % 588) + ko[1:]
    return ko


def plain(ko):
    """ko without what spellings of one sound differ in: strong consonants, 쓰 and 츠, and a vowel said twice (오오츠키 오츠키)."""
    weak = {v: k for k, v in STRONG.items()}
    out = []
    for c in ko:
        initial, vowel, final = (ord(c) - 0xAC00) // 588, (ord(c) - 0xAC00) // 28 % 21, (ord(c) - 0xAC00) % 28
        if initial == 11 and final == 0 and out and out[-1][2] == 0 and vowel in (out[-1][1], 13):  # ㅇ: 오오, 유우, 코우
            continue
        initial = 14 if initial == 10 else initial  # ㅆ ㅊ
        out.append((weak.get(initial, initial), vowel, final))
    return out


def japanese(ko):
    """Whether every syllable of ko writes a Japanese sound."""
    return all((ord(c) - 0xAC00) // 28 % 21 in VOWELS and (ord(c) - 0xAC00) % 28 in FINALS for c in ko)


def old_forms(here):
    """The new form of each old form of a kanji (classes.tsv spelling.old-form, OLD=NEW)."""
    rows = (line.split("\t") for line in (here / "src/core/dict/builtin/classes.tsv").read_text(encoding="utf-8").splitlines())
    return str.maketrans(dict(r[1].split("=")[:2] for r in rows if r[0] == "spelling.old-form"))


def jis(kanji):
    """Whether JIS X 0208 has the kanji."""
    try:
        return bool(kanji.encode("shift_jis"))
    except UnicodeEncodeError:
        return False


def parts_of(files, heads, forms):
    """The rows [part, Korean, surname or given, one or more full names] of files, pairs of (name layer or not, lines)."""
    names = collections.defaultdict(set)  # of persons and places
    keys, persons, words, prefixes, groups, full = set(), collections.defaultdict(set), set(), set(), set(), {}
    for layer, lines in files:
        for line in lines:
            cols = line.split("\t")
            if line.startswith("#") or len(cols) < 4:
                continue
            keys.add(cols[0].translate(forms))
            if "QPN" in cols[3] or "QCT" in cols[3]:
                names[cols[0].replace(" ", "")].add(cols[1])
            if "QPN" not in cols[3]:
                if "VGt" in cols[3]:
                    groups.add(cols[0])
                if not layer and re.fullmatch(KANJI + "+", cols[0]) and "QCT" not in cols[3]:
                    if cols[2].startswith("Z6"):
                        prefixes.add(cols[0])
                    elif cols[2].startswith("N"):
                        words.add(cols[0])
                continue
            key = cols[0].replace(" ", "")
            persons[key].add(cols[1])
            if layer and re.fullmatch(KANJI + "{2,}", key) and re.fullmatch("[가-힣]+ [가-힣]+", cols[1]):
                kana = (cols[11] if len(cols) > 11 else "").split(" ")
                if (key, cols[1]) not in full or len(kana) == 2:
                    full[key, cols[1]] = kana if len(kana) == 2 else ["", ""]
    tails = {g[i:] for g in groups for i in range(1, len(g)) if g[:i] in persons}
    parts = collections.defaultdict(lambda: collections.defaultdict(set))
    surnames = collections.Counter()
    for (key, korean), kana in full.items():
        ko = korean.split(" ")
        if any(key[:i] in persons and key[i:] in persons for i in range(1, len(key))):
            continue
        for i in range(1, len(key)):
            head, tail = key[:i], key[i:]
            if ko[0] in persons.get(head, ()) and tail.translate(forms) not in keys and re.fullmatch(KANJI + "{2,3}", tail):
                parts[tail][strong(ko[1], kana[1] or heads.get(tail[0], ""))].add(key)
                surnames[tail] -= 1
            if ko[1] in persons.get(tail, ()) and head.translate(forms) not in keys and re.fullmatch(KANJI + "{2,3}", head):
                parts[head][strong(ko[0], kana[0] or heads.get(head[0], ""))].add(key)
                surnames[head] += 1

    def worded(part):
        """Whether part is a prefix and a word, or a word of two kanji and one more kanji."""
        return (part[0] in prefixes and part[1:] in words) or len(part) == 3 and (part[:2] in words or part[1:] in words)

    rows = []
    for part in sorted(parts):
        best = sorted(((len(v), ko) for ko, v in parts[part].items()), key=lambda c: (-c[0], c[1]))
        ko = best[0][1]
        if len(best) > 1 and best[1][0] == best[0][0] or len(ko) < 2 or not japanese(ko):
            continue
        if any(ord(c) in forms and not jis(c) for c in part) or part[-1] in PLACE_TAILS or part in tails or worded(part) or part[0] in NUMBERS and (len(part) == 2 or part[1] in NUMBERS):
            continue
        # A surname with the first kanji of the given name (田中悠 of 田中悠木), or a given name with the last of the surname:
        # its Korean is that of the rest.
        if any(plain(ko) == plain(k) for k in names.get(part[:-1] if surnames[part] > 0 else part[1:], ())):
            continue
        rows.append([part, ko, "surname" if surnames[part] > 0 else "given", "one" if best[0][0] == 1 else "more"])
    # The same for the rest that is a part itself (井渚砂 beside 渚砂).
    korean = {r[0]: r[1] for r in rows}
    return [r for r in rows if korean.get(r[0][:-1] if r[2] == "surname" else r[0][1:]) != r[1]]


def self_test():
    def person(key, ko, kana=""):
        return "\t".join([key, ko, "N130", "QPNVHn", "", "GN", "", "", "", "", "", kana, ""])

    layer = [person(*r) for r in [
        ("甲野", "코노"), ("乙部", "오토베"), ("丙村", "헤이무라"), ("大月", "오쓰키"), ("悠", "유"), ("大", "다이"),
        ("甲野梢雅", "코노 쇼가"), ("乙部梢雅", "오토베 쇼가"),      # two full names
        ("甲野柾仁", "코노 마사히토"), ("甲野上柾仁", "코노 마사히토"),                             # one full name: weak
        ("甲野 柾仁", "코노 마사히토"),                            # the same one, spaced
        ("甲野灯花", "코노 토카"), ("乙部灯花", "오토베 히카"),      # a tie
        ("大月悠", "오츠키 유"), ("小月悠子", "코즈키 코"), ("子", "코"),                                   # parts into two persons
        ("甲野川市", "코노 카와이치"), ("乙部川市", "오토베 카와이치"),  # a place
        ("甲野元夢", "코노 모토무"), ("乙部元夢", "오토베 모토무"),  # a prefix and a word
        ("甲野重工", "코노 주코"), ("甲野冬海原", "코노 후유미"), ("乙部冬海原", "오토베 후유미"),  # a word and a kanji
        ("甲野既知", "코노 키치"), ("乙部既知", "오토베 키치"),      # a key of the dictionaries
        ("甲野凪沙", "코노 가사"), ("乙部凪沙", "오토베 가사"),      # a weak consonant
        ("甲野來人", "코노 라이토"), ("乙部來人", "오토베 라이토"),  # an old form of a key
    ]]
    base = ["小月\t고즈키\tN130\tQCT", "乙部重工\t오토베 중공업\tN110\tVGt", "元\t원\tZ6\tX", "夢\t꿈\tN100\tX", "海原\t바다\tN100\tX", "既知\t기지\tN100\tX", "来人\t내인\tN100\tX"]
    got = parts_of([(True, layer), (False, base)], {"凪": "か"}, str.maketrans("來", "来"))
    want = [["凪沙", "카사", "given", "more"], ["柾仁", "마사히토", "given", "one"], ["梢雅", "쇼가", "given", "more"]]
    if got != want:
        print(f"self-test: {got}, not {want}", file=sys.stderr)
        return 1
    return 0


def main():
    here = Path(__file__).resolve().parent.parent
    args = sys.argv[1:]
    if args[:1] == ["--self-test"]:
        return self_test()
    check = args[:1] == ["--check"]
    if check:
        args = args[1:]
    dicts = Path(args[0]) if args else here / "dicts"
    out = Path(args[1]) if len(args) > 1 else here / "src/core/dict/builtin/extra/name_parts.tsv"
    files = [(p.name.startswith("names."), p.read_text(encoding="utf-8").splitlines()) for p in sorted(dicts.glob("*.tsv"))]
    lines = ["# The surnames and given names the dictionaries have only inside full names (tools/name-parts.py): KANJI <TAB> KOREAN <TAB> KIND <TAB> FULL NAMES."]
    lines += ["\t".join(r) for r in parts_of(files, head_kana(here), old_forms(here))]
    text = "\n".join(lines) + "\n"
    if check:
        if not out.exists() or out.read_text(encoding="utf-8") != text:
            print(f"{out} is stale: run tools/name-parts.py", file=sys.stderr)
            return 1
        return 0
    out.write_text(text, encoding="utf-8")
    return 0


if __name__ == "__main__":
    sys.exit(main())
