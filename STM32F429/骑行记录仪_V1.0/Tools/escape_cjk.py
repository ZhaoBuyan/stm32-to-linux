"""Escape non-ASCII characters inside C string literals as octal bytes.

ARM Compiler 5 reads sources in the Windows ANSI codepage, so a UTF-8 Chinese
string literal breaks the parser. Escaping the bytes keeps the exact UTF-8
content (the bitmap font lookup needs UTF-8) while the source stays ASCII.

Comments are left untouched.
"""
from __future__ import annotations

import io
import os
import sys

TARGETS = [
    "App/app_controller.c",
    "Services/ui/ui.c",
    "Services/ui/ui.h",
    "App/crash_detect.c",
]


def convert(text: str) -> str:
    out = []
    i = 0
    n = len(text)
    state = "code"  # code | line | block | str | chr

    while i < n:
        c = text[i]
        nxt = text[i + 1] if i + 1 < n else ""

        if state == "code":
            if c == "/" and nxt == "/":
                state = "line"
                out.append("//")
                i += 2
                continue
            if c == "/" and nxt == "*":
                state = "block"
                out.append("/*")
                i += 2
                continue
            if c == '"':
                state = "str"
                out.append(c)
                i += 1
                continue
            if c == "'":
                state = "chr"
                out.append(c)
                i += 1
                continue
            out.append(c)
            i += 1
            continue

        if state == "line":
            out.append(c)
            if c == "\n":
                state = "code"
            i += 1
            continue

        if state == "block":
            out.append(c)
            if c == "*" and nxt == "/":
                out.append("/")
                i += 2
                state = "code"
                continue
            i += 1
            continue

        # string or character literal
        if c == "\\":
            out.append(c)
            if i + 1 < n:
                out.append(text[i + 1])
            i += 2
            continue
        if (state == "str" and c == '"') or (state == "chr" and c == "'"):
            out.append(c)
            state = "code"
            i += 1
            continue
        if ord(c) > 0x7F:
            out.append("".join("\\%03o" % b for b in c.encode("utf-8")))
        else:
            out.append(c)
        i += 1

    return "".join(out)


def main() -> None:
    root = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
    for rel in TARGETS:
        path = os.path.join(root, rel)
        if not os.path.exists(path):
            continue
        text = io.open(path, encoding="utf-8").read()
        converted = convert(text)
        if converted != text:
            io.open(path, "w", encoding="utf-8", newline="\n").write(converted)
            print("escaped", rel)
        else:
            print("clean  ", rel)


if __name__ == "__main__":
    main()
