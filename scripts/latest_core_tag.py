#!/usr/bin/env python3
"""Prints the newest Wiistero core release tag from the tags on stdin (git ls-remote --tags output or bare tag names).

    git ls-remote --tags --refs <core url> | python3 scripts/latest_core_tag.py [--stable]

Same grammar and ordering as the core's scripts/wiistero_version.py (docs/reference/versioning.md in the core repository):
v<trystero-version><stage><N>, stages a < b < rc < r. Tags with a -pK platform patch suffix are platform-repository tags
and are ignored here: the core has none. --stable ignores the a/b/rc pre-releases.
"""
import re
import sys

ORDER = {"a": 0, "b": 1, "rc": 2, "r": 3}
TAG = re.compile(r"^v(\d+)\.(\d+)\.(\d+)(a|b|rc|r)(\d+)$")


def main():
    stable_only = "--stable" in sys.argv[1:]
    best = None
    for token in sys.stdin.read().split():
        tag = token.rsplit("refs/tags/", 1)[-1]
        m = TAG.match(tag)
        if not m or (stable_only and m[4] != "r"):
            continue
        key = (int(m[1]), int(m[2]), int(m[3]), ORDER[m[4]], int(m[5]))
        if best is None or key > best[0]:
            best = (key, tag)
    print(best[1] if best else "")


if __name__ == "__main__":
    main()
