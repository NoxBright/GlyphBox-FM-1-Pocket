#!/bin/sh
# pkg-config for the R36S cross build: answers from the sysroot (decision 0071).
exec python3 -I "$(dirname "$0")/pkg_config_sysroot.py" "$@"
