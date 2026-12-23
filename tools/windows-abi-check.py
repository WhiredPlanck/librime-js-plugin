#!/usr/bin/env python3
"""Check plugin object files against the symbols rime.dll exports.

The Windows test links the plugin's objects against rime.lib. A Linux build
links against the complete Linux library, so a call to an unexported member is
invisible locally and only fails in the Windows job. This check reads the
undefined rime:: references in the built objects and compares their class and
method names with an export manifest taken from a Windows rime.dll.
"""

import argparse
import re
import shutil
import subprocess
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
DEFAULT_EXPORTS = HERE / "windows-exports.txt"

# Same-name overloads need an explicit signature check because the manifest
# stores class::method names, not full C++ signatures.
FORBIDDEN = [
    re.compile(r"rime::Ticket::Ticket\(.*rime::Schema\s*\*"),
]

# The guarded implementation in compat only uses this on non-Windows. The
# manifest still has to allow the Linux object that contains the other arm.
ALLOWED_MISSING = {"rime::Schema::Schema"}


def function_name(demangled):
    """Reduce a demangled declaration to class::method, ignoring return type."""
    head = demangled.split("(", 1)[0].strip()
    match = re.search(
        r"([A-Za-z_]\w*(?:::[A-Za-z_]\w*)+)\s*(?:<[^()]*>)?$", head)
    return match.group(1) if match else None


def run(command, input_text=None):
    command = [str(argument) for argument in command]
    result = subprocess.run(command,
                            input=input_text,
                            text=True,
                            capture_output=True)
    if result.returncode:
        sys.stderr.write(result.stderr)
        raise SystemExit(f"windows-abi-check: command failed: {' '.join(command)}")
    return result.stdout


def write_exports(dll, output):
    names = []
    for line in run(["llvm-readobj", "--coff-exports", dll]).splitlines():
        if line.strip().startswith("Name:"):
            names.append(line.split("Name:", 1)[1].strip())
    demangled = run(["llvm-undname"], "\n".join(names))
    keys = {function_name(line) for line in demangled.splitlines()
            if "rime::" in line}
    keys.discard(None)
    output.write_text("# Exports of rime.dll used by the Windows CI build.\n" +
                      "\n".join(sorted(keys)) + "\n")


def read_exports(path):
    exports = set()
    for line in path.read_text().splitlines():
        line = line.strip()
        if line and not line.startswith("#"):
            exports.add(line)
    return exports


def check_object(path, exports):
    failures = []
    out = run(["nm", "-u", "-C", path])
    for line in out.splitlines():
        if " U " not in line:
            continue
        symbol = line.split(" U ", 1)[1].strip()
        name = function_name(symbol)
        if not name or not name.startswith("rime::"):
            continue
        if name.startswith("rime::js::"):
            continue
        if symbol.startswith(("vtable for ", "typeinfo for ", "VTT for ")):
            continue
        if any(pattern.search(symbol) for pattern in FORBIDDEN):
            failures.append((name, symbol))
        elif (name == "rime::Config::SetString" and
              "char const*" not in symbol):
            failures.append((name, symbol))
        elif name not in exports and name not in ALLOWED_MISSING:
            failures.append((name, symbol))
    return failures


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--exports", type=Path, default=DEFAULT_EXPORTS)
    parser.add_argument("--write-exports", metavar="RIME_DLL", type=Path)
    parser.add_argument("objects", nargs="*", type=Path)
    args = parser.parse_args()

    if args.write_exports:
        write_exports(args.write_exports, args.exports)
        return 0

    if not args.objects:
        parser.error("give at least one object file")

    exports = read_exports(args.exports)
    failed = False
    for path in args.objects:
        for name, symbol in check_object(path, exports):
            failed = True
            print(f"windows-abi-check: {path}: {name} is not exported by "
                  f"rime.dll\n  {symbol}", file=sys.stderr)
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
