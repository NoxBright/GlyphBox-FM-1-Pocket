cmake_minimum_required(VERSION 3.25)
project(GlyphBoxPocket LANGUAGES C CXX)

enable_testing()
include(FetchContent)

# These headers are used only by the host tests.
FetchContent_Declare(doctest
    URL https://raw.githubusercontent.com/doctest/doctest/v2.5.3/doctest/doctest.h
    URL_HASH SHA256=cfd518a3ef90f67e1f3ba514df23fb3627437de1a2feeba78cf5062a40021421
    DOWNLOAD_NO_EXTRACT TRUE)
FetchContent_Declare(stb_image
    URL https://raw.githubusercontent.com/nothings/stb/cd941c531007b8d530cbdcded6e933c8a1e54de3/stb_image.h
    URL_HASH SHA256=e8f08200bd8f9749c2b31abce23d47a73f98f267e179d35781e2dc9a2251a14e
    DOWNLOAD_NO_EXTRACT TRUE)
FetchContent_Declare(stb_image_write
    URL https://raw.githubusercontent.com/nothings/stb/cd941c531007b8d530cbdcded6e933c8a1e54de3/stb_image_write.h
    URL_HASH SHA256=158a962aeaa13064470cc741dee03c7815b4c9ec45c12b115de4899074ebc38a
    DOWNLOAD_NO_EXTRACT TRUE)
FetchContent_MakeAvailable(doctest stb_image stb_image_write)

add_library(glyphbox_pocket STATIC
    fm1/core/pk_song.c
    fm1/core/pk_seq.c
    fm1/core/pk_voice.c
    fm1/core/pk_engine.c
    fm1/core/pk_file.c
    fm1/ui/pk_ui.c)
set_target_properties(glyphbox_pocket PROPERTIES C_STANDARD 11 C_STANDARD_REQUIRED ON)
if(MSVC)
    target_compile_options(glyphbox_pocket PRIVATE /W4 /WX /utf-8)
else()
    target_compile_options(glyphbox_pocket PRIVATE -Wall -Wextra -Werror -Wshadow)
endif()

add_executable(fm1_pocket_tests
    tests/fm1/main.cpp
    tests/fm1/ceph_tables.cpp
    tests/fm1/test_pocket_bugs.cpp
    tests/fm1/test_pocket.cpp
    tests/fm1/test_pocket_ui.cpp
    tests/fm1/test_pocket_file.cpp)
target_compile_features(fm1_pocket_tests PRIVATE cxx_std_20)
if(MSVC)
    target_compile_options(fm1_pocket_tests PRIVATE /utf-8)
endif()
target_link_libraries(fm1_pocket_tests PRIVATE glyphbox_pocket)
target_include_directories(fm1_pocket_tests SYSTEM PRIVATE
    "${doctest_SOURCE_DIR}" "${stb_image_SOURCE_DIR}" "${stb_image_write_SOURCE_DIR}")
target_compile_definitions(fm1_pocket_tests PRIVATE
    DOCTEST_CONFIG_USE_STD_HEADERS
    POCKET_GOLDEN_DIR="${PROJECT_SOURCE_DIR}/tests/golden"
    POCKET_GOLDEN_OUT="${CMAKE_CURRENT_BINARY_DIR}/golden_out")
# The tables the FM-1 reads from its flash, made as its build does: the WAVE ones (for the test that they are the
# engine's) and CEPH's (its voice has no others)
find_package(Python3 REQUIRED COMPONENTS Interpreter)
foreach(tables waves ceph)
    execute_process(COMMAND "${Python3_EXECUTABLE}" "${PROJECT_SOURCE_DIR}/fm1/app/tools/gen_${tables}.py"
                            "${CMAKE_CURRENT_BINARY_DIR}" COMMAND_ERROR_IS_FATAL ANY)
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS fm1/app/tools/gen_${tables}.py)
endforeach()
target_compile_definitions(fm1_pocket_tests PRIVATE
    POCKET_WAVES_INC="${CMAKE_CURRENT_BINARY_DIR}/waves.inc"
    POCKET_CEPH_INC="${CMAKE_CURRENT_BINARY_DIR}/ceph.inc")
add_test(NAME fm1_pocket COMMAND fm1_pocket_tests)
