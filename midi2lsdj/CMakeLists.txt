cmake_minimum_required(VERSION 3.20)
project(midi2lsdj
    VERSION 0.1.0
    DESCRIPTION "MIDI to LSDJ .sav converter"
    LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)

# Single output dir for binaries — easier to find on Windows.
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin)

if(MSVC)
    add_compile_options(/W4 /MP /utf-8)
    # Disable a few noisy warnings from third-party headers.
    add_compile_options(/wd4100 /wd4244 /wd4267)
    add_compile_definitions(_CRT_SECURE_NO_WARNINGS NOMINMAX WIN32_LEAN_AND_MEAN)
else()
    add_compile_options(-Wall -Wextra -Wpedantic)
endif()

include(FetchContent)

# --- liblsdj: canonical C library for LSDJ .sav I/O ---
FetchContent_Declare(
    liblsdj
    GIT_REPOSITORY https://github.com/stijnfrishert/liblsdj.git
    GIT_TAG        6023c4e48ad8280abacfddba60f2689e2442d79c   # 2026-05 verified
    # Not GIT_SHALLOW: shallow + commit-hash GIT_TAG is unreliable across git versions.
)

# --- midifile (Craig Sapp): mature MIDI parser ---
FetchContent_Declare(
    midifile
    GIT_REPOSITORY https://github.com/craigsapp/midifile.git
    GIT_TAG        98917df5b1bf0d6e8d4c0e5fff86d6b05343e793   # 2026-05 verified
)

# Avoid building midifile's example programs (and liblsdj's tests) that we don't need.
FetchContent_GetProperties(liblsdj)
if(NOT liblsdj_POPULATED)
    FetchContent_Populate(liblsdj)
    add_subdirectory(${liblsdj_SOURCE_DIR} ${liblsdj_BINARY_DIR} EXCLUDE_FROM_ALL)
endif()

FetchContent_GetProperties(midifile)
if(NOT midifile_POPULATED)
    FetchContent_Populate(midifile)
    add_subdirectory(${midifile_SOURCE_DIR} ${midifile_BINARY_DIR} EXCLUDE_FROM_ALL)
endif()

# midifile uses old-style include_directories(include) — not propagated to consumers
# via target_link_libraries. Re-attach as target property so we don't have to
# repeat the include_dir in src/CMakeLists.txt.
target_include_directories(midifile PUBLIC ${midifile_SOURCE_DIR}/include)

add_subdirectory(src)
