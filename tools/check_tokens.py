#!/usr/bin/env python3
"""Verify qml/Metro.qml and src/core/MetroTokens.h match Metro.css tokens."""
from __future__ import annotations

import argparse
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from gen_metro_qml import (  # noqa: E402
    DEFAULT_CPP_OUT,
    DEFAULT_OUT,
    DEFAULT_TOKENS,
    generate,
    generate_cpp,
)


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--tokens", default=str(DEFAULT_TOKENS))
    parser.add_argument("--out", default=str(DEFAULT_OUT))
    parser.add_argument("--cpp-out", default=str(DEFAULT_CPP_OUT))
    args = parser.parse_args()
    css = Path(args.tokens).read_text(encoding="utf-8")
    expected_qml = generate(css)
    expected_cpp = generate_cpp(css)
    actual_qml = Path(args.out).read_text(encoding="utf-8")
    actual_cpp = Path(args.cpp_out).read_text(encoding="utf-8")
    ok = True
    if actual_qml.replace("\r\n", "\n") != expected_qml:
        print("Metro.qml is OUT OF SYNC with Metro.css tokens.", file=sys.stderr)
        ok = False
    if actual_cpp.replace("\r\n", "\n") != expected_cpp:
        print("MetroTokens.h is OUT OF SYNC with Metro.css tokens.", file=sys.stderr)
        ok = False
    if not ok:
        print("Run: python tools/gen_metro_qml.py", file=sys.stderr)
        return 1
    print("Metro.qml and MetroTokens.h in sync with Metro.css tokens")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
