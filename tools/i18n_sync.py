#!/usr/bin/env python3
"""Check the Cinematic Clash translation dictionaries against the UI strings in the source.

Usage:  python tools/i18n_sync.py

Reports, per language file under package/SKSE/Plugins/CinematicClash/Languages:
  MISSING   - an English key used by the source has no translation (falls back to English)
  ORPHANED  - a dictionary key no longer used by the source (stale translation)
  PLACEHOLDER - the translation's {} placeholders differ from the English key

Exit code 1 when any MISSING or PLACEHOLDER problem exists; ORPHANED entries are warnings.
"""
from __future__ import annotations

import json
import pathlib
import re
import sys

ROOT = pathlib.Path(__file__).resolve().parent.parent
SETTINGS_CPP = ROOT / "src" / "Settings.cpp"
SETTINGS_H = ROOT / "src" / "Settings.h"
MENU_CPP = ROOT / "src" / "ClashMenu.cpp"
LANG_DIR = ROOT / "package" / "SKSE" / "Plugins" / "CinematicClash" / "Languages"

STRING = re.compile(r'"((?:[^"\\]|\\.)*)"')


def cpp_unescape(text: str) -> str:
    out = []
    i = 0
    escapes = {"n": "\n", "t": "\t", "r": "\r", '"': '"', "\\": "\\", "'": "'", "0": "\0"}
    while i < len(text):
        if text[i] == "\\" and i + 1 < len(text):
            out.append(escapes.get(text[i + 1], text[i + 1]))
            i += 2
        else:
            out.append(text[i])
            i += 1
    return "".join(out)


def literals(text: str) -> list[str]:
    return [cpp_unescape(m.group(1)) for m in STRING.finditer(text)]


def array_body(text: str, declaration: str) -> str:
    start = text.index(declaration)
    start = text.index("{", start)
    depth = 0
    for i in range(start, len(text)):
        if text[i] == "{":
            depth += 1
        elif text[i] == "}":
            depth -= 1
            if depth == 0:
                return text[start + 1 : i]
    raise ValueError(f"unterminated array: {declaration}")


def settings_keys() -> set[str]:
    text = SETTINGS_CPP.read_text(encoding="utf-8")
    keys: set[str] = set()
    for declaration in ("const Settings::Entry kEntries[]", "const Settings::FramingEntry kFramingEntries[]"):
        body = array_body(text, declaration)
        for line in body.splitlines():
            line = line.strip()
            if not line.startswith('{ "'):
                continue
            parts = literals(line)
            if len(parts) >= 3:
                keys.add(parts[-2])
                keys.add(parts[-1])
    header = SETTINGS_H.read_text(encoding="utf-8")
    keys.update(literals(array_body(header, "kSections{")))
    for match in re.finditer(r"constexpr const char\* (k\w+Choices)\[\] = \{([^}]*)\};", text):
        keys.update(literals(match.group(2)))
    return {k for k in keys if k}


def balanced_call(text: str, marker: str) -> list[str]:
    args: list[str] = []
    start = 0
    while True:
        at = text.find(marker, start)
        if at < 0:
            break
        i = at + len(marker)
        depth = 1
        quote = False
        escaped = False
        while i < len(text) and depth:
            c = text[i]
            if quote:
                if escaped:
                    escaped = False
                elif c == "\\":
                    escaped = True
                elif c == '"':
                    quote = False
            else:
                if c == '"':
                    quote = True
                elif c == "(":
                    depth += 1
                elif c == ")":
                    depth -= 1
            i += 1
        args.append(text[at + len(marker) : i - 1])
        start = i
    return args


def first_argument(arguments: str) -> str:
    depth = 0
    quote = False
    escaped = False
    for i, c in enumerate(arguments):
        if quote:
            if escaped:
                escaped = False
            elif c == "\\":
                escaped = True
            elif c == '"':
                quote = False
        elif c == '"':
            quote = True
        elif c == "(":
            depth += 1
        elif c == ")":
            depth -= 1
        elif c == "," and depth == 0:
            return arguments[:i]
    return arguments


def menu_keys() -> set[str]:
    text = MENU_CPP.read_text(encoding="utf-8")
    keys: set[str] = set()
    for marker in ("L10n::Tr(", "WidgetLabel("):
        for argument in balanced_call(text, marker):
            argument = first_argument(argument) if marker == "WidgetLabel(" else argument
            value = "".join(literals(argument))
            if value:
                keys.add(value)
    return keys


def placeholders(text: str) -> list[str]:
    return sorted(re.findall(r"\{[^{}]*\}", text))


def main() -> int:
    source_keys = settings_keys() | menu_keys()
    problems = 0
    print(f"source keys: {len(source_keys)}")
    for path in sorted(LANG_DIR.glob("*.json")):
        data = json.loads(path.read_text(encoding="utf-8-sig"))
        data.pop("$name", None)
        is_template = path.stem == "en"
        missing = sorted(k for k in source_keys if k not in data)
        orphaned = sorted(k for k in data if k not in source_keys)
        if is_template:
            filled = sorted(k for k, v in data.items() if isinstance(v, str) and v != "")
            print(f"\n{path.name}: {len(data)} entries, {len(missing)} missing, {len(orphaned)} orphaned, {len(filled)} non-empty (empty template expected)")
            for key in missing[:20]:
                print(f"  MISSING  {key}")
            if len(missing) > 20:
                print(f"  ... {len(missing) - 20} more")
            problems += len(missing)
            continue
        missing = sorted(k for k in source_keys if not data.get(k))
        bad = sorted(k for k, v in data.items() if isinstance(v, str) and placeholders(k) != placeholders(v))
        print(f"\n{path.name}: {len(data)} entries, {len(missing)} missing, {len(orphaned)} orphaned, {len(bad)} placeholder")
        for key in missing[:20]:
            print(f"  MISSING  {key}")
        if len(missing) > 20:
            print(f"  ... {len(missing) - 20} more")
        for key in orphaned[:20]:
            print(f"  ORPHANED {key}")
        if len(orphaned) > 20:
            print(f"  ... {len(orphaned) - 20} more")
        for key in bad[:20]:
            print(f"  PLACEHOLDER {key}")
        problems += len(missing) + len(bad)
    if problems:
        print(f"\nFAILED: {problems} blocking problem(s)")
        return 1
    print("\nOK")
    return 0


if __name__ == "__main__":
    sys.exit(main())
