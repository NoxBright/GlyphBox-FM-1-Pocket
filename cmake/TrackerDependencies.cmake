# Third-party dependencies, each pinned to an exact version and hash (PLAN.md §5.1).
# Every entry here must also be listed in THIRD_PARTY.md.
include(FetchContent)

# SDL3 (zlib licence). Built as a static library and linked only by tracker_platform.
set(SDL_SHARED OFF CACHE BOOL "" FORCE)
set(SDL_STATIC ON CACHE BOOL "" FORCE)
set(SDL_TEST_LIBRARY OFF CACHE BOOL "" FORCE)
set(SDL_EXAMPLES OFF CACHE BOOL "" FORCE)
set(SDL_INSTALL OFF CACHE BOOL "" FORCE)

FetchContent_Declare(SDL3
    URL      https://github.com/libsdl-org/SDL/releases/download/release-3.4.20/SDL3-3.4.20.tar.gz
    URL_HASH SHA256=f3bb06f55bed9557227a700af2ea62e49497ebdf58037732a731a5fb3ef8581f
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE
    SYSTEM)
FetchContent_MakeAvailable(SDL3)

# doctest (MIT). Single header, used only by the unit-test executable.
FetchContent_Declare(doctest
    URL      https://raw.githubusercontent.com/doctest/doctest/v2.5.3/doctest/doctest.h
    URL_HASH SHA256=cfd518a3ef90f67e1f3ba514df23fb3627437de1a2feeba78cf5062a40021421
    DOWNLOAD_NO_EXTRACT TRUE)
FetchContent_MakeAvailable(doctest)
add_library(tracker_doctest INTERFACE)
target_include_directories(tracker_doctest SYSTEM INTERFACE "${doctest_SOURCE_DIR}")
# Use real <ostream> etc. so doctest can print std::string_view values in failure messages.
target_compile_definitions(tracker_doctest INTERFACE DOCTEST_CONFIG_USE_STD_HEADERS)

# stb_image_write v1.16 (public domain / MIT). Single header, PNG encoding in memory.
FetchContent_Declare(stb_image_write
    URL      https://raw.githubusercontent.com/nothings/stb/cd941c531007b8d530cbdcded6e933c8a1e54de3/stb_image_write.h
    URL_HASH SHA256=158a962aeaa13064470cc741dee03c7815b4c9ec45c12b115de4899074ebc38a
    DOWNLOAD_NO_EXTRACT TRUE)
FetchContent_MakeAvailable(stb_image_write)
add_library(tracker_stb_image_write INTERFACE)
target_include_directories(tracker_stb_image_write SYSTEM INTERFACE "${stb_image_write_SOURCE_DIR}")

# dr_wav v0.14.6 (public domain / MIT-0). WAV decoding from memory in the engine
# (no file I/O: DR_WAV_NO_STDIO).
FetchContent_Declare(dr_wav
    URL      https://raw.githubusercontent.com/mackron/dr_libs/35b5c392cc15456736c440a68dbe073178bbffe0/dr_wav.h
    URL_HASH SHA256=fad60f1e360d6de726efc1b9a7985610c89c551719e3f110e8b992f0e1f308cd
    DOWNLOAD_NO_EXTRACT TRUE)
FetchContent_MakeAvailable(dr_wav)
add_library(tracker_dr_wav INTERFACE)
target_include_directories(tracker_dr_wav SYSTEM INTERFACE "${dr_wav_SOURCE_DIR}")

# stb_image v2.30 (public domain / MIT), same stb commit. PNG decoding for the
# golden-screen tests only; never linked into the app.
FetchContent_Declare(stb_image
    URL      https://raw.githubusercontent.com/nothings/stb/cd941c531007b8d530cbdcded6e933c8a1e54de3/stb_image.h
    URL_HASH SHA256=e8f08200bd8f9749c2b31abce23d47a73f98f267e179d35781e2dc9a2251a14e
    DOWNLOAD_NO_EXTRACT TRUE)
FetchContent_MakeAvailable(stb_image)
add_library(tracker_stb_image INTERFACE)
target_include_directories(tracker_stb_image SYSTEM INTERFACE "${stb_image_SOURCE_DIR}")

# RtMidi 6.0.0 (MIT-style licence): MIDI ports for clock in/out (M4.2, decision 0034).
# Only RtMidi.cpp is built, into tracker_rtmidi, with the one OS backend we use:
# WinMM on Windows, CoreMIDI on macOS, ALSA sequencer on Linux and the Steam Deck
# (decision 0066; no JACK, and not the library's own CMake).
FetchContent_Declare(rtmidi
    URL      https://github.com/thestk/rtmidi/archive/refs/tags/6.0.0.tar.gz
    URL_HASH SHA256=ef7bcda27fee6936b651c29ebe9544c74959d0b1583b716ce80a1c6fea7617f0
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE
    SOURCE_SUBDIR do-not-build) # no CMakeLists there: download only, its own build is not used
FetchContent_MakeAvailable(rtmidi)
# One fix to RtMidi 6.0.0, applied to a copy in the build tree (the download stays as fetched):
# getCoreMidiClientSingleton() is declared throw() but throws RtMidiError when CoreMIDI cannot
# create a client (error -304 on headless macOS), which calls std::terminate before any caller
# can catch it. Without throw() the error reaches our handlers and the app runs on without MIDI.
set(_rtmidi_throw "getCoreMidiClientSingleton(const std::string& clientName) throw()")
file(READ "${rtmidi_SOURCE_DIR}/RtMidi.cpp" _rtmidi_source)
string(REPLACE "${_rtmidi_throw}" "getCoreMidiClientSingleton(const std::string& clientName)" _rtmidi_patched "${_rtmidi_source}")
string(FIND "${_rtmidi_patched}" "${_rtmidi_throw}" _rtmidi_left)
if(_rtmidi_patched STREQUAL _rtmidi_source OR NOT _rtmidi_left EQUAL -1)
    message(FATAL_ERROR "RtMidi.cpp no longer matches the CoreMIDI client patch: check it against the new version")
endif()
file(WRITE "${CMAKE_BINARY_DIR}/rtmidi-patched/RtMidi.cpp.new" "${_rtmidi_patched}")
configure_file("${CMAKE_BINARY_DIR}/rtmidi-patched/RtMidi.cpp.new" "${CMAKE_BINARY_DIR}/rtmidi-patched/RtMidi.cpp" COPYONLY)
add_library(tracker_rtmidi STATIC "${CMAKE_BINARY_DIR}/rtmidi-patched/RtMidi.cpp")
target_include_directories(tracker_rtmidi SYSTEM PUBLIC "${rtmidi_SOURCE_DIR}")
if(WIN32)
    target_compile_definitions(tracker_rtmidi PRIVATE __WINDOWS_MM__)
    target_link_libraries(tracker_rtmidi PRIVATE winmm)
elseif(APPLE)
    target_compile_definitions(tracker_rtmidi PRIVATE __MACOSX_CORE__)
    target_link_libraries(tracker_rtmidi PRIVATE "-framework CoreMIDI" "-framework CoreAudio" "-framework CoreFoundation")
else()
    # Linux (decision 0066): the ALSA sequencer, as every desktop and the Steam Deck have it.
    # Needs the ALSA headers to build (Debian/Ubuntu: libasound2-dev) and libasound to run.
    find_package(ALSA REQUIRED)
    find_package(Threads REQUIRED)
    target_compile_definitions(tracker_rtmidi PRIVATE __LINUX_ALSA__)
    target_link_libraries(tracker_rtmidi PRIVATE ALSA::ALSA Threads::Threads)
endif()
if(MSVC)
    target_compile_options(tracker_rtmidi PRIVATE /W0)
else()
    target_compile_options(tracker_rtmidi PRIVATE -w)
endif()
