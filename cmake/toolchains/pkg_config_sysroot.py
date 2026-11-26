#!/usr/bin/env python3
"""A small pkg-config for cross builds (decision 0071): answers from the .pc files in a sysroot.

CMake's FindPkgConfig needs a pkg-config to run, and SDL looks for libdrm and gbm through it.
Windows has none, so this answers the questions FindPkgConfig asks (--version, --exists,
--modversion, --variable=, --cflags*, --libs*) from <sysroot>/usr/lib/<arch>/pkgconfig and
<sysroot>/usr/share/pkgconfig, with every /usr path moved into the sysroot. The sysroot is
the TRACKER_PKG_SYSROOT environment variable.
"""

import os
import re
import sys
from pathlib import Path

VERSION = "0.29.2"


def sysroot():
    root = os.environ.get("TRACKER_PKG_SYSROOT", "")
    if not root:
        sys.exit("pkg-config: TRACKER_PKG_SYSROOT is not set")
    return Path(root)


def find_pc(name):
    root = sysroot()
    for d in sorted(root.glob("usr/lib/*/pkgconfig")) + [root / "usr/lib/pkgconfig", root / "usr/share/pkgconfig"]:
        f = d / f"{name}.pc"
        if f.is_file():
            return f
    return None


def parse(path):
    """The file's variables and fields, with ${var} expanded and /usr moved into the sysroot."""
    variables, fields = {}, {}

    def expand(text):
        for _ in range(10):
            new = re.sub(r"\$\{(\w+)\}", lambda m: variables.get(m.group(1), ""), text)
            if new == text:
                break
            text = new
        return text

    for raw in path.read_text(encoding="utf-8", errors="replace").splitlines():
        line = raw.split("#", 1)[0].strip()
        if not line:
            continue
        m = re.match(r"^([A-Za-z0-9_.]+)\s*=\s*(.*)$", line)
        if m and ":" not in line.split("=", 1)[0]:
            variables[m.group(1)] = expand(m.group(2).strip())
            continue
        m = re.match(r"^([A-Za-z0-9_.]+)\s*:\s*(.*)$", line)
        if m:
            fields[m.group(1)] = expand(m.group(2).strip())
    return variables, fields


def in_sysroot(token):
    """A flag or path, moved into the sysroot when it names one of the target's /usr paths."""
    root = str(sysroot()).replace("\\", "/")
    for flag in ("-I", "-L", ""):
        if token.startswith(flag + "/usr"):
            return flag + root + token[len(flag):]
    return token


def flags(fields, key):
    # Split first (the .pc files' own paths have no spaces), then move them into the sysroot.
    return [in_sysroot(t) for t in fields.get(key, "").split()]


def requirements(fields, static):
    """The module names in Requires (and Requires.private for --static), without versions."""
    text = fields.get("Requires", "") + ("," + fields.get("Requires.private", "") if static else "")
    names = []
    for part in text.split(","):
        words = re.split(r"\s+", part.strip())
        i = 0
        while i < len(words):
            w = re.split(r"[<>=!]", words[i], maxsplit=1)[0]
            if w and not re.match(r"^[0-9.]+$", w):
                names.append(w)
            if i + 1 < len(words) and re.match(r"^[<>=!]+$", words[i + 1]):
                i += 3  # "name >= 1.2"
            else:
                i += 1
    return names


def main(argv):
    opts = [a for a in argv if a.startswith("--")]
    # Modules, without any version condition ("libpipewire-0.3>=0.3.44" or "libpulse >= 5"):
    # the packages in the sysroot are chosen to meet them.
    words = [re.split(r"[<>=!]", a, maxsplit=1)[0].strip() for a in argv if not a.startswith("--")]
    mods = [w for w in words if w and not re.match(r"^[0-9.]+$", w)]
    if "--version" in opts:
        print(VERSION)
        return 0
    parsed = []
    for m in mods:
        pc = find_pc(m)
        if pc is None:
            if "--print-errors" in opts:
                print(f"Package {m} was not found in the pkg-config search path.", file=sys.stderr)
            return 1
        parsed.append(parse(pc))
    # The flags of what they require go with them (libpipewire-0.3 needs libspa-0.2's headers);
    # the versions asked for are not checked, only that the modules are there.
    required = []
    seen = set(mods)
    queue = [r for _, f in parsed for r in requirements(f, "--static" in opts)]
    while queue:
        r = queue.pop(0)
        if r in seen:
            continue
        seen.add(r)
        pc = find_pc(r)
        if pc is None:
            if "--print-errors" in opts:
                print(f"Package {r}, required, was not found in the pkg-config search path.", file=sys.stderr)
            return 1
        v, f = parse(pc)
        required.append((v, f))
        queue += requirements(f, "--static" in opts)
    if "--exists" in opts:
        return 0
    out = []
    for opt in opts:
        if opt.startswith("--variable="):
            name = opt.split("=", 1)[1]
            out += [in_sysroot(v.get(name, "")) for v, _ in parsed]
        elif opt == "--modversion":
            out += [f.get("Version", "") for _, f in parsed]
    for v, f in parsed + required:
        cflags = flags(f, "Cflags")
        libs = flags(f, "Libs") + (flags(f, "Libs.private") if "--static" in opts else [])
        if "--cflags" in opts:
            out += cflags
        if "--cflags-only-I" in opts:
            out += [c for c in cflags if c.startswith("-I")]
        if "--cflags-only-other" in opts:
            out += [c for c in cflags if not c.startswith("-I")]
        if "--libs" in opts:
            out += libs
        if "--libs-only-L" in opts:
            out += [l for l in libs if l.startswith("-L")]
        if "--libs-only-l" in opts:
            out += [l for l in libs if l.startswith("-l")]
        if "--libs-only-other" in opts:
            out += [l for l in libs if not l.startswith(("-L", "-l"))]
    # FindPkgConfig splits the answer as a Unix command line: a space inside a path (a sysroot
    # under "Agent Workspace") is escaped, or the path would come apart.
    out = [o.replace(" ", "\\ ") for o in out]
    if any(o == "--modversion" or o.startswith("--variable=") for o in opts):
        print("\n".join(out))
    else:
        print(" ".join(out))
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
