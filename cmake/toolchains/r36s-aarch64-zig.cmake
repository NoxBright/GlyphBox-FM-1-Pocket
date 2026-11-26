# The R36S and other RK3326 handhelds (decision 0071): 64-bit ARM Linux, built with Zig.
#
# Zig's C and C++ compilers target aarch64 Linux against glibc 2.28 (and bring their own
# libc++), so one binary runs on ArkOS, dArkOS and ROCKNIX alike. The display and sound
# libraries' headers come from Debian arm64 packages unpacked by tools/r36s_sysroot.py into
# build/r36s-deps/sysroot; SDL loads the libraries themselves at run time, from the handheld.
#
#   python tools/r36s_sysroot.py        (once: fetches and unpacks the packages)
#   cmake --preset r36s && cmake --build --preset r36s

set(CMAKE_SYSTEM_NAME Linux)
set(CMAKE_SYSTEM_PROCESSOR aarch64)

set(_here "${CMAKE_CURRENT_LIST_DIR}")
if(CMAKE_HOST_WIN32)
    set(_ext ".cmd")
else()
    set(_ext ".sh")
endif()
set(CMAKE_C_COMPILER "${_here}/zig/zig-cc${_ext}")
set(CMAKE_CXX_COMPILER "${_here}/zig/zig-c++${_ext}")
set(CMAKE_AR "${_here}/zig/zig-ar${_ext}" CACHE FILEPATH "" FORCE)
set(CMAKE_RANLIB "${_here}/zig/zig-ranlib${_ext}" CACHE FILEPATH "" FORCE)

# The packages' headers and libraries; nothing else is searched for in the host's folders.
get_filename_component(TRACKER_R36S_SYSROOT "${_here}/../../build/r36s-deps/sysroot" ABSOLUTE)
if(NOT EXISTS "${TRACKER_R36S_SYSROOT}/usr/include/xf86drm.h")
    message(FATAL_ERROR "No R36S sysroot at ${TRACKER_R36S_SYSROOT}: run python tools/r36s_sysroot.py first")
endif()
set(CMAKE_FIND_ROOT_PATH "${TRACKER_R36S_SYSROOT}")
set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_PACKAGE ONLY)
set(CMAKE_LIBRARY_ARCHITECTURE aarch64-linux-gnu)

# pkg-config for SDL's KMS/DRM check, answering from the sysroot's .pc files.
set(PKG_CONFIG_EXECUTABLE "${_here}/pkg-config${_ext}" CACHE FILEPATH "" FORCE)
set(ENV{TRACKER_PKG_SYSROOT} "${TRACKER_R36S_SYSROOT}")

# The run-time libraries by their full versioned names, so SDL records the names the
# handheld has (libdrm.so.2, not a development symlink it lacks).
set(_lib "${TRACKER_R36S_SYSROOT}/usr/lib/aarch64-linux-gnu")
set(DRM_LIB "${_lib}/libdrm.so.2.4.0" CACHE FILEPATH "" FORCE)
set(GBM_LIB "${_lib}/libgbm.so.1.0.0" CACHE FILEPATH "" FORCE)
set(ASOUND_LIB "${_lib}/libasound.so.2.0.0" CACHE FILEPATH "" FORCE)
set(PIPEWIRE_0.3_LIB "${_lib}/libpipewire-0.3.so.0.365.0" CACHE FILEPATH "" FORCE)
set(PULSE_LIB "${_lib}/libpulse.so.0.24.2" CACHE FILEPATH "" FORCE)
set(ALSA_LIBRARY "${_lib}/libasound.so.2.0.0" CACHE FILEPATH "" FORCE)
set(ALSA_INCLUDE_DIR "${TRACKER_R36S_SYSROOT}/usr/include" CACHE PATH "" FORCE)

# SDL: the screen through KMS/DRM with OpenGL ES (the handheld's Mali driver); sound through
# PipeWire (ROCKNIX), PulseAudio or ALSA (ArkOS, dArkOS), whichever is running; no desktop
# window systems. Its libraries load at run time.
set(SDL_KMSDRM ON CACHE BOOL "" FORCE)
set(SDL_KMSDRM_SHARED ON CACHE BOOL "" FORCE)
foreach(_on SDL_ALSA SDL_PIPEWIRE SDL_PULSEAUDIO)
    set(${_on} ON CACHE BOOL "" FORCE)
    set(${_on}_SHARED ON CACHE BOOL "" FORCE)
endforeach()
foreach(_off SDL_X11 SDL_WAYLAND SDL_VULKAN SDL_OPENGL SDL_JACK SDL_SNDIO SDL_LIBUDEV
             SDL_DBUS SDL_IBUS SDL_HIDAPI_LIBUSB SDL_LIBURING SDL_RPI SDL_ROCKCHIP)
    set(${_off} OFF CACHE BOOL "" FORCE)
endforeach()
set(SDL_OPENGLES ON CACHE BOOL "" FORCE)
set(SDL_UNIX_CONSOLE_BUILD ON CACHE BOOL "" FORCE) # no X11 or Wayland on purpose
set(CMAKE_DISABLE_PRECOMPILE_HEADERS ON) # Zig's compiler does not make clang-style .pch files
# RtMidi links libasound.so.2. The Debian copy here was built against a newer glibc than 2.28,
# but on the handheld the firmware's own libasound (made for its own glibc) is the one loaded:
# what that library needs is the handheld's business, not this link's.
# Debug information is left out (26 MB of a 29 MB GlyphBox); the symbols stay, for crash reports.
set(CMAKE_EXE_LINKER_FLAGS_INIT "-Wl,--allow-shlib-undefined -Wl,--strip-debug")

set(TRACKER_BUILD_TESTS OFF CACHE BOOL "" FORCE) # the tests run on the build machine, not here
set(TRACKER_R36S ON CACHE BOOL "" FORCE)        # packaging: the ports folder layout
# A larger first-run audio buffer for the Cortex-A35 (about 21 ms at 48 kHz).
set(CMAKE_CXX_FLAGS_INIT "-DTRACKER_DEFAULT_AUDIO_BUFFER=1024")
