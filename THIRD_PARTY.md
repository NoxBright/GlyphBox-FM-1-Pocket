# Third-party code, assets and dependencies

GlyphBox Pocket’s source is MIT-licensed. The FM-1 firmware package is
distributed under GPL-3.0-only as a whole. Dependencies retain their original
license and notices.

| Component | Use | License |
| --- | --- | --- |
| Torrent font by NoxBright | Bitmap glyphs in `fm1/app/assets/torrent_6x7.h` | CC0 |
| fm1-base by Charles Vestal and contributors, with felucca-bsp | Platform, build tools, and update loader. `fm1/setup.sh` fetches a pinned checkout with its submodules. | MPL-2.0 |
| Terminus by Dimitar Toshkov Zhekov | Platform screens. The font license is in fm1-base at `assets/fonts/Terminus-LICENSE.txt`. | SIL OFL 1.1 |
| JieLi AC79 SDK | Platform files used by the fm1-base package builder. The pinned hashes are in fm1-base’s toolchain lock. | Apache-2.0 |
| doctest 2.5.3 | Host tests | MIT |
| stb_image and stb_image_write | PNG decoding and encoding for screen regression tests | Public domain / MIT |
| GitHub Actions checkout and upload-artifact | CI only | MIT |
