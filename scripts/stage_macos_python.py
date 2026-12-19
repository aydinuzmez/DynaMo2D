#!/usr/bin/env python3
"""Stage a local macOS editor bundle with its matching CPython framework."""

import argparse
import os
from pathlib import Path
import plistlib
import re
import shutil
import subprocess
import tempfile

from check_macos_bundle import check, inspect


def run(tool, *args):
    subprocess.run([tool, *args], check=True)


def dependencies(path):
    output = inspect("/usr/bin/otool", path, "-arch", "arm64", "-L")
    return re.findall(r"^\s+(.+) \(compatibility version ", output, re.MULTILINE)


def stage(source, framework, destination):
    runtime = framework / "Python"
    identity = inspect("/usr/bin/otool", runtime, "-arch", "arm64", "-D").splitlines()[-1]
    with (source / "Contents/Info.plist").open("rb") as stream:
        executable = plistlib.load(stream)["CFBundleExecutable"]
    if Path(executable).name != executable or executable in {"", ".", ".."}:
        raise ValueError("Invalid bundle executable name")
    source_main = source / "Contents/MacOS" / executable
    if any(path.is_symlink() for path in (source_main, source_main.parent, source_main.parent.parent)):
        raise ValueError("Expected a regular editor executable in Contents/MacOS")
    for path in source.rglob("*"):
        if path.is_symlink() and (not path.exists() or not path.resolve().is_relative_to(source)):
            raise ValueError(f"Source bundle contains a broken or external symlink: {path.relative_to(source)}")
    if identity not in dependencies(source / "Contents/MacOS" / executable):
        raise ValueError("Editor does not link against the selected Python framework")
    stdlib = framework / "lib" / f"python{framework.name}"
    if not (stdlib / "encodings/__init__.py").is_file() or not (stdlib / "LICENSE.txt").is_file():
        raise ValueError("Expected the versioned standard library and CPython license")

    with tempfile.TemporaryDirectory(prefix=".dynamo-stage-", dir=destination.parent) as scratch:
        app = Path(scratch) / destination.name
        shutil.copytree(source, app, symlinks=True)
        main = app / "Contents/MacOS" / executable
        home = app / "Contents/Resources/DynaMoPython"
        target_stdlib = home / "lib" / stdlib.name
        shutil.copytree(stdlib, target_stdlib, symlinks=True,
                        ignore=shutil.ignore_patterns("site-packages", "__pycache__", "*.pyc", "config-*-darwin"))
        for path in target_stdlib.rglob("*"):
            if path.is_symlink():
                raise ValueError(f"Unexpected symlink in staged Python library: {path.relative_to(home)}")
        shutil.copy2(runtime, home / "Python")
        binaries = [main, home / "Python", *sorted(target_stdlib.glob("lib-dynload/*.so"))]
        inspected = set()
        while binaries:
            binary = binaries.pop()
            if binary in inspected:
                continue
            inspected.add(binary)
            for dependency in dependencies(binary):
                if dependency == identity:
                    target = home / "Python"
                elif dependency.startswith(str(framework) + "/"):
                    original = Path(dependency).resolve(strict=True)
                    relative = original.relative_to(framework)
                    target = home / relative
                    if not target.exists():
                        target.parent.mkdir(parents=True, exist_ok=True)
                        shutil.copy2(original, target)
                        resources = original.parent / "Resources"
                        if any(part.endswith(".framework") for part in relative.parts) and resources.is_dir():
                            shutil.copytree(resources, target.parent / "Resources", symlinks=True)
                            if original.name in {"Tcl", "Tk"} and (resources / "Scripts").is_dir():
                                library = app / "Contents/lib" / (original.name.lower() + original.parent.name)
                                library.parent.mkdir(exist_ok=True)
                                library.symlink_to(os.path.relpath(target.parent / "Resources/Scripts", library.parent))
                            for notice in original.parent.glob("*icense*"):
                                if notice.is_file() and not notice.is_symlink():
                                    shutil.copy2(notice, target.parent / notice.name)
                        binaries.append(target)
                else:
                    continue
                if target == binary:
                    run("/usr/bin/install_name_tool", "-id", f"@rpath/{binary.name}", binary)
                else:
                    load_path = "@loader_path/" + os.path.relpath(target, binary.parent)
                    run("/usr/bin/install_name_tool", "-change", dependency, load_path, binary)
        main_commands = inspect("/usr/bin/otool", main, "-arch", "arm64", "-l")
        framework_search = str(framework.parents[2])
        runpaths = re.findall(r"cmd LC_RPATH\s+cmdsize \d+\s+path (.+) \(offset \d+\)", main_commands)
        if framework_search in runpaths:
            run("/usr/bin/install_name_tool", "-delete_rpath", framework_search, main)
        count, problems = check(app)
        if problems:
            raise ValueError("\n".join(problems))
        for binary in sorted(inspected - {main}):
            run("/usr/bin/codesign", "--force", "--sign", "-", binary)
        run("/usr/bin/codesign", "--force", "--sign", "-", app)
        run("/usr/bin/codesign", "--verify", "--deep", "--strict", app)
        if destination.exists() or destination.is_symlink():
            raise ValueError("Destination already exists")
        app.rename(destination)
        print(f"Staged {count} ARM64-audited Mach-O files in {destination}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source", type=lambda p: Path(p).resolve(strict=True))
    parser.add_argument("framework_version", type=lambda p: Path(p).resolve(strict=True))
    parser.add_argument("destination", type=Path)
    args = parser.parse_args()
    destination = args.destination.parent.resolve(strict=True) / args.destination.name
    if destination.suffix != ".app" or destination.exists() or destination.is_symlink():
        parser.error("Destination must be a new .app path")
    if destination.is_relative_to(args.source):
        parser.error("Destination must be outside the source bundle")
    try:
        stage(args.source, args.framework_version, destination)
    except (OSError, RuntimeError, ValueError, KeyError, subprocess.CalledProcessError) as error:
        parser.exit(1, f"Staging failed: {error}\n")


if __name__ == "__main__":
    main()
