# matrix_core: the portable library (scan, database, EQ, decode front end), as an includable file so that a
# build that does not go through the root CMakeLists.txt (the Android project, which cross-compiles with its
# own toolchain wiring) defines the very same target:
#
#   set(MATRIX_SRC_ROOT <src_MatrixPlayer>)   # and SOXR_SOURCE_DIR, sqlite3, arc_fs, ae_core defined before
#   include(${MATRIX_SRC_ROOT}/cmake/MatrixCore.cmake)
#
# Portable static lib. Zero OS headers except the guarded #ifdef _WIN32 MMCSS block in decoder.cpp and the
# FolderWatcher backend (inotify in src/os/; other systems supply their own, see MATRIX_FOLDER_WATCH_SOURCE below).
# The folder watcher: inotify (Linux and Android) by default. Windows sets this to its own implementation
# (src_windows_MatrixPlayer/os/windows_folder_watch.cpp) before including this file.
if(NOT MATRIX_FOLDER_WATCH_SOURCE)
    set(MATRIX_FOLDER_WATCH_SOURCE "${MATRIX_SRC_ROOT}/src/os/linux_folder_watch.cpp")
endif()

add_library(matrix_core STATIC
    ${MATRIX_SRC_ROOT}/src/library.cpp
    ${MATRIX_SRC_ROOT}/src/variants.cpp
    ${MATRIX_SRC_ROOT}/src/facets.cpp
    ${MATRIX_SRC_ROOT}/src/credits.cpp
    ${MATRIX_SRC_ROOT}/src/db.cpp
    ${MATRIX_SRC_ROOT}/src/db_stats.cpp
    ${MATRIX_SRC_ROOT}/src/stats.cpp
    ${MATRIX_SRC_ROOT}/src/streamer_db.cpp
    ${MATRIX_SRC_ROOT}/src/streamer_manifest.cpp
    ${MATRIX_SRC_ROOT}/src/mp4_flac.cpp
    ${MATRIX_SRC_ROOT}/src/m4a_flac_decoder.cpp
    ${MATRIX_SRC_ROOT}/src/lyrics.cpp
    ${MATRIX_SRC_ROOT}/src/eq_manager.cpp
    ${MATRIX_SRC_ROOT}/src/eq_profiles.cpp
    ${MATRIX_SRC_ROOT}/src/decoder.cpp
    ${MATRIX_FOLDER_WATCH_SOURCE}
)

target_include_directories(matrix_core PUBLIC
    ${MATRIX_SRC_ROOT}/include
    ${MATRIX_SRC_ROOT}/third_party
    ${SOXR_SOURCE_DIR}/src)

# arc_fs is PUBLIC because include/core/streamer_db.h's search-path helper
# is arc::fs::ancestorsUpTo(): the header names it, so a consumer needs it too.
target_link_libraries(matrix_core PUBLIC ae_core sqlite3 arc_fs)

# Decode goes through AudioEngine's backends (see src/decoder.cpp). Each is
# optional at the engine's end (libFLAC is a submodule and libmpg123 is a
# download), so link and advertise only what this build actually produced,
# and let decoder.cpp compile the matching branches out.
foreach(_codec flac mp3 dsd nava)
    string(TOUPPER ${_codec} _CODEC)
    if(TARGET ae_${_codec})
        target_link_libraries(matrix_core PRIVATE ae_${_codec})
        target_compile_definitions(matrix_core PRIVATE MATRIX_HAVE_${_CODEC}=1)
    elseif(NOT _codec STREQUAL "nava")   # nava is opt-in (AE_NAVA_DIR), so no warning
        message(WARNING "ae_${_codec} not built: matrix_player will not decode ${_CODEC}.")
    endif()
endforeach()

if(MSVC)
    target_compile_options(matrix_core PRIVATE /W3)
else()
    target_compile_options(matrix_core PRIVATE -Wall)
endif()

if(WIN32)
    target_compile_definitions(matrix_core PRIVATE NOMINMAX UNICODE _UNICODE)
    target_link_libraries(matrix_core PRIVATE avrt)
else()
    find_package(Threads REQUIRED)
    target_link_libraries(matrix_core PRIVATE Threads::Threads)
endif()

