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
