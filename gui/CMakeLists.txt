# ---------------------------------------------------------------------------
# matrix_gui: the shared GUI of Matrix Player (desktop and phone), as an OBJECT library.
#
# It holds the portable sources (player view, layouts, themes, icons, settings panels, the entry
# point gui_main.cc that DEFINES app_shell_main()). It defines no executable: a platform repository builds
# the program from it and adds, per platform:
#   - the window/input/surface glue and the Host that owns main() (Wayland, Android, Win32),
#   - the audio back-ends behind audio_output.h (ALSA, JACK, BlueZ A2DP, AAudio, WASAPI...),
#   - the speaker/headphone transports.
# Those platform sources are compiled together with the object files of this library, so a symbol the
# static-library linker would drop (app_shell_main) is always present.
#
# Platform sources include "os/<backend>.hh": the platform repository adds the directory that holds its
# os/ folder to the include path of the program.
#
# Usage in a platform repository:
#   add_executable(matrix_player <host sources> <platform audio sources>)
#   target_link_libraries(matrix_player PRIVATE matrix_gui <platform libraries>)
#   matrix_player_runtime(matrix_player)         # eq_profiles.json, themes, shaders, fonts beside the exe
# ---------------------------------------------------------------------------

# Which half of bt_codec.hh and of media_session.hh this build gets is the platform repository's decision
# (an absolute path set before add_subdirectory); the portable null halves are the default.
set(MATRIX_BT_CODEC_SOURCE "${CMAKE_CURRENT_SOURCE_DIR}/src/os/bt_codec_null.cc" CACHE FILEPATH
    "Platform half of bt_codec.hh (bt_codec_linux.cc in src_linux_MatrixPlayer, bt_codec_android.cc on the phone)")

set(MATRIX_MEDIA_SESSION_SOURCE "${CMAKE_CURRENT_SOURCE_DIR}/src/os/media_session_null.cc" CACHE FILEPATH
    "Platform half of media_session.hh (null on the desktops, media_session_android.cc on the phone)")

add_library(matrix_gui OBJECT
    src/gui_main.cc
    src/player_view.cc
    src/rail_layout.cc
    src/grid_layout.cc
    src/terminus_glyph.cc
    src/terminus_glyph_draw.cc
    src/theme_catalog.cc
    src/bar_a.cc
    src/ui_icons.cc
    src/ui_icons_draw.cc
    src/bt_codec.cc
    src/panels/settings_panels.cc
    ${MATRIX_BT_CODEC_SOURCE}
    ${MATRIX_MEDIA_SESSION_SOURCE})

# The headphones' state model is portable, but only meaningful where the Sony core is built (Linux today).
if(TARGET sonyCore)
    target_sources(matrix_gui PRIVATE src/os/headphone_state.cc)
    target_link_libraries(matrix_gui PUBLIC sonyCore)
endif()

target_include_directories(matrix_gui PUBLIC
    src
    ${MATRIX_SRC_ROOT}/third_party
    ${SOXR_SOURCE_DIR}/src
    ${CMAKE_BINARY_DIR}/generated
    ${MATRIX_SRC_ROOT}/framework/src_AudioEngine)

if(MSVC)
    target_compile_options(matrix_gui PRIVATE /W3)
else()
    target_compile_options(matrix_gui PRIVATE -Wall)
endif()

find_package(Threads REQUIRED)
target_link_libraries(matrix_gui PUBLIC
    app_shell
    matrix_core
    ae_usb
    sqlite3
    soxr
    turbojpeg-static
    vk_canvas_engine
    vk_canvas_text
    vk_canvas_ui
    Threads::Threads)

add_dependencies(matrix_gui compile_shared_shaders compile_shared_compute_shaders compile_vk_canvas_shaders generate_ui_min_text_size)

# app_shell/color.hh is a thin shim over vce_color.hh, which is its own target.
if(TARGET vce_color)
    target_link_libraries(matrix_gui PUBLIC vce_color)
endif()

# ---------------------------------------------------------------------------
# matrix_player_runtime(<exe target>): what must sit beside the executable at run time, identical on every
# desktop platform: the EQ catalogue, the bundled themes, the compiled shaders and the shipped faces.
# ---------------------------------------------------------------------------
function(matrix_player_runtime target)
    # Copy EQ profiles JSON next to the executable
    add_custom_command(TARGET ${target} POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            ${MATRIX_SRC_ROOT}/eq_profiles.json
            $<TARGET_FILE_DIR:${target}>/eq_profiles.json)

    # Bundled themes sit beside the executable, in their own directory. The listener's imports live in
    # stateDir/themes, which is the same folder as the executable unless a state home was set. Copying into
    # that folder would overwrite a file the listener had edited.
    add_custom_command(TARGET ${target} POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_directory
            ${MATRIX_SRC_ROOT}/assets/themes
            $<TARGET_FILE_DIR:${target}>/themes-bundled)

    # Compiled shaders land at ${CMAKE_BINARY_DIR}/assets/shaders; FileAssetReader reads <exe dir>/assets/.
    #
    # Its own target, not a POST_BUILD on the executable. A POST_BUILD only runs when the executable
    # RELINKS, so editing a .slang and rebuilding recompiled the SPIR-V and then left the stale copy sitting
    # next to the exe: the shader change simply did not reach the running program, and nothing said so.
    add_custom_target(copy_shader_assets_${target} ALL
        COMMAND ${CMAKE_COMMAND} -E copy_directory
            ${CMAKE_BINARY_DIR}/assets
            $<TARGET_FILE_DIR:${target}>/assets
        DEPENDS compile_shared_shaders compile_shared_compute_shaders compile_vk_canvas_shaders
        COMMENT "Copying compiled shaders next to the executable")
    add_dependencies(copy_shader_assets_${target} ${target})

    # The bundled faces (UI family + icon face + multi-script fallbacks): the LIST, not the directory (see
    # MATRIX_SHIPPED_FONTS in cmake/MatrixFonts.cmake for why, and for the rule about adding to it).
    matrix_copy_shipped_fonts(${target} ${MATRIX_SRC_ROOT} $<TARGET_FILE_DIR:${target}>/fonts)
endfunction()
