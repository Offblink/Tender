#!/usr/bin/env python3
"""Generate qml/Metro.qml from Metro.css shared/tokens.css.

Metro.css is the single source of truth for design tokens; this script keeps
the QML singleton in sync. Run after Metro.css token changes:

    python tools/gen_metro_qml.py

check_tokens.py verifies the tracked qml/Metro.qml matches this output.
"""
from __future__ import annotations

import argparse
import json
import re
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
DEFAULT_TOKENS = Path(
    r"C:\Users\37549\Desktop\Vibe Coding\useful\Design\Metro.css\shared\tokens.css"
)
DEFAULT_OUT = ROOT / "qml" / "Metro.qml"
DEFAULT_CPP_OUT = ROOT / "src" / "core" / "MetroTokens.h"

BRIGHT_ACCENTS = {"amber", "cyan", "lime", "teal"}
TYPE_WEIGHTS = {
    "display": 200,
    "title": 300,
    "subtitle": 300,
    "body": 400,
    "caption": 400,
}
TYPE_NAMES = ["display", "title", "subtitle", "body", "caption"]
NEUTRAL_HEX = ["ink", "paper", "chrome", "chrome2", "line", "muted"]
NEUTRAL_RGBA = ["hover", "press", "scrim"]


def _rgba_to_argb(value: str) -> str:
    m = re.match(
        r"rgba?\(\s*(\d+)\s*,\s*(\d+)\s*,\s*(\d+)\s*(?:,\s*([0-9.]+)\s*)?\)", value
    )
    if not m:
        raise SystemExit(f"unsupported colour value: {value!r}")
    r, g, b = (int(m.group(i)) for i in (1, 2, 3))
    a = float(m.group(4)) if m.group(4) is not None else 1.0
    alpha = max(0, min(255, round(a * 255)))
    return f"#{alpha:02X}{r:02X}{g:02X}{b:02X}"


def _parse_curve(value: str) -> list[float]:
    m = re.search(r"cubic-bezier\(([^)]+)\)", value)
    if not m:
        raise SystemExit(f"unsupported easing value: {value!r}")
    nums = [float(x) for x in m.group(1).split(",")]
    if len(nums) != 4:
        raise SystemExit(f"cubic-bezier needs 4 numbers: {value!r}")
    return nums


def parse_tokens(css: str) -> dict:
    def var(name: str) -> str:
        m = re.search(rf"--mtr-{re.escape(name)}\s*:\s*([^;]+);", css)
        if not m:
            raise SystemExit(f"missing token --mtr-{name}")
        return m.group(1).strip()

    start = css.find("Accent palette")
    end = css.find("Neutrals", start)
    if start < 0 or end < 0:
        raise SystemExit("missing Accent palette / Neutrals sections")
    accents = dict(
        re.findall(r"--mtr-([a-z]+)\s*:\s*(#[0-9A-Fa-f]{6})\s*;", css[start:end])
    )
    if len(accents) != 20:
        raise SystemExit(f"expected 20 accent colours, got {len(accents)}")

    type_ramp = {}
    for name in TYPE_NAMES:
        size = int(var(name).replace("px", ""))
        line_height = int(var(f"{name}-lh").replace("px", ""))
        tracking_em = var(f"{name}-tr")
        letter_spacing = 0.0
        if tracking_em.endswith("em"):
            letter_spacing = round(float(tracking_em[:-2]) * size, 2)
        type_ramp[name] = {
            "size": size,
            "lineHeight": line_height,
            "weight": TYPE_WEIGHTS[name],
            "letterSpacing": letter_spacing,
        }

    return {
        "accents": accents,
        "onAccents": {
            k: "#000000" if k in BRIGHT_ACCENTS else "#FFFFFF" for k in accents
        },
        "neutrals": {
            **{k: var(k) for k in NEUTRAL_HEX},
            **{k: _rgba_to_argb(var(k)) for k in NEUTRAL_RGBA},
        },
        "type": type_ramp,
        "grid": {
            "unit": int(var("unit").replace("px", "")),
            "gutter": int(var("gutter").replace("px", "")),
            "tile": int(var("tile").replace("px", "")),
            "tileWide": int(var("tile-wide").replace("px", "")),
            "tileLarge": int(var("tile-large").replace("px", "")),
            "margin": int(var("margin").replace("px", "")),
        },
        "motion": {
            **{k: int(var(k).replace("ms", "")) for k in ["quick", "fast", "normal", "slow", "flip"]},
        },
        "curves": {
            "main": _parse_curve(var("curve")),
            "out": _parse_curve(var("curve-out")),
            "in": _parse_curve(var("curve-in")),
        },
    }


def _js_map(data: dict, indent: str = "        ") -> str:
    lines = ["({" ]
    for k, v in data.items():
        lines.append(f"{indent}{json.dumps(k)}: {json.dumps(v, ensure_ascii=True)},")
    lines.append("    })")
    return "\n".join(lines)


def generate(css_text: str) -> str:
    t = parse_tokens(css_text)
    n = t["neutrals"]
    type_lines = []
    for name in TYPE_NAMES:
        type_lines.append(f'        "{name}": {json.dumps(t["type"][name])},')
    out = f"""// AUTO-GENERATED FILE — do not edit by hand.
// Source: Metro.css/shared/tokens.css
// Regenerate: python tools/gen_metro_qml.py
pragma Singleton
import QtQuick

QtObject {{
    readonly property var accent: {_js_map(t["accents"])}
    readonly property var onAccent: {_js_map(t["onAccents"])}

    readonly property color ink: "{n["ink"]}"
    readonly property color paper: "{n["paper"]}"
    readonly property color chrome: "{n["chrome"]}"
    readonly property color chrome2: "{n["chrome2"]}"
    readonly property color line: "{n["line"]}"
    readonly property color muted: "{n["muted"]}"
    readonly property color hover: "{n["hover"]}"
    readonly property color press: "{n["press"]}"
    readonly property color scrim: "{n["scrim"]}"

    readonly property var type: ({{
{chr(10).join(type_lines)}
    }})
    readonly property var grid: {json.dumps(t["grid"], indent=8).replace(chr(10), chr(10) + "        ")}
    readonly property var motion: {json.dumps(t["motion"], indent=8).replace(chr(10), chr(10) + "        ")}

    readonly property var curveMain: {json.dumps(t["curves"]["main"])}
    readonly property var curveOut: {json.dumps(t["curves"]["out"])}
    readonly property var curveIn: {json.dumps(t["curves"]["in"])}

    readonly property string fontFamily: "Segoe UI"
    readonly property string fontFamilyLight: "Segoe UI Light"

    function accentColor(name) {{
        return accent[name] !== undefined ? accent[name] : accent["cobalt"]
    }}
    function onAccentColor(name) {{
        return onAccent[name] !== undefined ? onAccent[name] : "#FFFFFF"
    }}
}}
"""
    return out


def generate_cpp(css_text: str) -> str:
    t = parse_tokens(css_text)
    rows = [
        f'        {{"{name}", "{color}", "{t["onAccents"][name]}"}},'
        for name, color in t["accents"].items()
    ]
    body = "\n".join(rows)
    return f"""// AUTO-GENERATED FILE — do not edit by hand.
// Source: Metro.css/shared/tokens.css
// Regenerate: python tools/gen_metro_qml.py
#pragma once

#include <QString>
#include <QVector>

namespace metrotokens {{

struct AccentToken {{
    const char *name;
    const char *color;
    const char *onAccent;
}};

inline const QVector<AccentToken> &accents()
{{
    static const QVector<AccentToken> list = {{
{body}
    }};
    return list;
}}

inline QString colorFor(const QString &name)
{{
    for (const AccentToken &a : accents()) {{
        if (name == QLatin1String(a.name))
            return QString::fromLatin1(a.color);
    }}
    for (const AccentToken &a : accents()) {{
        if (QLatin1String("cobalt") == QLatin1String(a.name))
            return QString::fromLatin1(a.color);
    }}
    return QStringLiteral("#0050EF");
}}

inline QString onAccentFor(const QString &name)
{{
    for (const AccentToken &a : accents()) {{
        if (name == QLatin1String(a.name))
            return QString::fromLatin1(a.onAccent);
    }}
    return QStringLiteral("#FFFFFF");
}}

}} // namespace metrotokens
"""


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--tokens", default=str(DEFAULT_TOKENS))
    parser.add_argument("--out", default=str(DEFAULT_OUT))
    parser.add_argument("--cpp-out", default=str(DEFAULT_CPP_OUT))
    args = parser.parse_args()
    css = Path(args.tokens).read_text(encoding="utf-8")
    out_path = Path(args.out)
    out_path.parent.mkdir(parents=True, exist_ok=True)
    with out_path.open("w", encoding="utf-8", newline="\n") as fh:
        fh.write(generate(css))
    cpp_path = Path(args.cpp_out)
    cpp_path.parent.mkdir(parents=True, exist_ok=True)
    with cpp_path.open("w", encoding="utf-8", newline="\n") as fh:
        fh.write(generate_cpp(css))
    print(f"wrote {out_path}")
    print(f"wrote {cpp_path}")


if __name__ == "__main__":
    main()
