#!/usr/bin/env python3
"""Writes src/core/dict/builtin/extra/kanji_readings.tsv, the readings of the kanji of CP932,
from tools/unihan-kjapanese.txt, the kJapanese lines of those kanji in the Unihan database (Unicode
License v3, THIRD-PARTY-NOTICES.txt).

  tools/kanji-readings.py               writes the table
  tools/kanji-readings.py --check       fails when the table is not the one the lines give
  tools/kanji-readings.py UNIHAN_DIR    takes the lines from Unihan_Readings.txt there first

The readings are those of kJapanese as written there: on
readings in katakana, kun readings in hiragana with their okurigana. The version of Unihan
is written into the table's first line.
"""
import re
import sys
from pathlib import Path


def in_cp932(ch):
    try:
        ch.encode("cp932")
    except UnicodeEncodeError:
        return False
    return True


HERE = Path(__file__).resolve().parent.parent
LINES = HERE / "tools/unihan-kjapanese.txt"
TABLE = HERE / "src/core/dict/builtin/extra/kanji_readings.tsv"


def extract(source):
    """The version line and the kJapanese lines of the kanji of CP932 in the text of Unihan_Readings.txt."""
    out = []
    for line in source.splitlines():
        if re.match(r"# Unicode Version \S+", line):
            out.append(line)
        elif line and not line.startswith("#"):
            code, field, _ = line.split("\t", 2)
            if field == "kJapanese" and in_cp932(chr(int(code[2:], 16))):
                out.append(line)
    return "\n".join(out) + "\n"


def table(lines):
    version = "unknown"
    rows = {}
    for line in lines.splitlines():
        if line.startswith("#"):
            version = line.split()[-1]
            continue
        code, _, value = line.split("\t", 2)
        rows[chr(int(code[2:], 16))] = [t for t in value.split() if re.fullmatch(r"[ァ-ヶー]+|[ぁ-ゖー]+", t)]
    out = [f"# The readings of the kanji of CP932, on in katakana and kun in hiragana, from Unihan of Unicode {version} (tools/kanji-readings.py)."]
    out += [f"{ch}\t{' '.join(rows[ch])}" for ch in sorted(rows) if rows[ch]]
    return "\n".join(out) + "\n"


def main():
    args = sys.argv[1:]
    if len(args) > 1 or (args and args[0].startswith("-") and args[0] != "--check"):
        sys.exit(__doc__)
    if args == ["--check"]:
        if TABLE.read_text(encoding="utf-8") != table(LINES.read_text(encoding="utf-8")):
            sys.exit(f"{TABLE.relative_to(HERE)} is not the table of {LINES.relative_to(HERE)}: run tools/kanji-readings.py")
        return
    if args:
        source = (Path(args[0]) / "Unihan_Readings.txt").read_text(encoding="utf-8")
        LINES.write_text(extract(source), encoding="utf-8")
    text = table(LINES.read_text(encoding="utf-8"))
    TABLE.write_text(text, encoding="utf-8")
    print(f"{text.count(chr(10)) - 1} kanji", file=sys.stderr)


if __name__ == "__main__":
    main()
