#!/usr/bin/env python3
"""Checks a change, or the whole tree, for things that must not be committed.

  tools/hygiene.py BASE        added lines of `git diff BASE` (working tree included) and the
                               messages of BASE..HEAD
  tools/hygiene.py --all [PATH...]
                               every line of the tracked text files as they are in the working
                               tree, under PATH when given; third_party/ is left out, and
                               of dicts/ only the comments and the note column are read, the
                               rows being names themselves
  tools/hygiene.py --self-test

Built-in checks: conflict markers, added paths starting with - or holding whitespace, absolute
home paths, the middle dot, and wording that records an instruction instead of a technical
statement. Further patterns (for example names of private sources and data sets) come from the
file named by HDTRANS_HYGIENE_PATTERNS: one case-insensitive Python regular expression per line,
`#` lines ignored; keep that file outside the repository. Without it a line on stderr says that no
private name was checked. --all leaves out the middle dot, which many texts of the tree hold. Each hit prints as
`file:line: check: text` or `commit SHA: check: text`; read every hit, since a feature name can
match too.
Exit: 0 clean, 1 hits, 2 invalid arguments.
"""
import os
import re
import subprocess
import sys
import tempfile

BUILTIN = {
    "marker": r"^(<<<<<<<|>>>>>>>|=======$)",
    "abs-path": r"(?<![\w}])/(Users|home)/[^/\s]+/",
    "middle-dot": r"·",
    "instruction": r"\b(the )?users? (wants?|asked|requested|said|told)\b|\bas (requested|asked|instructed)\b|"
                   r"사용자(가|의) (요청|지시)|요청(에 따라|대로|하신)|지시(에 따라(?!라)|대로|하신|한 대로)|"
                   r"\b(per|by) (the )?(instructions?|prompts?)\b",
}


def patterns():
    found = {k: re.compile(v, re.I) for k, v in BUILTIN.items()}
    path = os.environ.get("HDTRANS_HYGIENE_PATTERNS")
    if path:
        with open(path, encoding="utf-8") as f:
            for n, line in enumerate(f, 1):
                line = line.strip()
                if line and not line.startswith("#"):
                    found[f"pattern {n}"] = re.compile(line, re.I)
    else:
        print("hygiene: HDTRANS_HYGIENE_PATTERNS is not set, private names are not checked", file=sys.stderr)
    return found


def scan_diff(diff, checks):
    hits, path, line_no = [], None, 0
    for line in diff.split("\n"):
        if line.startswith("+++ "):
            path = line[6:] if line.startswith("+++ b/") else None
            continue
        if line.startswith("@@"):
            line_no = int(re.search(r"\+(\d+)", line).group(1))
            continue
        if path and line.startswith("+"):
            for name, rx in checks.items():
                if rx.search(line[1:]):
                    hits.append(f"{path}:{line_no}: {name}: {line[1:].strip()[:100]}")
            line_no += 1
    return hits


def notes(lines):
    """The lines of a dictionary cut to what is written about its rows: the comments and the note column."""
    note = None
    for line in lines:
        if line.startswith(("#", "//")):
            yield line
            continue
        cells = line.split("\t")
        if cells[0] in ("key", "id"):
            note = cells.index("note") if "note" in cells else None
            yield ""
            continue
        comment = line.partition("//")[2]
        yield comment or (cells[note] if note is not None and note < len(cells) else "")


def scan_text(path, lines, checks):
    return [f"{path}:{n}: {name}: {line.strip()[:100]}"
            for n, line in enumerate(lines, 1) if line for name, rx in checks.items() if rx.search(line)]


def scan_tree(paths, checks):
    listed = [p for p in git("ls-files", "-z", "--", *paths).split("\0") if p]
    hits = scan_paths([p for p in listed if not p.startswith("third_party/")])
    for path in listed:
        if path.startswith("third_party/") or not os.path.isfile(path):
            continue
        with open(path, "rb") as f:
            data = f.read()
        if b"\0" in data[:8192]:
            continue
        lines = data.decode("utf-8", "replace").split("\n")
        hits += scan_text(path, notes(lines) if path.startswith("dicts/") else lines, checks)
    return hits


def scan_paths(paths):
    return [f"{p}: stray-path: added path" for p in paths if re.search(r"(^|/)-|\s", p)]


def git(*args):
    r = subprocess.run(["git", *args], capture_output=True, text=True)
    if r.returncode:
        sys.exit(f"git {' '.join(args)}: {r.stderr.strip()}")
    return r.stdout


# What the self-test looks for, put together here so that this file holds no hit of its own.
ASKED = "as " + "requested"
HOME_PATH = "/Us" + "ers/someone/x"


def self_test():
    checks = {k: re.compile(v, re.I) for k, v in BUILTIN.items()}
    diff = (f"+++ b/a.md\n@@ -1,0 +3,3 @@\n+ok line\n+{ASKED}, the rows\n+see {HOME_PATH}\n"
            "+++ b/dicts/user.tsv\n@@ -0,0 +1 @@\n+user dictionary rows\n")
    hits = scan_diff(diff, checks)
    assert hits == [f"a.md:4: instruction: {ASKED}, the rows", f"a.md:5: abs-path: see {HOME_PATH}"], hits
    assert not checks["abs-path"].search("$tmp/home/Library/Caches")
    assert scan_paths(["tools/a.py", "--in", "a b.txt"]) == ["--in: stray-path: added path",
                                                              "a b.txt: stray-path: added path"]
    table = ["#! layer=words", f"# {ASKED}, x", "key\tko\tnote", f"{ASKED}\ta\tLEX-1", f"b\tc\t{ASKED}",
             f"{ASKED}\td\tn\t// see {HOME_PATH}"]
    hits = scan_text("dicts/a.tsv", notes(table), checks)
    assert hits == [f"dicts/a.tsv:2: instruction: # {ASKED}, x", f"dicts/a.tsv:5: instruction: {ASKED}",
                    f"dicts/a.tsv:6: abs-path: see {HOME_PATH}"], hits
    here = os.getcwd()
    with tempfile.TemporaryDirectory() as root:
        os.chdir(root)
        try:
            git("init", "-q")
            for path, data in (("a.md", f"ok\n{ASKED}\n"), ("b.bin", f"\0{ASKED}\n"), ("c.md", f"{ASKED}\n"),
                               ("third_party/d.md", f"{ASKED}\n")):
                os.makedirs(os.path.dirname(path) or ".", exist_ok=True)
                with open(path, "wb") as f:
                    f.write(data.encode())
            git("add", "a.md", "b.bin", "third_party/d.md")
            hits = scan_tree([], checks)
        finally:
            os.chdir(here)
    assert hits == [f"a.md:2: instruction: {ASKED}"], hits
    print("self-test ok")
    return 0


def main(argv):
    if argv[:1] == ["--self-test"]:
        return self_test()
    if argv[:1] == ["--all"] and not any(a.startswith("-") for a in argv[1:]):
        checks = patterns()
        del checks["middle-dot"]
        os.chdir(git("rev-parse", "--show-toplevel").strip())
        hits = scan_tree(argv[1:], checks)
        for h in hits:
            print(h)
        print(f"hygiene: {len(hits)} hits")
        return 1 if hits else 0
    if len(argv) != 1 or argv[0].startswith("-"):
        print(__doc__.strip(), file=sys.stderr)
        return 2
    base, checks = argv[0], patterns()
    hits = scan_diff(git("diff", "-U0", base), checks)
    added = git("diff", "--name-only", "--diff-filter=A", base).split("\n")
    added += git("ls-files", "--others", "--exclude-standard").split("\n")
    hits += scan_paths([p for p in added if p])
    for sha in git("rev-list", f"{base}..HEAD").split():
        for line in git("log", "-1", "--format=%B", sha).split("\n"):
            for name, rx in checks.items():
                if name != "middle-dot" and rx.search(line):
                    hits.append(f"commit {sha[:10]}: {name}: {line.strip()[:100]}")
    for h in hits:
        print(h)
    print(f"hygiene: {len(hits)} hits")
    return 1 if hits else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
