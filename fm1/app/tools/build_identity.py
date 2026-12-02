#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""GlyphBox for the FM-1: fm1-base's tools/build.py, unchanged, with GlyphBox's package identity.

fm1-base names a package its fm1.toml id_prefix + "00" (a dev build) or + six digits (a release: 0.1 -> 000100).
M-VAVE's own updater, M-UPGRADE 3.11, takes only "FM-1_" and one to three digits and refuses a longer package
("Invalid OTA firmware: missing or incomplete model, version, or metadata"), so a GlyphBox package that M-UPGRADE can
install needs exactly that: FM-1_639. The identity is both the package's marker and the firmware's own answer to an
updater's identity query (felucca-bsp chip/ota.c FELUCCA_ID), so after an install the device answers what the package
said and M-UPGRADE's check of the restarted device matches.

build.py sets its identity (PRODUCT) in main(), then checks fm1.toml's release keys (firmware_json.require) before
it compiles anything: this script sets PRODUCT to GlyphBox's at that check, and build.py runs on as it would.
  build_identity.py FM1_BASE IDENTITY APP_DIR [build.py's options]"""
import importlib.util
import re
import sys
from pathlib import Path

base, identity = Path(sys.argv[1]), sys.argv[2]
if not re.fullmatch(r"FM-1_\d{3}", identity):
    sys.exit(f"build_identity: {identity!r}: FM-1_ and three digits (what M-UPGRADE 3.11 takes)")
if identity.startswith("FM-1_0"):
    sys.exit(f"build_identity: {identity!r}: FM-1_0xx is M-VAVE's own firmware's range (fm1_install.py is_stock)")

tools = base / "tools"
sys.path.insert(0, str(tools))
spec = importlib.util.spec_from_file_location("fm1base_build", tools / "build.py")
build = importlib.util.module_from_spec(spec)
spec.loader.exec_module(build)

require = build.firmware_json.require


def require_with_identity(*args, **kwargs):
    build.PRODUCT = identity                     # (main declared PRODUCT global: what it uses from here on)
    return require(*args, **kwargs)


build.firmware_json.require = require_with_identity
args = sys.argv[3:]
test = "--test" in args                          # a test firmware: glyphbox-test.fwsc (tools/gen_build.py GB_TEST)
if test:
    if any(x.startswith("--release") for x in args):
        sys.exit("build_identity: --test is a test firmware, not a release")
    args = [x for x in args if x != "--test"]
    import os
    os.environ["GLYPHBOX_TEST"] = "1"
sys.argv = [str(tools / "build.py")] + args
code = build.main()
if build.PRODUCT != identity:
    sys.exit(f"build_identity: the package's identity is {build.PRODUCT!r}, not {identity!r}: build.py changed")
if test and code == 0:
    import shutil
    pkg = build.OUT / (build.STEM + ".fwsc")
    shutil.move(str(pkg), str(build.OUT / (build.STEM + "-test.fwsc")))
    print(f"test     {build.OUT / (build.STEM + '-test.fwsc')}  (tells its flash part: not for the hubs)")
sys.exit(code)
