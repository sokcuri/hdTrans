#!/usr/bin/env python3
"""Checks that the fix and keep rows of the rule cases expect no text only a failed translation has.

  tools/case-expect.py --check [ROOT]    ROOT defaults to the repository of this script
  tools/case-expect.py --self-test

Reads the case tables under tests/rules/ and tests/packs/ (first column `rule`). In the text a row
expects, whole or after `has:`, it reports
  japanese  a kana, a kanji or 々
  marker    a code of the dictionary (&AB@, %E3@, $AH@)
  spaces    two spaces in a row, when the input has no two white-space characters in a row
  empty     no text at all, also after `lacks:`
`rule:` and `!rule:` rows, which name candidates and not output, and `current` rows are not read.
tools/case-expect-allowance.tsv lists what is right as file<TAB>input<TAB>reason, the input * being
every row of the file; a line that allows nothing fails. Another row with such a text states with
has: or lacks: what its fix decides, without the wrong part.
Each problem prints as `path:line: check: expected text`.
Exit: 0 clean, 1 problems, 2 invalid arguments.
"""
import contextlib
import io
import re
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
ALLOWANCE = "tools/case-expect-allowance.tsv"
JAPANESE = re.compile("[\u3041-\u3096\u309d-\u309f\u30a1-\u30fa\u30fc-\u30ff\uff66-\uff9f"
                      "\u3400-\u4dbf\u4e00-\u9fff\uf900-\ufaff\u3005\u3006\U00020000-\U0003ffff]")
MARKER = re.compile(r"[&%$][A-Z0-9]{2}@")


def findings(given, expected):
    """The checks the expected column of one row fails."""
    if expected.startswith(("rule:", "!rule:")):
        return []
    text = expected
    for form in ("has:", "lacks:"):
        if expected.startswith(form):
            text = expected[len(form):]
    if not text.strip():
        return ["empty"]
    if expected.startswith("lacks:"):
        return []
    found = []
    if JAPANESE.search(text):
        found.append("japanese")
    if MARKER.search(text):
        found.append("marker")
    if "  " in text and not re.search(r"\s\s", given):
        found.append("spaces")
    return found


def allowance(root, problems):
    allowed = {}
    path = root / ALLOWANCE
    if not path.is_file():
        return allowed
    for n, line in enumerate(path.read_text(encoding="utf-8").split("\n"), 1):
        if not line or line.startswith("#") or line.startswith("file\t"):
            continue
        cells = line.split("\t")
        if len(cells) != 3 or not cells[2]:
            problems.append(f"{ALLOWANCE}:{n}: not file<TAB>input<TAB>reason")
        else:
            allowed[cells[0], cells[1]] = n
    return allowed


def check(root):
    """The number of rows read and the problems of the tree at root."""
    root = Path(root)
    problems, used, count = [], set(), 0
    allowed = allowance(root, problems)
    tables = [p for d in ("tests/rules", "tests/packs") for p in sorted((root / d).rglob("*.tsv"))]
    for path in tables:
        rel, header = str(path.relative_to(root)), None
        for n, line in enumerate(path.read_text(encoding="utf-8").split("\n"), 1):
            if not line or line.startswith("#"):
                continue
            cells = line.split("\t")
            if header is None:
                if cells[0] != "rule":
                    break
                header = cells
                continue
            row = dict(zip(header, cells))
            if row.get("kind") not in ("fix", "keep"):
                continue
            count += 1
            given, expected = row.get("input", ""), row.get("expected", "")
            for name in findings(given, expected):
                keys = {(rel, given), (rel, "*")} & allowed.keys()
                used |= keys
                if not keys:
                    problems.append(f"{path.relative_to(root)}:{n}: {name}: {expected}")
    problems += [f"{ALLOWANCE}:{n}: allows no row" for key, n in allowed.items() if key not in used]
    return count, problems


def self_test():
    head = "# 규칙: LEX-1\nrule\tinput\texpected\tkind\tlayer\n"
    good = ("a\t猫が来た。\t고양이가 왔다.\tfix\tx\na\t名前  犬\t이름  개\tfix\tx\na\t名前　　犬\t이름  개\tkeep\tx\n"
            "a\t猫\trule:dict:w:1=돕&AB@\tfix\tx\na\t猫\tlacks:猫\tfix\tx\na\t猫\t猫\tcurrent\tx\n"
            "a\tカ・リ\t카・리\tfix\tx\n")
    with tempfile.TemporaryDirectory() as d:
        root = Path(d)

        def write(rel, text):
            path = root / rel
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_text(text, encoding="utf-8")

        def status():
            with contextlib.redirect_stdout(io.StringIO()):
                return main(["--check", str(root)])

        write("tests/rules/cases/a.tsv", head + good)
        write("tests/rules/drops/known.tsv", "input\tnote\n猫\t猫\n")
        assert check(root) == (6, []), check(root)
        assert status() == 0
        write("tests/rules/critical/b.tsv", head + "a\t猫\t猫다\tfix\tx\na\t犬\thas:개ァ\tkeep\tx\na\t犬\t돕&AB@다\tfix\tx\n"
              "a\t犬 猫\t개  고양이\tkeep\tx\na\t犬\t\tfix\tx\na\t犬\tlacks:\tfix\tx\na\t犬\thas: \tfix\tx\n")
        at = "tests/rules/critical/b.tsv"
        assert check(root)[1] == [f"{at}:3: japanese: 猫다", f"{at}:4: japanese: has:개ァ", f"{at}:5: marker: 돕&AB@다",
                                  f"{at}:6: spaces: 개  고양이", f"{at}:7: empty: ", f"{at}:8: empty: lacks:",
                                  f"{at}:9: empty: has: "], check(root)
        assert status() == 1
        write("tests/rules/critical/b.tsv", head + "a\t猫\t猫다\tfix\tx\na\t々\t々\tfix\tx\n")
        write(ALLOWANCE, f"file\tinput\treason\n{at}\t々\tthe mark itself\n")
        assert check(root)[1] == [f"{at}:3: japanese: 猫다"], check(root)
        write(ALLOWANCE, f"{at}\t*\tcopied text\n{at}\t犬\tx\n")
        assert check(root)[1] == [f"{ALLOWANCE}:2: allows no row"], check(root)
    print("case-expect self-test: ok")
    return 0


def main(argv):
    if argv == ["--self-test"]:
        return self_test()
    if len(argv) not in (1, 2) or argv[0] != "--check":
        print(__doc__.strip(), file=sys.stderr)
        return 2
    count, problems = check(argv[1] if len(argv) == 2 else ROOT)
    for p in problems:
        print(p)
    print(f"case expectations: {count} rows, {len(problems)} problems")
    return 1 if problems else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
