#!/usr/bin/env python3
"""Generate the embedded board description blob from boards.yaml."""

from pathlib import Path
import sys


def c_escape(line: str) -> str:
    return (
        line.replace("\\", "\\\\")
        .replace('"', '\\"')
        .replace("\t", "\\t")
        .replace("\r", "")
    )


def main() -> int:
    root = Path(__file__).resolve().parent.parent
    src = Path(sys.argv[1]) if len(sys.argv) > 1 else root / "boards.yaml"
    dst = Path(sys.argv[2]) if len(sys.argv) > 2 else root / "boards_data.h"

    lines = src.read_text(encoding="utf-8").splitlines(keepends=True)
    out = [
        "/* Generated from boards.yaml by tools/gen_board_data.py. Do not edit. */\n",
        "static const char *const boards_yaml_chunks[] = {\n",
    ]
    chunk = []
    chunk_len = 0
    for line in lines:
        escaped = c_escape(line)
        if chunk and chunk_len + len(escaped) > 3000:
            out.append("".join('"' + item + '"' for item in chunk) + ",\n")
            chunk = []
            chunk_len = 0
        chunk.append(escaped.replace("\n", "\\n"))
        chunk_len += len(escaped)
    if chunk:
        out.append("".join('"' + item + '"' for item in chunk) + ",\n")
    out.append("\tNULL\n};\n")
    dst.write_text("".join(out), encoding="utf-8")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
