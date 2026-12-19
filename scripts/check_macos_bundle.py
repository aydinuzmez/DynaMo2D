#!/usr/bin/env python3
"""Check arm64 bundle contents for host-specific Mach-O load paths."""

import argparse
from pathlib import Path
import plistlib
import re
import subprocess
import sys


def inspect(tool, path, *options):
    return subprocess.check_output([tool, *options, path], text=True, stderr=subprocess.STDOUT)


def inside_bundle(value, loader, executable, bundle):
    token, _, suffix = value.partition("/")
    root = {"@loader_path": loader, "@executable_path": executable}.get(token)
    return root is not None and (root / suffix).resolve().is_relative_to(bundle)


def check(bundle):
    contents = bundle / "Contents"
    with (contents / "Info.plist").open("rb") as stream:
        metadata = plistlib.load(stream)
    executable = metadata["CFBundleExecutable"]
    if not executable or Path(executable).name != executable or executable in {".", ".."}:
        raise ValueError("Invalid CFBundleExecutable")
    main = contents / "MacOS" / executable
    if not main.is_file() or not main.resolve().is_relative_to(bundle):
        raise ValueError("Bundle executable is missing or points outside the bundle")

    problems = []
    binaries = 0
    for path in sorted(bundle.rglob("*")):
        relative = path.relative_to(bundle)
        if path.is_symlink():
            if not path.exists() or not path.resolve().is_relative_to(bundle):
                problems.append(f"{relative}: broken or external symlink")
            continue
        if not path.is_file() or "Mach-O" not in inspect("/usr/bin/file", path, "-b"):
            continue
        binaries += 1
        if "arm64" not in inspect("/usr/bin/lipo", path, "-archs").split():
            problems.append(f"{relative}: no ARM64 slice")
            continue
        for line in inspect("/usr/bin/otool", path, "-arch", "arm64", "-L").splitlines():
            match = re.match(r"\s+(.+) \(compatibility version ", line)
            if match:
                dependency = match[1]
                if (dependency.startswith(("/System/Library/", "/usr/lib/"))
                        and ".." not in Path(dependency).parts):
                    continue
                if dependency.startswith("@rpath/") and ".." not in Path(dependency).parts:
                    continue
                if not inside_bundle(dependency, path.parent, main.parent, bundle):
                    problems.append(f"{relative}: nonportable dependency {dependency}")
        commands = inspect("/usr/bin/otool", path, "-arch", "arm64", "-l")
        for runpath in re.findall(r"cmd LC_RPATH\s+cmdsize \d+\s+path (.+) \(offset \d+\)", commands):
            if not inside_bundle(runpath, path.parent, main.parent, bundle):
                problems.append(f"{relative}: nonportable runpath {runpath}")
    if "Mach-O" not in inspect("/usr/bin/file", main.resolve(), "-b"):
        problems.append("Bundle executable is not Mach-O")
    return binaries, problems


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("bundle", type=Path)
    args = parser.parse_args()
    try:
        binaries, problems = check(args.bundle.resolve())
    except (OSError, ValueError, KeyError, subprocess.CalledProcessError) as error:
        print(f"Bundle preflight error: {error}", file=sys.stderr)
        return 1
    for problem in problems:
        print(problem, file=sys.stderr)
    print(f"Bundle load-path preflight: {binaries} Mach-O files, {len(problems)} findings")
    return int(bool(problems))


if __name__ == "__main__":
    sys.exit(main())
