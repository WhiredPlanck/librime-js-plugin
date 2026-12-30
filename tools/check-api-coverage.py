#!/usr/bin/env python3
"""Check that contrib/rime.d.ts and the bindings describe the same surface.

The declarations file is the contract a component author reads.  The bindings
are what a component actually gets.  This check compares the two name sets so a
name cannot be added, removed or renamed in only one of them.

It reads the hand-written tables in src/bindings/*.cc rather than compiling, so
it also runs on a machine without a configured librime build.
"""

from __future__ import annotations

import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
BINDINGS = ROOT / "src" / "bindings"
DTS = ROOT / "contrib" / "rime.d.ts"


def matching_brace(text: str, open_index: int) -> int:
    depth = 0
    for index in range(open_index, len(text)):
        if text[index] == "{":
            depth += 1
        elif text[index] == "}":
            depth -= 1
            if depth == 0:
                return index
    raise ValueError(f"unbalanced braces at {open_index}")


def function_body(source: str, name: str) -> str:
    """Return the body of a free function, not its declaration."""
    pattern = re.compile(r"\b\w[\w:<>]*\s+" + re.escape(name) + r"\s*\([^;{]*\)\s*\{")
    match = pattern.search(source)
    if not match:
        raise ValueError(f"cannot find the body of {name}()")
    start = source.index("{", match.end() - 1)
    end = matching_brace(source, start)
    return source[start + 1 : end]


def interface_members(block: str) -> set[str]:
    members: set[str] = set()
    for line in block.splitlines():
        line = line.strip()
        if not line or line.startswith(("//", "/*", "*")):
            continue
        match = re.match(r"(?:readonly\s+)?([A-Za-z_$][\w$]*)\s*(\??\s*[:(])", line)
        if match:
            members.add(match.group(1))
    return members


def read_declarations() -> tuple[set[str], dict[str, set[str]]]:
    text = DTS.read_text(encoding="utf-8")
    start = text.index('declare module "rime" {')
    end = matching_brace(text, start)
    body = text[start + 1 : end]

    interfaces: dict[str, set[str]] = {}
    for match in re.finditer(
        r"export interface (\w+)(?:\s+extends\s+\w+)?\s*\{", body
    ):
        open_index = body.index("{", match.end() - 1)
        close_index = matching_brace(body, open_index)
        interfaces[match.group(1)] = interface_members(
            body[open_index + 1 : close_index]
        )

    runtime = set(re.findall(r"export const (\w+)", body))
    runtime |= set(re.findall(r"export function (\w+)", body))
    return runtime, interfaces


def read_bindings() -> tuple[set[str], dict[str, set[str]], dict[str, str]]:
    files = {
        path: path.read_text(encoding="utf-8")
        for path in sorted(BINDINGS.glob("*.cc"))
    }
    sources = "\n".join(files.values())

    module = BINDINGS / "rime_module.cc"
    module_text = module.read_text(encoding="utf-8")

    table = re.search(
        r"const ClassExport kClassExports\[\]\s*=\s*\{(.*?)\};",
        module_text,
        re.DOTALL,
    )
    if not table:
        raise ValueError("cannot find kClassExports")
    class_exports: dict[str, str] = {}
    for name, _key, register in re.findall(
        r'\{\s*"(\w+)"\s*,\s*"(\w+)"\s*,\s*&Classes::\w+\s*,\s*(\w+)\s*\}',
        table.group(1),
    ):
        class_exports[name] = register

    settings = re.search(
        r"for \(const char\* name :\s*\{(.*?)\}\)", module_text, re.DOTALL
    )
    if not settings:
        raise ValueError("cannot find the module's value exports")
    value_exports = set(re.findall(r'"(\w+)"', settings.group(1)))

    members: dict[str, set[str]] = {}
    for name, register in class_exports.items():
        body = function_body(sources, register)
        found = set(re.findall(r'\{\s*"([^"]+)"\s*,', body))
        if not found:
            # A few classes keep their tables beside the Register function in
            # the same file (Composition does this today).
            for path, text in files.items():
                if f"void {register}(" in text:
                    found = set(re.findall(r'\{\s*"([^"]+)"\s*,', text))
                    break
        # Some classes attach own properties in their Make* function instead of
        # a getter table.
        if name in ("Schema", "Engine"):
            for maker in ("Make" + name + "Object", "Make" + name):
                try:
                    body = function_body(sources, maker)
                    break
                except ValueError:
                    continue
            else:
                raise ValueError(f"cannot find a Make helper for {name}")
            found |= set(
                re.findall(
                    r'SetProperty\s*\(\s*ctx\s*,\s*object\.get\(\)\s*,\s*"([^"]+)"',
                    body,
                )
            )
        members[name] = found

    return set(class_exports) | value_exports, members, class_exports


def report(label: str, expected: set[str], actual: set[str]) -> bool:
    missing = sorted(expected - actual)
    extra = sorted(actual - expected)
    if not missing and not extra:
        return True
    if missing:
        print(f"{label}: missing from contrib/rime.d.ts: {', '.join(missing)}")
    if extra:
        print(f"{label}: in contrib/rime.d.ts but not in the bindings: {', '.join(extra)}")
    return False


def main() -> int:
    runtime_exports, interfaces = read_declarations()
    binding_exports, binding_members, class_exports = read_bindings()

    ok = report("module exports", binding_exports, runtime_exports)
    for name in sorted(class_exports):
        ok = report(
            f"class {name}",
            binding_members[name],
            interfaces.get(name, set()),
        ) and ok

    if not ok:
        print("\nUpdate contrib/rime.d.ts and doc/js-api.md together.")
        return 1

    print(
        f"api coverage ok: {len(binding_exports)} exports, "
        f"{sum(len(members) for members in binding_members.values())} members"
    )
    return 0


if __name__ == "__main__":
    sys.exit(main())