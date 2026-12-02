#!/bin/sh
# SPDX-License-Identifier: MIT
# GlyphBox for the FM-1: fetches fm1-base (MPL-2.0) at the commit GlyphBox is built and tested on, into fm1/base,
# and its pinned Python. Run once, in Linux or WSL, with git and curl. fm1-base's own tools/setup_toolchain.sh
# fetches the rest (the JieLi toolchain, the three AC79 SDK files). See "Build from source" in the root README.
set -eu
cd "$(dirname "$0")"
FM1_BASE_URL=https://github.com/charlesvestal/fm1-base.git
FM1_BASE_COMMIT=0a31f39f6cf4d263e34debda6ebf03375c799ffb
if [ ! -d base/.git ]; then
    git clone --quiet --recurse-submodules "$FM1_BASE_URL" base
fi
git -C base fetch --quiet origin
git -C base -c advice.detachedHead=false checkout --quiet "$FM1_BASE_COMMIT"
git -C base submodule update --quiet --init --recursive
echo "fm1-base at $(git -C base rev-parse --short HEAD)"
