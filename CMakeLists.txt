# SPDX-License-Identifier: GPL-2.0-or-later
cmake_minimum_required(VERSION 3.16)
project(pst_forever LANGUAGES C CXX)  # + ASM_MASM below, for the Windows build

if(NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
  message(FATAL_ERROR "x64 only: configure with -A x64")
endif()

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")  # static CRT: no redist needed
if(MSVC)
  add_compile_options(/MP /FS /W4 /permissive- /utf-8 /we4129)  # 4129: "\p" in a path silently loses its backslash
endif()
add_compile_definitions(WIN32_LEAN_AND_MEAN NOMINMAX UNICODE _UNICODE)

# Pure logic (no Windows, no engine): shared by the DLL and the unit tests.
# The version every binary reports: the git tag (v0.1.13 on a tagged build; v0.1.12-3-gabc past it), or -DPSTF_VERSION=..
# The options window compares it with the latest GitHub release.
if(NOT PSTF_VERSION)
  # tools\check.ps1 builds with a clean PATH: look in Git for Windows' usual places too
  find_program(PSTF_GIT git HINTS "C:/Program Files/Git/cmd" "C:/Program Files/Git/bin" "$ENV{LOCALAPPDATA}/Programs/Git/cmd")
  execute_process(COMMAND ${PSTF_GIT} describe --tags --always --dirty WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
                  OUTPUT_VARIABLE PSTF_VERSION OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
  if(NOT PSTF_VERSION)
    set(PSTF_VERSION "dev")
  endif()
endif()
message(STATUS "pst_forever version ${PSTF_VERSION}")

set(PSTF_LOGIC_SRC
  src/core/ini.cpp
  src/core/ini_doc.cpp
  src/core/options_catalog.cpp
  src/core/presets.cpp
  src/core/rec_changes.cpp
  src/core/text.cpp
  src/core/text_load.cpp  # Win32 file reads: the language folders and Baldur.lua
  src/core/live_options.cpp
  src/modules/options/options_logic.cpp
  src/modules/options/options_view.cpp
  src/core/media_reader.cpp
  src/core/update_logic.cpp
  src/core/patch_math.cpp
  src/modules/tbc/tbc_rules.cpp
  src/modules/tbc/director.cpp
  src/modules/tbc/tbc_sim.cpp
  src/modules/tbc/hud.cpp
  src/modules/voice/text_voice_lua.cpp
  src/modules/voice/narration_lua.cpp
  src/modules/dlgroll/dlgroll_menu.cpp
  src/modules/locks/locks_menu.cpp
  src/modules/rolls/roll_menu.cpp
  src/modules/options/options_menu.cpp
  src/modules/lighting/lighting_logic.cpp
  src/modules/atmosphere/atmosphere_logic.cpp
  src/engine/walls_logic.cpp
  src/modules/lighting/sprite_depth.cpp
  src/modules/hires/sprite_file.cpp
  src/modules/hires/frame_reader.cpp
  src/modules/hires/preloader.cpp
  src/modules/hires/page_preload.cpp
  src/core/bg_loads.cpp
  src/core/inflate.cpp
  src/core/unpack.cpp
  third_party/zstd/zstddeclib.c  # decoder only, see its README.md
  src/core/gameres.cpp
  src/modules/gore/gore_logic.cpp
  src/modules/statusfx/statusfx_logic.cpp
  src/core/install_check.cpp  # pure rules + small Win32 file reads (exe hash, assets), shared with the options window
)

# L0 unit tests: the sources (the target is made below, for Windows or for Linux)
set(PSTF_TEST_SRC
  tests/unit/test_main.cpp tests/unit/test_big_layout.cpp tests/unit/test_party_packet.cpp tests/unit/test_logic.cpp tests/unit/test_tbc.cpp tests/unit/test_lighting.cpp
  tests/unit/test_sprite_depth.cpp tests/unit/test_gore.cpp tests/unit/test_gameres.cpp
  tests/unit/test_party.cpp tests/unit/test_party_rules.cpp tests/unit/test_maneuvers.cpp tests/unit/test_spells.cpp tests/unit/test_dlgroll.cpp tests/unit/test_dlgroll_ui.cpp tests/unit/test_ui_mods.cpp tests/unit/test_text_voice_lua.cpp
  tests/unit/test_locks.cpp tests/unit/test_reveal_menu.cpp tests/unit/test_die3d.cpp tests/unit/test_init_dice.cpp tests/unit/test_ini_doc.cpp tests/unit/test_options_catalog.cpp tests/unit/test_presets.cpp tests/unit/test_rec_changes.cpp tests/unit/test_options_panel.cpp tests/unit/test_resample.cpp tests/unit/test_update_logic.cpp tests/unit/test_statusfx.cpp tests/unit/test_spell_area.cpp
  tests/unit/test_save_banner.cpp tests/unit/test_walk.cpp tests/unit/test_card_fx.cpp
  tests/unit/test_combat_text.cpp tests/unit/test_input.cpp tests/unit/test_cinematic.cpp tests/unit/test_hud_art.cpp
  tests/unit/test_key_scroll.cpp tests/unit/test_listen.cpp tests/unit/test_portrait_anim.cpp tests/unit/test_install_check.cpp tests/unit/test_hires.cpp tests/unit/test_unpack.cpp
  tests/unit/test_text_voice.cpp tests/unit/test_bio_picture.cpp tests/unit/test_conditions.cpp tests/unit/test_narration.cpp tests/unit/test_perf.cpp tests/unit/test_bg_loads.cpp
  tests/unit/test_cast_chant.cpp tests/unit/test_lua_locate.cpp tests/unit/test_lua_syntax.cpp
  tests/unit/test_text.cpp tests/unit/test_occlusion.cpp tests/unit/test_mp.cpp tests/unit/test_turn_sync.cpp tests/unit/test_roll_sync.cpp tests/unit/test_chargen.cpp tests/unit/test_gl_caps.cpp tests/unit/test_atmosphere.cpp)

# Linux (g++/clang): only the pure logic and the unit tests, for cloud sessions and the CI job (docs/TEST_GAPS.md
# row 5): cmake -S . -B build-linux && cmake --build build-linux -j && build-linux/pstf_tests (from the repo root).
# What reads files through Win32 or Media Foundation stays Windows-only; the Windows CI job runs those.
if(NOT MSVC)
  list(REMOVE_ITEM PSTF_LOGIC_SRC src/core/text_load.cpp src/core/media_reader.cpp src/modules/hires/frame_reader.cpp
       src/modules/hires/preloader.cpp src/modules/hires/page_preload.cpp src/core/install_check.cpp)
  list(REMOVE_ITEM PSTF_TEST_SRC tests/unit/test_options_panel.cpp tests/unit/test_install_check.cpp
       tests/unit/test_hires.cpp tests/unit/test_text_voice.cpp)
  add_library(pstf_logic STATIC ${PSTF_LOGIC_SRC})
  target_include_directories(pstf_logic PUBLIC src PRIVATE third_party/zstd)
  set_source_files_properties(third_party/zstd/zstddeclib.c PROPERTIES COMPILE_OPTIONS "-w")
  file(GLOB PSTF_LUA_SRC CONFIGURE_DEPENDS third_party/lua/*.c)
  add_library(pstf_lua STATIC ${PSTF_LUA_SRC})
  target_include_directories(pstf_lua PUBLIC third_party/lua)
  target_compile_options(pstf_lua PRIVATE -w)
  add_executable(pstf_tests ${PSTF_TEST_SRC})
  target_link_libraries(pstf_tests PRIVATE pstf_logic pstf_lua m)
  target_compile_definitions(pstf_tests PRIVATE PSTF_SOURCE_DIR="${CMAKE_SOURCE_DIR}")
  target_include_directories(pstf_tests PRIVATE tests/unit)
  return()
endif()

enable_language(ASM_MASM)
add_library(pstf_logic STATIC ${PSTF_LOGIC_SRC})
target_include_directories(pstf_logic PUBLIC src PRIVATE third_party/zstd)
set_source_files_properties(third_party/zstd/zstddeclib.c PROPERTIES COMPILE_OPTIONS "/w")
target_link_libraries(pstf_logic PUBLIC bcrypt shell32 ole32)  # shell32/ole32: Documents (text_load.cpp)

# version.dll proxy loader
add_library(version_proxy SHARED
  src/loader/version_proxy.cpp
  src/loader/version_jumps.asm
  src/loader/version.def
)
set_target_properties(version_proxy PROPERTIES OUTPUT_NAME version)
target_link_libraries(version_proxy PRIVATE pstf_logic)

# core + modules
add_library(pst_forever SHARED
  src/core/init.cpp
  src/core/log.cpp
  src/core/config.cpp
  src/core/defaults.rc
  src/core/version_guard.cpp
  src/core/patch.cpp
  src/core/crashlog.cpp
  src/engine/sound.cpp
  src/modules/voice/examine_voice.cpp
  src/modules/sound/sound_module.cpp
  src/modules/sound/cast_chants.cpp
  src/modules/sound/container_sounds.cpp
  src/modules/voice/text_voice.cpp
  src/modules/voice/narration.cpp
  src/engine/world.cpp
  src/engine/lua.cpp
  src/modules/dev/lua_bridge.cpp
  src/modules/dev/autoload.cpp
  src/modules/dev/input_probe.cpp
  src/modules/dev/remote.cpp
  src/engine/input.cpp
  src/engine/screens.cpp
  src/core/tick.cpp
  src/core/perf.cpp
  src/core/sysmem.cpp
  src/core/shot.cpp
  src/engine/sprites.cpp
  src/engine/party.cpp
  src/engine/party_net.cpp
  src/engine/save_portraits.cpp
  src/engine/menu.cpp
  src/engine/render.cpp
  src/engine/combat.cpp
  src/engine/frame.cpp
  src/engine/containers.cpp
  src/engine/game_options.cpp
  src/engine/key_scroll.cpp
  src/engine/floater_owner.cpp
  src/engine/weapon_glow.cpp
  src/engine/story_travel.cpp
  src/engine/far_spells.cpp
  src/engine/portraits.cpp
  src/modules/smooth/smooth_module.cpp
  src/modules/tbc/tbc_module.cpp
  src/engine/gl_world.cpp
  src/engine/occlusion.cpp
  src/engine/walls.cpp
  src/engine/soft_draw.cpp
  src/engine/reach.cpp
  src/engine/area_search.cpp
  src/engine/ui_point.cpp
  src/engine/die_draw.cpp
  src/engine/ui_draw.cpp
  src/modules/lighting/lighting_module.cpp
  src/modules/atmosphere/atmosphere_module.cpp
  src/engine/blood.cpp
  src/engine/cast_sound.cpp
  src/modules/gore/gore_module.cpp
  src/modules/party/party_module.cpp
  src/engine/dialog.cpp
  src/modules/dlgroll/dlgroll_module.cpp
  src/modules/rolls/roll_panel.cpp
  src/modules/rolls/roll_sync.cpp
  src/engine/locks.cpp
  src/engine/regions.cpp
  src/modules/locks/locks_module.cpp
  src/modules/mp/mp_module.cpp
  src/engine/own_text.cpp
  src/engine/net_link.cpp
  src/modules/net/net_bus.cpp
  src/modules/net/spell_sync.cpp
  src/modules/chargen/chargen_module.cpp
  src/modules/statusfx/statusfx_module.cpp
  src/engine/cinematic.cpp
  src/modules/cinematic/cinematic_module.cpp
  src/engine/hires_tiles.cpp
  src/modules/hires/hires_module.cpp
  src/modules/menu/menu_title.cpp
  src/modules/spellarea/spell_area_module.cpp
  src/modules/worldtext/world_text.cpp
  src/modules/options/options_module.cpp
  src/modules/hires/hires_sprites.cpp
)
target_link_libraries(pst_forever PRIVATE pstf_logic bcrypt winmm psapi)
set_source_files_properties(src/modules/net/net_bus.cpp PROPERTIES COMPILE_DEFINITIONS PSTF_VERSION="${PSTF_VERSION}")
# Map file: tools/crash.py names pst_forever.dll addresses from it.
target_link_options(pst_forever PRIVATE /MAP /DEBUG /OPT:REF /OPT:ICF)
# PDB for cdb/WinDbg (tools\dbg.ps1): symbols for our frames in the engine's crash dumps.
target_compile_options(pst_forever PRIVATE /Zi)

# Lua 5.2.4 (third_party/lua, MIT, see its README.md): the unit tests compile every Lua chunk the DLL hands to the game
# with the Lua version the game runs. Tests only: never linked into pst_forever.dll.
file(GLOB PSTF_LUA_SRC CONFIGURE_DEPENDS third_party/lua/*.c)
add_library(pstf_lua STATIC ${PSTF_LUA_SRC})
target_include_directories(pstf_lua PUBLIC third_party/lua)
target_compile_options(pstf_lua PRIVATE /w)

# L0 unit tests (list PSTF_TEST_SRC above)
add_executable(pstf_tests ${PSTF_TEST_SRC})
target_link_libraries(pstf_tests PRIVATE pstf_logic pstf_lua)
target_compile_definitions(pstf_tests PRIVATE PSTF_SOURCE_DIR="${CMAKE_SOURCE_DIR}")
target_include_directories(pstf_tests PRIVATE tests/unit)

# L0 static hook verification against the on-disk Torment.exe
add_executable(pstf_verify tools/pstf_verify.cpp src/core/version_guard.cpp src/core/log.cpp)
target_link_libraries(pstf_verify PRIVATE pstf_logic bcrypt)

# Options window, deployed next to Torment.exe (tools\deploy.ps1). The shipped ini is embedded (schema).
add_executable(pst_forever_config WIN32 src/config_tool/main.cpp src/config_tool/config_model.cpp src/config_tool/ui.cpp src/config_tool/media.cpp src/config_tool/updater.cpp src/config_tool/app.rc src/config_tool/app.manifest)
target_link_libraries(pst_forever_config PRIVATE pstf_logic comctl32 comdlg32 shell32 ole32 gdiplus dwmapi winmm mfplat mfreadwrite mfuuid mf shlwapi propsys winhttp bcrypt)
target_compile_definitions(pst_forever_config PRIVATE PSTF_VERSION="${PSTF_VERSION}")
set_source_files_properties(src/config_tool/app.rc PROPERTIES OBJECT_DEPENDS "${CMAKE_SOURCE_DIR}/data/pst_forever.ini;${CMAKE_SOURCE_DIR}/src/config_tool/app.ico")
set_source_files_properties(src/core/defaults.rc PROPERTIES OBJECT_DEPENDS ${CMAKE_SOURCE_DIR}/data/pst_forever.ini)
