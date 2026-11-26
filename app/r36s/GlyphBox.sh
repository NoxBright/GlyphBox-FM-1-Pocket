#!/bin/bash
# GlyphBox on the R36S and other RK3326 handhelds (decision 0071).
#
# Copy this file and the GlyphBox folder beside it into the card's ports folder (EASYROMS/ports
# on ArkOS and dArkOS). It then shows in the Ports list; quit with L + R + SELECT + START held
# for a second. Projects, settings and exports are kept in the GlyphBox folder.

HERE="$(cd "$(dirname "$0")" && pwd)"
APP="$HERE/GlyphBox"
cd "$APP" || exit 1

# The built-in controls are a gamepad SDL knows from a controller list: GlyphBox's own, if one
# was put beside it, else the firmware's or PortMaster's.
for db in "$APP/gamecontrollerdb.txt" \
          /opt/inttools/gamecontrollerdb.txt \
          "$HERE/PortMaster/gamecontrollerdb.txt" \
          /roms/ports/PortMaster/gamecontrollerdb.txt \
          /roms2/ports/PortMaster/gamecontrollerdb.txt \
          /usr/share/sdl/gamecontrollerdb.txt; do
    if [ -f "$db" ]; then
        export SDL_GAMECONTROLLERCONFIG_FILE="$db"
        break
    fi
done

# No desktop: the screen through KMS/DRM. The sound goes through whatever the firmware runs
# (PipeWire, PulseAudio, or ALSA directly): SDL tries them in that order.
export SDL_VIDEO_DRIVER=kmsdrm

chmod +x ./GlyphBox 2>/dev/null
# The File screen opens at the card's top folder (EASYROMS), where WAVs are easy to put.
./GlyphBox --fullscreen --samples "$(dirname "$HERE")" > "$APP/log.txt" 2>&1
