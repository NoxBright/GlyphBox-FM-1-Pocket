#!/usr/bin/env python3
"""Fetches the headers and run-time libraries the R36S build needs (decision 0071).

SDL's KMS/DRM screen and its PipeWire, PulseAudio and ALSA sound need their headers, and the
.so files to read their versioned names from. They come from Debian 11 (bullseye) arm64
packages (Debian 12 for PipeWire and PulseAudio), each checked against its SHA-256, and are
unpacked (data only) into build/r36s-deps/sysroot.
Nothing from them ends up in GlyphBox: SDL loads the libraries the handheld itself has.

    python tools/r36s_sysroot.py
"""

import hashlib
import io
import sys
import tarfile
import urllib.parse
import urllib.request
from pathlib import Path

MIRROR = "https://deb.debian.org/debian/"
PACKAGES = {
    "pool/main/libd/libdrm/libdrm-dev_2.4.104-1_arm64.deb": "dbbbc3d05b470d6d35b5f2daed4be893e41b74f9c7e58bf5be3d18849b14f78a",
    "pool/main/libd/libdrm/libdrm2_2.4.104-1_arm64.deb": "1dc606aa361307a8c5277c2a5ddedea40a4125874e887c98e82b33dacaa853b0",
    "pool/main/m/mesa/libgbm-dev_20.3.5-1_arm64.deb": "4ef3b10914072d465282bffaa10e310dcabc88fa8ab02c200771cbe1c37f527d",
    "pool/main/m/mesa/libgbm1_20.3.5-1_arm64.deb": "991e5db7978e44ef745a1f7f18100927d304ddf1eaaab840167b5f07e3bdc7e8",
    "pool/main/a/alsa-lib/libasound2-dev_1.2.4-1.1_arm64.deb": "5acd1f3cd1aa11aeeb9dcd2467e8142ced0bdf112b813d134e63baebf342ee29",
    "pool/main/a/alsa-lib/libasound2_1.2.4-1.1_arm64.deb": "8fabd77256593c42e2ad1578f938b56d0a5ed19aa61c6c72c890fd761fd129a8",
    # Debian 12 for these two: SDL wants PipeWire 0.3.44 or newer.
    "pool/main/p/pipewire/libpipewire-0.3-dev_0.3.65-3+deb12u1_arm64.deb": "f8addee828a3f5955c2bd3a09c4aaa2fcc86ec6f89d00308c1a035f0b1a8da18",
    "pool/main/p/pipewire/libpipewire-0.3-0_0.3.65-3+deb12u1_arm64.deb": "f1e20d052a9f5faa04e80907202762d47cbb280cff23715fe7ca40429549a533",
    "pool/main/p/pipewire/libspa-0.2-dev_0.3.65-3+deb12u1_arm64.deb": "2e1c68e265c308c41c89818ac08931de6d8be759eafcfb87a559bd8643ff9a23",
    "pool/main/p/pulseaudio/libpulse-dev_16.1+dfsg1-2+b1_arm64.deb": "dac8f94dc214a77654cc62d0f1611cd4dee9cdefdc816e3056dd9fae5aa5d4a8",
    "pool/main/p/pulseaudio/libpulse0_16.1+dfsg1-2+b1_arm64.deb": "26f17e3457c5fce0104a6b2f0efb75a3256b24b32ca7cfda6266373758a930cb",
}

ROOT = Path(__file__).resolve().parent.parent
DOWNLOADS = ROOT / "build" / "r36s-deps" / "downloads"
SYSROOT = ROOT / "build" / "r36s-deps" / "sysroot"


def ar_members(blob):
    if blob[:8] != b"!<arch>\n":
        raise ValueError("not a .deb (ar) file")
    pos = 8
    while pos + 60 <= len(blob):
        head = blob[pos:pos + 60]
        name = head[:16].decode().strip().rstrip("/")
        size = int(head[48:58].decode().strip())
        yield name, blob[pos + 60:pos + 60 + size]
        pos += 60 + size + (size % 2)


def fetch(path, sha):
    target = DOWNLOADS / Path(path).name
    if not target.is_file() or hashlib.sha256(target.read_bytes()).hexdigest() != sha:
        request = urllib.request.Request(MIRROR + urllib.parse.quote(path), headers={"User-Agent": "glyphbox-build"})
        with urllib.request.urlopen(request, timeout=60) as response:
            data = response.read()
        if hashlib.sha256(data).hexdigest() != sha:
            sys.exit(f"{target.name}: SHA-256 does not match; not used")
        target.write_bytes(data)
        print("fetched", target.name)
    return target


def main():
    DOWNLOADS.mkdir(parents=True, exist_ok=True)
    SYSROOT.mkdir(parents=True, exist_ok=True)
    for path, sha in PACKAGES.items():
        deb = fetch(path, sha)
        for name, data in ar_members(deb.read_bytes()):
            if name.startswith("data.tar"):
                with tarfile.open(fileobj=io.BytesIO(data)) as t:
                    t.extractall(SYSROOT, filter="data")  # no absolute paths or escapes
        print("unpacked", deb.name)
    print("sysroot:", SYSROOT)


if __name__ == "__main__":
    main()
