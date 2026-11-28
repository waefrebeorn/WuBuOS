#!/usr/bin/env python3
"""link_line_audit.py -- a rule that DEPENDS on a source must LINK it.

The failure this exists to catch, seen for real in this tree: test_wubu_aur listed $(RT)/wubu_utf8.c as a
prerequisite but its compile line never named it, so the target failed with an undefined reference far
from the recipe. The same shape appeared when a dedupe stripped the token from the link line while the
prerequisite kept it -- the rule still "looked right".

A prerequisite list and a command line are DIFFERENT SCOPES. This audit reads both and compares them per
RULE (not per line, which is the mistake that produced the breakage in the first place):

  * every $(RT)/<name>.c or src/**/<name>.c in a rule's prerequisites must appear in one of that rule's
    recipe lines, unless the recipe uses $^ / $+ (which expand the prerequisites themselves);
  * a prerequisite appearing twice in one rule is reported (duplicates produce "multiple definition").
"""
import pathlib
import re
import sys

ROOT = pathlib.Path(__file__).resolve().parent.parent
FILES = ["mk/tests.mk", "mk/targets.mk", "mk/objects.mk"]
SRC = re.compile(r"\$\((?:RT|GUI|KERNEL|APPS|COMP|JIT|HOSTED|CACHE|SPELLS)\)/[A-Za-z0-9_/]+\.c")


def rules(text):
    lines = text.split("\n")
    # A RULE has a colon that is not part of an assignment. `RT_ALWAYS := ...` is a variable, and
    # treating it as a rule produced three false positives in the first run -- the audit must not
    # accuse a makefile of a defect that is really its own parser.
    def is_rule(l):
        if not l or l[0].isspace() or l.lstrip().startswith("#"):
            return False
        head = l.split(":", 1)[0]
        if ":=" in l or "?=" in l or "+=" in l:
            return False
        if ":" not in l:
            return False
        return "=" not in head
    starts = [i for i, l in enumerate(lines) if is_rule(l)]
    for a, b in zip(starts, starts[1:] + [len(lines)]):
        yield a + 1, lines[a], lines[a + 1:b]


def allowlist():
    path = ROOT / "tools/link_line_allowlist.txt"
    out = {}
    if path.exists():
        for line in path.read_text().splitlines():
            line = line.split("#", 1)[0].strip()
            if not line:
                continue
            parts = line.split()
            if len(parts) >= 2:
                out[parts[1]] = line   # key: the dependency token
    return out


def main():
    allowed = allowlist()
    problems = []
    for f in FILES:
        path = ROOT / f
        if not path.exists():
            continue
        for line_no, head, body in rules(path.read_text()):
            if ":" not in head:
                continue
            prereq = head.split(":", 1)[1].split("#", 1)[0]
            deps = SRC.findall(prereq)
            if not deps:
                continue
            recipe = [l for l in body if l.startswith("\t")]
            joined = "\n".join(recipe)
            for d in set(deps):
                if deps.count(d) > 1:
                    problems.append(f"{f}:{line_no} {d} listed twice in the prerequisites")
                if ("$^" in joined or "$+" in joined or "$<" in joined):
                    continue
                if d not in joined and d not in allowed:
                    problems.append(f"{f}:{line_no} depends on {d} but never links it")
    still = set()
    for f in FILES:
        path = ROOT / f
        if path.exists():
            for line_no, head, body in rules(path.read_text()):
                if ":" not in head:
                    continue
                deps = SRC.findall(head.split(":", 1)[1].split("#", 1)[0])
                recipe = "\n".join(l for l in body if l.startswith("\t"))
                for d in set(deps):
                    if d in allowed and (d not in recipe):
                        still.add(d)
    for d in allowed:
        if d not in still:
            problems.append(f"STALE allowlist entry: {d} no longer needs an exemption")
    if problems:
        for p in problems:
            print("  " + p)
        print(f"link_line_audit: {len(problems)} rule(s) whose recipe cannot build what they declare")
        return 1
    print("link_line_audit: every declared source reaches a link line")
    return 0


if __name__ == "__main__":
    sys.exit(main())
