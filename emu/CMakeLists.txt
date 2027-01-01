# The LICHOMAT emulator (stage 1b spec 9.2): the whole firmware on a virtual
# device, built with the host's Apple clang. A CMake project of its own, next to
# tests/; the firmware build cannot host it, because it forces the Arm toolchain.
#
#   source tools/env.sh
#   cmake -S emu -B build/emu -G Ninja
#   cmake --build build/emu
#   ctest --test-dir build/emu --output-on-failure
#
# Copyright (C) 2026 Tomasz Krzywicki
# SPDX-License-Identifier: GPL-3.0-only
#
# Licensed under the GNU General Public License version 3, with the additional
# permission and terms in NOTICE.md. See LICENSE and NOTICE.md in the root of
# the repository.

cmake_minimum_required(VERSION 3.21)

# arm64 matches the device where x86-64 does not: float-to-int conversions
# saturate, and x % 0 gives x (spec 8.1)
set(CMAKE_OSX_ARCHITECTURES arm64 CACHE STRING "The emulator is built for arm64 only")
set(CMAKE_OSX_DEPLOYMENT_TARGET 13.0 CACHE STRING "macOS 13 or later (Q15)")
project(lichomat_emu LANGUAGES C)

if(NOT APPLE OR NOT CMAKE_OSX_ARCHITECTURES STREQUAL "arm64" OR NOT CMAKE_SYSTEM_PROCESSOR STREQUAL "arm64")
    message(FATAL_ERROR "The emulator builds on macOS for arm64 only (spec 8.1)")
endif()
if(NOT CMAKE_C_COMPILER_ID STREQUAL "AppleClang")
    message(FATAL_ERROR "The emulator builds with Apple clang (spec 8.1), not ${CMAKE_C_COMPILER_ID}")
endif()

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Debug CACHE STRING "Debug (-O0) or Release (-O2)" FORCE)
endif()
set(CMAKE_C_FLAGS_DEBUG "-O0 -g")
set(CMAKE_C_FLAGS_RELEASE "-O2")
set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS ON)	# gnu11, the firmware's dialect (spec 8.2)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

# Sanitizers, as for -fsanitize=. The Debug default leaves out ASan, because the ASan runtime of the
# Command Line Tools 16.4 hangs at start on macOS 26 (those of 26.6 work); CI uses address,undefined.
if(CMAKE_BUILD_TYPE STREQUAL "Release")
    set(lichomat_emu_sanitize_default "")
else()
    set(lichomat_emu_sanitize_default "undefined")
endif()
set(LICHOMAT_EMU_SANITIZE "${lichomat_emu_sanitize_default}" CACHE STRING
    "Sanitizers for the emulator (e.g. address,undefined; empty = none)")
set(LICHOMAT_EMU_FP "strict" CACHE STRING "Floating point: strict, or firmware-like (spec 8.2)")
set_property(CACHE LICHOMAT_EMU_FP PROPERTY STRINGS strict firmware-like)
if(NOT LICHOMAT_EMU_FP MATCHES "^(strict|firmware-like)$")
    message(FATAL_ERROR "LICHOMAT_EMU_FP must be strict or firmware-like, not ${LICHOMAT_EMU_FP}")
endif()

get_filename_component(LXR_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/.." ABSOLUTE)
set(EMU_DIR "${CMAKE_CURRENT_SOURCE_DIR}")

# --- the firmware's source lists (spec 9.1, firmware change F8) -------------------
include(cmake/LxrSources.cmake)
lxr_emu_sources("${LXR_ROOT}/Core/sources.cmake" "${LXR_ROOT}/Core" EMU_FW_SOURCES EMU_FW_ERRORS)
if(EMU_FW_ERRORS)
    string(REPLACE ";" "\n  " errors "${EMU_FW_ERRORS}")
    message(FATAL_ERROR "Core/sources.cmake does not match the emulator (M22):\n  ${errors}")
endif()
list(LENGTH EMU_FW_SOURCES emu_fw_count)
message(STATUS "emulator: ${emu_fw_count} firmware files")

# The splash shows the firmware's own name and version (spec 9.1).
file(READ "${LXR_ROOT}/CMakeLists.txt" lxr_top)
string(REGEX MATCH "set\\(LICHOMAT_NAME \"([A-Za-z0-9_.-]+)\"" lxr_match "${lxr_top}")
set(EMU_FIRMWARE_NAME "${CMAKE_MATCH_1}")
string(REGEX MATCH "project\\(LXR_V2_STM32F765[^)]*VERSION ([0-9]+\\.[0-9]+)" lxr_match "${lxr_top}")
set(EMU_FIRMWARE_VERSION "${CMAKE_MATCH_1}")
if(NOT EMU_FIRMWARE_NAME OR NOT EMU_FIRMWARE_VERSION)
    message(FATAL_ERROR "cannot read LICHOMAT_NAME and the version from ${LXR_ROOT}/CMakeLists.txt")
endif()
message(STATUS "emulator: ${EMU_FIRMWARE_NAME} ${EMU_FIRMWARE_VERSION}")

# --- flags (spec 8.2) -----------------------------------------------------------------
set(EMU_FP_FLAGS -ffp-contract=off -fno-fast-math -fno-strict-float-cast-overflow
    -fno-builtin-sinf -fno-builtin-cosf -fno-builtin-expf -fno-builtin-exp -fno-builtin-logf
    -funsigned-char -fno-strict-aliasing)
if(LICHOMAT_EMU_FP STREQUAL "firmware-like")
    list(APPEND EMU_FP_FLAGS -freciprocal-math)
endif()
# A sanitizer report is a firmware fault (spec 11), so none recovers.
set(EMU_SAN_FLAGS "")
if(LICHOMAT_EMU_SANITIZE)
    set(EMU_SAN_FLAGS -fsanitize=${LICHOMAT_EMU_SANITIZE} -fno-sanitize-recover=all -fno-omit-frame-pointer)
    add_link_options(-fsanitize=${LICHOMAT_EMU_SANITIZE})
endif()
message(STATUS "emulator: ${CMAKE_BUILD_TYPE}, sanitizers '${LICHOMAT_EMU_SANITIZE}', fp ${LICHOMAT_EMU_FP}")

# Core/Inc/main.h -> emu/overlay/main.h (spec 3.4)
configure_file(overlay/main_overlay.yaml.in "${CMAKE_BINARY_DIR}/main_overlay.yaml" @ONLY)
set(EMU_OVERLAY "${CMAKE_BINARY_DIR}/main_overlay.yaml")

# What every object that includes a firmware header needs: the stubs before Core/Inc,
# the overlay, the flags, and no TCM sections (Mach-O rejects them, spec 3.4).
add_library(emu_fw_headers INTERFACE)
target_include_directories(emu_fw_headers BEFORE INTERFACE "${EMU_DIR}/stubs")
target_include_directories(emu_fw_headers SYSTEM INTERFACE
    "${LXR_ROOT}/Core/Inc" "${LXR_ROOT}/Middlewares/Third_Party/FatFs/src")
target_compile_options(emu_fw_headers INTERFACE ${EMU_FP_FLAGS} ${EMU_SAN_FLAGS}
    "-Dsection(x)=unused" "SHELL:-ivfsoverlay ${EMU_OVERLAY}")

# --- the firmware objects (spec 3.4, 9.2) ------------------------------------------------
add_library(lxr_firmware OBJECT ${EMU_FW_SOURCES})
target_link_libraries(lxr_firmware PRIVATE emu_fw_headers)
target_compile_options(lxr_firmware PRIVATE -w)	# the firmware build is their warning gate
if(LICHOMAT_EMU_SANITIZE)
    # ASan and UBSan do not see reads of uninitialised locals (spec 9.2)
    target_compile_options(lxr_firmware PRIVATE -ftrivial-auto-var-init=pattern)
endif()
set(EMU_SRC "${LXR_ROOT}/Core/Src")
# the splash shows the firmware's own name and version (spec 9.1)
set_source_files_properties("${EMU_SRC}/appMain.c" PROPERTIES COMPILE_DEFINITIONS
    "FIRMWARE_NAME=\"${EMU_FIRMWARE_NAME}\";FIRMWARE_VERSION=\"${EMU_FIRMWARE_VERSION}\"")
# graphic.c's global `float time` would be what libc's time() binds to in an executable that has both; Dear ImGui calls it
# at CreateContext(). The name is changed for this one file, as the firmware's other uses of `time` are its own locals
# and parameters (R4_gui_clash). The image of the device is built from the file as it is. ASan keeps the names of
# globals as strings in the binary, so the new name must pass M21's name scan.
set_source_files_properties("${EMU_SRC}/graphic.c" PROPERTIES COMPILE_DEFINITIONS "time=fw_graphic_time")
# the probability draw takes the sequencer stream (spec 4.9, firmware change F5)
set_source_files_properties("${EMU_SRC}/Soundengine/Sequencer/sequencer.c" PROPERTIES
    COMPILE_OPTIONS "-include;${EMU_DIR}/stubs/emu_seq_random.h")
if(LICHOMAT_EMU_SANITIZE MATCHES "undefined")
    # arm64 gives x % 0 the device's result, x (EuklidGenerator.c:235-236, spec 8.1, 9.2)
    set_source_files_properties("${EMU_SRC}/Soundengine/Sequencer/EuklidGenerator.c" PROPERTIES
        COMPILE_OPTIONS -fno-sanitize=integer-divide-by-zero)
endif()

# --- the vendored libm (spec 8.1): Arm Optimized Routines v23.01 under MIT ---------------
file(GLOB EMU_LIBM_SOURCES CONFIGURE_DEPENDS "${EMU_DIR}/libm/*.c")
add_library(emu_libm OBJECT ${EMU_LIBM_SOURCES})
target_compile_options(emu_libm PRIVATE ${EMU_FP_FLAGS} ${EMU_SAN_FLAGS} -w)
target_compile_definitions(emu_libm PRIVATE USE_GLIBC_ABI=0)	# Mach-O has no symbol aliases

# --- the virtual device (spec 3.3): C11, -Wall -Wextra -Werror ---------------------------
file(GLOB EMU_CORE_SOURCES CONFIGURE_DEPENDS "${EMU_DIR}/core/*.c")
list(REMOVE_ITEM EMU_CORE_SOURCES "${EMU_DIR}/core/emu_hostfs.c")
add_library(emu_core OBJECT ${EMU_CORE_SOURCES})
target_link_libraries(emu_core PRIVATE emu_fw_headers)
target_compile_options(emu_core PRIVATE -Wall -Wextra -Werror)
# The card backend's POSIX half: <dirent.h> clashes with FatFs's DIR (spec 4.8), and it
# includes no firmware header, so it gets no section define.
add_library(emu_hostfs OBJECT "${EMU_DIR}/core/emu_hostfs.c")
target_compile_options(emu_hostfs PRIVATE ${EMU_FP_FLAGS} ${EMU_SAN_FLAGS} -Wall -Wextra -Werror
    "SHELL:-ivfsoverlay ${EMU_OVERLAY}")
set(EMU_DEVICE_OBJECTS $<TARGET_OBJECTS:lxr_firmware> $<TARGET_OBJECTS:emu_core>
    $<TARGET_OBJECTS:emu_hostfs> $<TARGET_OBJECTS:emu_libm>)

# --- lichomat-render (spec 5) -------------------------------------------------------------
# What --version and the summary print (spec 8.4, 10.1): the toolchain, fixed at
# configure time, and the commit, read at every build by emu_render_build, which
# rewrites render_build.h only when the commit changes (cmake/RenderBuild.cmake).
execute_process(COMMAND ${CMAKE_C_COMPILER} --version OUTPUT_VARIABLE emu_cc_version)
string(REGEX MATCH "^[^\n]*" EMU_CLANG "${emu_cc_version}")
execute_process(COMMAND xcrun --show-sdk-version OUTPUT_VARIABLE EMU_SDK OUTPUT_STRIP_TRAILING_WHITESPACE)
set(EMU_RENDER_BUILD ${CMAKE_COMMAND} "-DLXR_ROOT=${LXR_ROOT}" "-DIN=${EMU_DIR}/render/render_build.h.in"
    "-DOUT=${CMAKE_BINARY_DIR}/render_build.h" "-DEMU_CLANG=${EMU_CLANG}" "-DEMU_SDK=${EMU_SDK}"
    "-DEMU_FIRMWARE_VERSION=${EMU_FIRMWARE_VERSION}" -P "${EMU_DIR}/cmake/RenderBuild.cmake")
execute_process(COMMAND ${EMU_RENDER_BUILD})
add_custom_target(emu_render_build COMMAND ${EMU_RENDER_BUILD}
    BYPRODUCTS "${CMAKE_BINARY_DIR}/render_build.h" VERBATIM)
message(STATUS "emulator: ${EMU_CLANG}, SDK ${EMU_SDK}")

file(GLOB EMU_RENDER_SOURCES CONFIGURE_DEPENDS "${EMU_DIR}/render/*.c")
list(REMOVE_ITEM EMU_RENDER_SOURCES "${EMU_DIR}/render/render_fw.c")
# emu_render_exe(<name> <hooks>): the renderer; hooks 1 adds the test-only options
# (spec 5.3). Only render_fw.c includes firmware headers; the other files get the
# overlay flag, which the licence gate requires of every compile command, but not
# the section define (spec 3.4), as emu_hostfs.c.
function(emu_render_exe name hooks)
    add_library(${name}_fw OBJECT "${EMU_DIR}/render/render_fw.c")
    target_link_libraries(${name}_fw PRIVATE emu_fw_headers)
    target_include_directories(${name}_fw PRIVATE "${EMU_DIR}/core" "${EMU_DIR}/render" "${CMAKE_BINARY_DIR}")
    target_compile_options(${name}_fw PRIVATE -Wall -Wextra -Werror)
    target_compile_definitions(${name}_fw PRIVATE EMU_RENDER_TEST_HOOKS=${hooks})
    add_executable(${name} ${EMU_RENDER_SOURCES} $<TARGET_OBJECTS:${name}_fw> ${EMU_DEVICE_OBJECTS})
    target_include_directories(${name} PRIVATE "${EMU_DIR}/core" "${EMU_DIR}/render" "${EMU_DIR}/common"
        "${CMAKE_BINARY_DIR}")
    target_compile_options(${name} PRIVATE ${EMU_FP_FLAGS} ${EMU_SAN_FLAGS} -Wall -Wextra -Werror
        "SHELL:-ivfsoverlay ${EMU_OVERLAY}")
    target_compile_definitions(${name} PRIVATE EMU_RENDER_TEST_HOOKS=${hooks})
    add_dependencies(${name} emu_render_build)
endfunction()
emu_render_exe(lichomat-render 0)
emu_render_exe(lichomat-render-test 1)

# The plugin's project (plugin/CMakeLists.txt, plan E9.2 P-2) takes the device objects and the renderer
# and stops here: the emulator's tests, the app and the licence gate stay this project's.
if(LICHOMAT_EMU_DEVICE_ONLY)
    return()
endif()

# --- the test harness -------------------------------------------------------------------------
add_library(emu_test_options INTERFACE)
target_link_libraries(emu_test_options INTERFACE emu_fw_headers)
target_include_directories(emu_test_options INTERFACE "${EMU_DIR}/core" "${EMU_DIR}/tests" "${LXR_ROOT}/tests")
target_compile_options(emu_test_options INTERFACE -Wall -Wextra -Werror)

# emu_add_test(<name> IDS <test>...): emu/tests/<name>.c with the whole virtual
# device. Each TEST() is a ctest test of its own and runs in its own process: a
# firmware test powers on once per process (spec 3.3).
function(emu_add_test name)
    cmake_parse_arguments(ARG "" "" "IDS" ${ARGN})
    add_executable(${name} tests/${name}.c ${EMU_DEVICE_OBJECTS})
    target_link_libraries(${name} PRIVATE emu_test_options)
    foreach(id IN LISTS ARG_IDS)
        add_test(NAME ${id} COMMAND ${name} ${id})
        set_tests_properties(${id} PROPERTIES TIMEOUT 300)
    endforeach()
endfunction()

# --- host tests (spec 12.1) -------------------------------------------------------
enable_testing()
find_package(Python3 REQUIRED COMPONENTS Interpreter)

# M22: every file in Core/sources.cmake is compiled or excluded; an extra header and
# a dropped exclusion must both be found
foreach(mode real extra stale)
    add_test(NAME M22_${mode} COMMAND ${CMAKE_COMMAND} -DLXR_ROOT=${LXR_ROOT} -DMODE=${mode}
        -DWORK=${CMAKE_BINARY_DIR}/m22 -P ${EMU_DIR}/tests/check_sources.cmake)
endforeach()
set_tests_properties(M22_extra PROPERTIES PASS_REGULAR_EXPRESSION "config.h \\(LXR_SOURCES_UI\\) is neither compiled nor excluded")
set_tests_properties(M22_stale PROPERTIES PASS_REGULAR_EXPRESSION "the exclusion .*/Core/Src/lcd.c is in no list")

emu_add_test(test_intrinsics IDS M1_ssat M1_qadd_qsub M1_qadd16_qsub16 M1_pkhbt M1_clz M1_smlald M1_apsr M1_f2u32)
emu_add_test(test_random IDS M13_first_values M13_streams_apart)
emu_add_test(test_clock IDS M2_frames M2_cyccnt_and_tick M2_seqp_now_wraps)
emu_add_test(test_sched IDS M3_periods M3_order_at_equal_times M3_primask_defers M3_primask_in_body
    M3_time_only_in_thread M3_tick_rule M3_pass_rule M3_pass_after_slow_pass M3_hook M3_block_hook_at_release M3_watchdog
    M3_nvic M3_trail M3_spin_under_primask M3_direct_call_grid M3_spin_wait M3_no_run_from_a_body M3_no_run_from_a_pass
    M4_tim2_counter M4_tim2_stop)
emu_add_test(test_codec IDS M5_requests M5_halves M4_tim2_after_request M5_hook_per_block M3_paced_by_ring M5_window)
emu_add_test(test_power IDS M6_power_on_once)
emu_add_test(test_boot IDS M6_splash M6_no_card M6_card M6_no_globals)
target_compile_definitions(test_boot PRIVATE "EMU_TEST_FW_VERSION=\"${EMU_FIRMWARE_VERSION}\"")  # as for test_app_engine below
emu_add_test(test_hook IDS M3_fw_normal_pass M3_fw_kit_load M3_fw_sd_error M3_fw_screensaver M3_fw_splash_paced
    M3_fw_nested_kit_load)  # v0.5 review: a nested soundengine_process() keeps TIM2 masked (S17)
emu_add_test(test_lcd IDS M7_commands M7_clear M7_cgram M7_row_wrap M7_arrows M7_led_latch M7_led_pulse M7_fw_repaint)
emu_add_test(test_panel IDS M8_scan M8_gray M8_fw_encoder10 M8_fw_push_phases M8_fw_knob_normal M8_fw_knob_list
    M8_fw_no_edit_at_boot M8_fw_faders)
emu_add_test(test_card IDS M9_scenario M9_truncate M9_order M9_skipped M9_duplicate M9_lock M9_card_switch M9_copy
    M9_fw_save_load)
emu_add_test(test_din IDS M10_wire_in M10_wire_out M10_tx_enable_late M10_rx_during_tx M10_tx_from_rx_body
    M10_tx_slot_before_pass M10_overrun M10_spp_and_pc M10_rx_stamps)
emu_add_test(test_usb IDS M11_walk M11_window_16 M11_window_start M11_out M11_no_stall_drop M11_stamps)
emu_add_test(test_jacks IDS M12_clock_in M12_reset M12_clock_out_core M12_fw_clock_out M8_fw_output_jacks)
emu_add_test(test_fwchanges IDS M15_f1_cc1 M15_f2_morph M15_f3_clear_pages M15_f9_band10
    M15_f11_knobs_at_boot M15_f12_euklid M15_f13_diode_table
    M15_f14_transient_shift M15_f16_full_phase M15_f17_negative_frequency
    M15_f18_mono_delay M15_v13_modnodes M15_v14_edit_after_save)
emu_add_test(test_pingpong IDS M16_pingpong)
emu_add_test(test_fxstage IDS M24_slot_channels_with_reverb)  # v0.4 review: the slot sees the destination's channels with the reverb on (plan D32)
# v0.5 review of Task 7: the firmware's mixer with records posted at offset k. vsched_post() drops
# a record posted outside seq_tick() (P9): the test links a copy of vsched.c whose seq_isInTick()
# is the test's emu_testInTick(), in place of the firmware's object, so the image has no test hook
add_library(test_mixsplit_vsched OBJECT "${LXR_ROOT}/Core/Src/Soundengine/vsched.c")
target_link_libraries(test_mixsplit_vsched PRIVATE emu_fw_headers)
target_compile_options(test_mixsplit_vsched PRIVATE -w)
target_compile_definitions(test_mixsplit_vsched PRIVATE seq_isInTick=emu_testInTick)
if(LICHOMAT_EMU_SANITIZE)
    target_compile_options(test_mixsplit_vsched PRIVATE -ftrivial-auto-var-init=pattern)
endif()
add_executable(test_mixsplit tests/test_mixsplit.c
    "$<FILTER:$<TARGET_OBJECTS:lxr_firmware>,EXCLUDE,/vsched\\.c\\.o$>" $<TARGET_OBJECTS:test_mixsplit_vsched>
    $<TARGET_OBJECTS:emu_core> $<TARGET_OBJECTS:emu_hostfs> $<TARGET_OBJECTS:emu_libm>)
target_link_libraries(test_mixsplit PRIVATE emu_test_options)
add_test(NAME M25_mixer_split COMMAND test_mixsplit M25_mixer_split)
set_tests_properties(M25_mixer_split PROPERTIES TIMEOUT 300)

# M19: the firmware objects import no libm name but the vendored ones and fmod
add_library(emu_libm_canary OBJECT tests/libm_canary.c)
# -O2 in every build: clang folds expf of a constant and merges sinf and cosf
# into ___sincosf_stret when it optimises, not at Debug's -O0, where the canary
# would pass even without -fno-builtin-*. The last -O on the command line wins.
target_compile_options(emu_libm_canary PRIVATE ${EMU_FP_FLAGS} -O2 -w)
file(GENERATE OUTPUT "${CMAKE_BINARY_DIR}/m19/firmware.txt" CONTENT "$<JOIN:$<TARGET_OBJECTS:lxr_firmware>,\n>\n")
file(GENERATE OUTPUT "${CMAKE_BINARY_DIR}/m19/core.txt"
    CONTENT "$<JOIN:$<TARGET_OBJECTS:emu_core>,\n>\n$<JOIN:$<TARGET_OBJECTS:emu_hostfs>,\n>\n")
file(GENERATE OUTPUT "${CMAKE_BINARY_DIR}/m19/libm.txt" CONTENT "$<JOIN:$<TARGET_OBJECTS:emu_libm>,\n>\n")
add_test(NAME M19 COMMAND /bin/bash "${EMU_DIR}/tests/check_libm.sh" "${CMAKE_BINARY_DIR}/m19"
    "${CMAKE_BINARY_DIR}/m19/firmware.txt" "${CMAKE_BINARY_DIR}/m19/core.txt" "${CMAKE_BINARY_DIR}/m19/libm.txt"
    "$<TARGET_OBJECTS:emu_libm_canary>" "$<TARGET_FILE:test_intrinsics>")
set_tests_properties(M19 PROPERTIES PASS_REGULAR_EXPRESSION "M19: [0-9]+ imports, all on the allow-list")

# M20: the firmware text that the models re-implement or take their constants from
add_test(NAME M20 COMMAND ${Python3_EXECUTABLE} "${EMU_DIR}/tests/drift.py" check "${LXR_ROOT}")

# M21: the licence gate over what the binaries were built from, and the name scan.
# The binaries are two test binaries that link the whole firmware, and
# lichomat-render with its --version notices. It runs
# ninja -t deps, so ctest needs ninja on PATH (source tools/env.sh).
set(EMU_GATE ${Python3_EXECUTABLE} "${EMU_DIR}/tests/licence_gate.py")
set(EMU_GATE_BINARIES $<TARGET_FILE:test_boot> $<TARGET_FILE:test_hook> $<TARGET_FILE:lichomat-render>)
# add_test(NAME M21 ...) follows the app section below, which adds its binaries to the list
add_test(NAME M21_rejects COMMAND ${EMU_GATE} --extra Core/Inc/lcd.h --extra Core/Inc/main.h
    "${LXR_ROOT}" "${CMAKE_BINARY_DIR}" $<TARGET_FILE:test_boot>)
# exactly these two errors, in this order, and no other
set_tests_properties(M21_rejects PROPERTIES PASS_REGULAR_EXPRESSION
    "^licence gate: Core/Inc/lcd\\.h is neither GPL-3\\.0-only nor on the allow-list\nlicence gate: Core/Inc/main\\.h names SLA0044\nlicence gate: 2 errors\n$")
# M21 passes with the name scan or the overlay check turned off: this one gives
# each a case to reject, an object that names the maker and the product in string
# literals, a table of char[16] and a char array, and a compile command without
# the overlay
add_library(emu_name_canary OBJECT tests/name_canary.c)
target_link_libraries(emu_name_canary PRIVATE emu_test_options)
add_test(NAME M21_negative COMMAND ${Python3_EXECUTABLE} "${EMU_DIR}/tests/licence_gate_neg.py"
    "${LXR_ROOT}" "${CMAKE_BINARY_DIR}" $<TARGET_OBJECTS:emu_name_canary>)

# M17, M14, M23: lichomat-render through emu/tests/render_test.py. --sanitized 1:
# the build has UBSan, so --test-fault ubsan reports (M17_fault).
if(LICHOMAT_EMU_SANITIZE MATCHES "undefined")
    set(emu_render_ubsan 1)
else()
    set(emu_render_ubsan 0)
endif()
set(EMU_RENDER_TEST ${Python3_EXECUTABLE} "${EMU_DIR}/tests/render_test.py"
    --render $<TARGET_FILE:lichomat-render> --render-test $<TARGET_FILE:lichomat-render-test>
    --root "${LXR_ROOT}" --work "${CMAKE_BINARY_DIR}/render-test" --sanitized ${emu_render_ubsan})
function(emu_render_tests)
    foreach(id IN LISTS ARGN)
        add_test(NAME ${id} COMMAND ${EMU_RENDER_TEST} ${id})
        set_tests_properties(${id} PROPERTIES TIMEOUT 600)
    endforeach()
endfunction()
emu_render_tests(M17_cli_usage M17_cli_info M17_card_errors M17_seed_card M17_t0 M17_defaults M17_wav
    M17_card_copy M17_out_errors M17_script_errors M17_events_din M17_events_usb M17_events_jacks M17_events_panel
    M17_stereo M17_pattern M17_song M17_bpm M17_param_engine M17_param_refused M17_param_targets M17_param_table
    M17_bars M17_sync_fallback M17_save M17_fault M17_hang)
emu_render_tests(V02_ui V02_tempo V02_groove V02_conditions V02_files V02_rotation)
emu_render_tests(V03_rolls V03_slide V03_glide_through_ratchets V03_fill V03_scenes V03_scene_file)
emu_render_tests(V04_kit_file V04_kit_fw17)
emu_render_tests(V05_trig_setting V05_onsets_tool V05_onsets V05_midi_in V05_slave_onsets V05_save_onsets
    V05_plocks)
emu_render_tests(V06_rec_setting V06_ui V06_onsets_ticks V06_card V06_micro V06_template V06_record)
emu_render_tests(V07_ui V07_screensaver V07_levels V07_capture V08_ui V08_armed V08_vol V08_menu
    V08_screensaver V08_generator V08_persist V09_perform V10_play V11_home V11_rhythm
    V13_shift V13_first V14_pattern V14_bar V14_ring V14_bed V14_targets V14_first_phrase V14_lfo_steps V14_two_sources V14_lfo_line
    V14_slave V14_lists V14_left V14_hand V14_key V14_echo V15_kept)
# fw 1.7 fixes: the long names in edit mode (tracker E4.10)
emu_render_tests(E410_long_names)
# fw 1.7 fixes: the ping-pong delay of a centred send (tracker E7.8)
emu_render_tests(E78_pingpong)
# fw 1.7 fixes: a menu name past its table from NRPN (tracker E4.13, sweep B12)
emu_render_tests(E413_menu_names)
# M23: emu/tests/cards/make.sh gives the committed card fixtures (spec 5.6)
emu_render_tests(M23)

# the goldens (spec 8.6, 12.2): one ctest id per emu/tests/goldens/*.txt
file(GLOB EMU_GOLDENS CONFIGURE_DEPENDS "${EMU_DIR}/tests/goldens/*.txt")
foreach(g IN LISTS EMU_GOLDENS)
    get_filename_component(id "${g}" NAME_WE)
    add_test(NAME ${id} COMMAND ${Python3_EXECUTABLE} "${LXR_ROOT}/tools/emu_golden.py" check ${id}
        --render $<TARGET_FILE:lichomat-render> --out "${CMAKE_BINARY_DIR}/goldens-out")
    set_tests_properties(${id} PROPERTIES TIMEOUT 600)
endforeach()
# M14: determinism, slicing, the broken-variant check (spec 8.4, 12.1)
emu_render_tests(M14_repeat M14_slices M14_broken)
# M14: emu_golden.py's diff and windows on outputs made by the test, and the goldens
# against goldens.json
emu_render_tests(M14_diff M14_windows M14_inventory)
if(CMAKE_BUILD_TYPE STREQUAL "Release")
    emu_render_tests(M14_speed)	# spec 9.2: Release runs M14's speed check
endif()

# --- LICHOMAT Emu, tier 2 (spec 6, 9.2; plan R4) ---------------------------------------
# The app's plain C units and the engine build in every configuration (plan E4): they
# need no framework, so the sanitizer job tests them. LICHOMAT_EMU_APP adds the CoreAudio
# and CoreMIDI glue, the dev harness, the GUI and the bundle.
option(LICHOMAT_EMU_APP "Build LICHOMAT Emu.app, its device glue and the dev harness" ON)
set(EMU_APP_DIR "${EMU_DIR}/app")
set(EMU_APP_FLAGS ${EMU_SAN_FLAGS} -Wall -Wextra -Werror "SHELL:-ivfsoverlay ${EMU_OVERLAY}")
set(EMU_APP_UNIT_SOURCES "${EMU_APP_DIR}/engine/app_ring.c"
    "${EMU_APP_DIR}/engine/app_timemap.c" "${EMU_APP_DIR}/engine/app_midi.c"
    "${EMU_APP_DIR}/engine/app_midilist.c" "${EMU_APP_DIR}/engine/app_bind.c"
    "${EMU_APP_DIR}/engine/app_time.c" "${EMU_APP_DIR}/engine/app_card.c"
    "${EMU_APP_DIR}/engine/app_settings.c" "${EMU_APP_DIR}/engine/app_crash.c"
    "${EMU_APP_DIR}/engine/app_jackaudio.c")
add_library(emu_app_units OBJECT ${EMU_APP_UNIT_SOURCES})
target_include_directories(emu_app_units PUBLIC "${EMU_APP_DIR}/engine" "${EMU_DIR}/core" "${EMU_DIR}/common")
target_compile_options(emu_app_units PRIVATE ${EMU_APP_FLAGS})

# the firmware thread's code (plan Task 4); app_fw.c alone sees firmware headers (E12)
add_library(emu_app_engine OBJECT "${EMU_APP_DIR}/engine/app_engine.c")
target_include_directories(emu_app_engine PUBLIC "${EMU_APP_DIR}/engine" "${EMU_DIR}/core")
target_compile_options(emu_app_engine PRIVATE ${EMU_APP_FLAGS})
add_library(emu_app_fw OBJECT "${EMU_APP_DIR}/engine/app_fw.c")
target_link_libraries(emu_app_fw PRIVATE emu_fw_headers)
target_include_directories(emu_app_fw PRIVATE "${EMU_APP_DIR}/engine" "${EMU_DIR}/core")
target_compile_options(emu_app_fw PRIVATE -Wall -Wextra -Werror)

# The options of the app's tests: no emu_fw_headers, whose section define must not reach
# Apple's headers (spec 3.4)
add_library(emu_app_test_options INTERFACE)
target_include_directories(emu_app_test_options INTERFACE "${EMU_APP_DIR}/engine" "${EMU_APP_DIR}/mac"
    "${EMU_DIR}/common" "${EMU_DIR}/core" "${EMU_DIR}/tests" "${LXR_ROOT}/tests" "${CMAKE_BINARY_DIR}")
target_compile_options(emu_app_test_options INTERFACE ${EMU_APP_FLAGS})
target_compile_definitions(emu_app_test_options INTERFACE "EMU_TEST_CARDS=\"${EMU_DIR}/tests/cards\"")

# emu_add_app_test(<name> [ENGINE] [MAC] [FRAMEWORKS <f>...] IDS <id>...): emu/tests/<name>.c
# with the app's units; ENGINE adds the engine and the whole virtual device; MAC the glue.
# The targets named here appear in Tasks 4 and 6; a generator expression is only
# resolved for a test that uses it.
function(emu_add_app_test name)
    cmake_parse_arguments(ARG "ENGINE;MAC" "" "IDS;FRAMEWORKS" ${ARGN})
    set(objs $<TARGET_OBJECTS:emu_app_units>)
    if(ARG_ENGINE)
        list(APPEND objs $<TARGET_OBJECTS:emu_app_engine> $<TARGET_OBJECTS:emu_app_fw> ${EMU_DEVICE_OBJECTS})
    else()
        list(APPEND objs $<TARGET_OBJECTS:emu_hostfs>)
    endif()
    if(ARG_MAC)
        list(APPEND objs $<TARGET_OBJECTS:emu_app_mac>)
    endif()
    add_executable(${name} tests/${name}.c ${objs})
    target_link_libraries(${name} PRIVATE emu_app_test_options)
    foreach(f IN LISTS ARG_FRAMEWORKS)
        target_link_libraries(${name} PRIVATE "-framework ${f}")
    endforeach()
    foreach(id IN LISTS ARG_IDS)
        add_test(NAME ${id} COMMAND ${name} ${id})
        set_tests_properties(${id} PROPERTIES TIMEOUT 120 SKIP_RETURN_CODE 77)
    endforeach()
endfunction()

emu_add_app_test(test_app_bind IDS R4_bind)
emu_add_app_test(test_app_card IDS R4_card_order R4_card_stamp R4_card_state R4_card_import R4_card_export
    R4_card_project R4_card_seed R4_card_rollback R4_card_own R4_card_paths R4_card_projfail R4_card_projnew
    R4_card_projclean R4_card_projstale R4_card_projnobackup R4_card_noreturn R4_card_exportown)
target_compile_definitions(test_app_card PRIVATE "EMU_TEST_RENDER=\"$<TARGET_FILE:lichomat-render>\"")
add_dependencies(test_app_card lichomat-render)
emu_add_app_test(test_app_settings IDS R4_settings_roundtrip R4_settings_keep R5_settings_clock R4_crash_note R4_crash_trap
    R4_crash_thread R4_crash_once)
emu_add_app_test(test_app_ring IDS M18_ring_fill_drop M18_ring_wrap M18_ring_threads)
emu_add_app_test(test_app_timemap IDS M18_map_wall M18_map_drift M18_map_rate M18_map_jump M18_latency_table M18_entry_rule
    M18_reanchor_order R5_latency_input)
emu_add_app_test(test_app_jackaudio IDS R5_clk_frame R5_clk_render R5_edge_step R5_in_host_time R5_jackin_render)
emu_add_app_test(test_app_midi FRAMEWORKS CoreMIDI CoreFoundation IDS M18_midi_split M18_midi_usb_cin
    M18_midi_usb_transfer M18_midi_bytes M18_midi_din_asm M18_midi_usb_out M18_eventlist)
emu_add_app_test(test_app_engine ENGINE IDS M18_render_mix M18_render_underrun R4_engine_splash R4_engine_ring R4_engine_cardseq R4_engine_cardheld
    R4_engine_blockrate R4_engine_wall R4_engine_card R4_engine_generator R4_engine_open_bracket R4_engine_slow_first
    R4_engine_silent_open R4_engine_close_inflight R4_engine_late_point R4_engine_max_request R4_engine_cmd_delay
    R4_engine_power_dneg R4_engine_power_dnan R4_engine_power_dbig R4_engine_cmd_generator R4_engine_cmd_text
    R4_engine_cardswitch R4_engine_clockled R4_engine_snapshot_latch R4_engine_leadcarry
    R5_render_clock R5_engine_holdback R5_engine_clockout R5_engine_clockdown R5_engine_clocknone
    R5_engine_resetstale R5_engine_resetorder R5_engine_inskipped)
# the splash test expects the firmware's own version (appMain.c: "v" FIRMWARE_VERSION " unofficial"), not a fixed one
target_compile_definitions(test_app_engine PRIVATE "EMU_TEST_FW_VERSION=\"${EMU_FIRMWARE_VERSION}\"")
emu_add_app_test(test_app_m18 ENGINE IDS M18_midi_out_step M18_slave_90 M18_slave_128 M18_slave_174 M18_din_128
    M18_zero_d M18_out_start_phase M18_out_lead M18_out_stall M18_out_reopen M18_out_hang M18_out_jump
    R5_jack_slave)

# the vendored Dear ImGui is the 15 files of v1.92.9b, as its README pins them (plan Task 11)
add_test(NAME R4_imgui_pin COMMAND ${Python3_EXECUTABLE} "${EMU_DIR}/tests/app_test.py" --root "${LXR_ROOT}"
    --work "${CMAKE_BINARY_DIR}/app-test" R4_imgui_pin)

if(LICHOMAT_EMU_APP)
    set(EMU_APP_MAC_SOURCES "${EMU_APP_DIR}/mac/app_mach.c" "${EMU_APP_DIR}/mac/app_shell.c"
        "${EMU_APP_DIR}/mac/app_coreaudio.c" "${EMU_APP_DIR}/mac/app_coremidi.c")
    add_library(emu_app_mac OBJECT ${EMU_APP_MAC_SOURCES})
    target_include_directories(emu_app_mac PUBLIC "${EMU_APP_DIR}/mac" "${EMU_APP_DIR}/engine" "${EMU_DIR}/core"
        "${EMU_DIR}/common")
    target_compile_options(emu_app_mac PRIVATE ${EMU_APP_FLAGS})
    set(EMU_APP_FRAMEWORKS "-framework CoreFoundation")
    list(APPEND EMU_APP_FRAMEWORKS "-framework AudioToolbox" "-framework CoreAudio" "-framework CoreMIDI")
    set(EMU_APP_OBJECTS $<TARGET_OBJECTS:emu_app_mac> $<TARGET_OBJECTS:emu_app_units> $<TARGET_OBJECTS:emu_app_engine>
        $<TARGET_OBJECTS:emu_app_fw> ${EMU_DEVICE_OBJECTS})
    add_executable(lichomat-emu-dev "${EMU_APP_DIR}/dev/dev_main.c" ${EMU_APP_OBJECTS})
    target_include_directories(lichomat-emu-dev PRIVATE "${EMU_APP_DIR}/mac" "${EMU_APP_DIR}/engine" "${EMU_DIR}/core"
        "${EMU_DIR}/common")
    target_compile_options(lichomat-emu-dev PRIVATE ${EMU_APP_FLAGS})
    target_link_libraries(lichomat-emu-dev PRIVATE ${EMU_APP_FRAMEWORKS})
    set(EMU_APP_TEST ${Python3_EXECUTABLE} "${EMU_DIR}/tests/app_test.py" --dev $<TARGET_FILE:lichomat-emu-dev>
        --app $<TARGET_FILE:lichomat-emu> --shot $<TARGET_FILE:lichomat-emu-shot> --firmware "${CMAKE_BINARY_DIR}/m19/firmware.txt"
        --objects "${CMAKE_BINARY_DIR}/gui/objects.txt" --render $<TARGET_FILE:lichomat-render> --root "${LXR_ROOT}"
        --work "${CMAKE_BINARY_DIR}/app-test" --fwversion "${EMU_FIRMWARE_VERSION}")
    function(emu_app_tests)
        foreach(id IN LISTS ARGN)
            add_test(NAME ${id} COMMAND ${EMU_APP_TEST} ${id})
            set_tests_properties(${id} PROPERTIES TIMEOUT 120 SKIP_RETURN_CODE 77)
        endforeach()
    endfunction()
    emu_app_tests(R4_dev_headless R4_dev_import R4_dev_crash R4_dev_power R4_dev_afterpid R4_gui_version R4_gui_clash
        R4_shot)
    # fw 1.7 fixes: the LFO target with voi 0 after a blank card (tracker E4.13, sweep B11)
    emu_app_tests(E413_lfo_voice_0)
    emu_add_app_test(test_app_devices ENGINE MAC FRAMEWORKS AudioToolbox CoreAudio CoreMIDI CoreFoundation
        IDS R4_dev_coreaudio R4_dev_spread R4_dev_render_short R4_dev_coremidi R4_dev_midiout R4_dev_cardop R4_dev_relaunch R4_dev_stopwait R4_dev_period R5_dev_input R5_dev_input_verdict R5_ci_slice R5_ci_watch R5_ci_oversize
        R5_ci_samechannel R5_ci_release R5_shell_clockin)
    list(APPEND EMU_GATE_BINARIES $<TARGET_FILE:lichomat-emu-dev>)

    # --- the GUI: Dear ImGui on its Cocoa and Metal backends, the panel, the bundle (spec 6.6, 9.2; plan Task 12) ---
    set(EMU_IMGUI "${EMU_DIR}/third_party/imgui")
    if(NOT EXISTS "${EMU_IMGUI}/imgui.h")
        message(FATAL_ERROR "LICHOMAT_EMU_APP needs Dear ImGui in emu/third_party/imgui (plan R4 Task 11); "
            "configure with -DLICHOMAT_EMU_APP=OFF without it")
    endif()
    enable_language(CXX)
    enable_language(OBJCXX)
    set(CMAKE_CXX_STANDARD 17)
    set(CMAKE_CXX_STANDARD_REQUIRED ON)
    set(CMAKE_OBJCXX_STANDARD 17)
    set(CMAKE_OBJCXX_STANDARD_REQUIRED ON)
    set(CMAKE_CXX_FLAGS_DEBUG "-O0 -g")
    set(CMAKE_CXX_FLAGS_RELEASE "-O2 -DNDEBUG")	# no IM_ASSERT in a release
    set(CMAKE_OBJCXX_FLAGS_DEBUG "-O0 -g")
    set(CMAKE_OBJCXX_FLAGS_RELEASE "-O2 -DNDEBUG")
    add_library(emu_imgui OBJECT "${EMU_IMGUI}/imgui.cpp" "${EMU_IMGUI}/imgui_draw.cpp" "${EMU_IMGUI}/imgui_tables.cpp"
        "${EMU_IMGUI}/imgui_widgets.cpp" "${EMU_IMGUI}/backends/imgui_impl_metal.mm" "${EMU_IMGUI}/backends/imgui_impl_osx.mm")
    target_include_directories(emu_imgui SYSTEM PUBLIC "${EMU_IMGUI}" "${EMU_IMGUI}/backends")	# -Werror stays ours
    target_compile_definitions(emu_imgui PUBLIC IMGUI_DISABLE_DEFAULT_FONT)	# E23: Menlo is loaded at run time
    target_compile_options(emu_imgui PRIVATE -w ${EMU_SAN_FLAGS} "SHELL:-ivfsoverlay ${EMU_OVERLAY}"
        $<$<COMPILE_LANGUAGE:OBJCXX>:-fobjc-arc>)
    configure_file("${EMU_APP_DIR}/gui/Info.plist.in" "${CMAKE_BINARY_DIR}/Info.plist" @ONLY)
    add_executable(lichomat-emu MACOSX_BUNDLE "${EMU_APP_DIR}/gui/main.mm" "${EMU_APP_DIR}/gui/fonts.mm"
        "${EMU_APP_DIR}/gui/panel.cpp" "${EMU_APP_DIR}/gui/panel_font.c" "${EMU_APP_DIR}/gui/panel_layout.c"
        $<TARGET_OBJECTS:emu_imgui> ${EMU_APP_OBJECTS})
    target_include_directories(lichomat-emu PRIVATE "${EMU_APP_DIR}/gui" "${EMU_APP_DIR}/mac" "${EMU_APP_DIR}/engine"
        "${EMU_DIR}/core" "${EMU_DIR}/common" "${CMAKE_BINARY_DIR}")
    target_include_directories(lichomat-emu SYSTEM PRIVATE "${EMU_IMGUI}" "${EMU_IMGUI}/backends")	# panel.cpp, main.mm: -Werror
    target_compile_definitions(lichomat-emu PRIVATE IMGUI_DISABLE_DEFAULT_FONT)
    target_compile_options(lichomat-emu PRIVATE ${EMU_APP_FLAGS} $<$<COMPILE_LANGUAGE:OBJCXX>:-fobjc-arc>)
    set_target_properties(lichomat-emu PROPERTIES OUTPUT_NAME "LICHOMAT Emu"
        MACOSX_BUNDLE_INFO_PLIST "${CMAKE_BINARY_DIR}/Info.plist")
    target_link_libraries(lichomat-emu PRIVATE ${EMU_APP_FRAMEWORKS} "-framework Cocoa" "-framework Metal"
        "-framework MetalKit" "-framework QuartzCore" "-framework GameController" "-framework CoreText" "-framework AVFoundation")
    add_dependencies(lichomat-emu emu_render_build)
    # The nested renderer and the signatures (spec 6.7, 9.2) as a command of their own, so that a change
    # of lichomat-render alone copies and signs again: a POST_BUILD of the app would not run then.
    set(B "$<TARGET_BUNDLE_CONTENT_DIR:lichomat-emu>")
    add_custom_command(OUTPUT "${CMAKE_BINARY_DIR}/app-bundle.stamp"
        COMMAND ${CMAKE_COMMAND} -E copy $<TARGET_FILE:lichomat-render> "${B}/MacOS/lichomat-render"
        # the licences and the README, in the bundle as the renderer's package has them (spec 10.1); they go in before
        # the signing, which seals Resources
        COMMAND ${CMAKE_COMMAND} -E make_directory "${B}/Resources"
        COMMAND ${CMAKE_COMMAND} -E copy "${LXR_ROOT}/LICENSE" "${LXR_ROOT}/NOTICE.md" "${EMU_DIR}/README.md" "${B}/Resources/"
        COMMAND ${CMAKE_COMMAND} -E copy "${EMU_DIR}/libm/LICENSE" "${B}/Resources/LICENSE.arm-optimized-routines"
        COMMAND ${CMAKE_COMMAND} -E copy "${EMU_IMGUI}/LICENSE.txt" "${B}/Resources/LICENSE.dear-imgui"
        COMMAND /bin/sh -c "head -n 18 '${LXR_ROOT}/Middlewares/Third_Party/FatFs/src/ff.h' > '${B}/Resources/LICENSE.fatfs'"
        COMMAND codesign --force --sign - "${B}/MacOS/lichomat-render"	# the nested renderer first (spec 9.2)
        COMMAND codesign --force --sign - "$<TARGET_BUNDLE_DIR:lichomat-emu>"
        COMMAND ${CMAKE_COMMAND} -E touch "${CMAKE_BINARY_DIR}/app-bundle.stamp"
        DEPENDS lichomat-emu lichomat-render	# targets: rerun when either binary is relinked
            "${LXR_ROOT}/LICENSE" "${LXR_ROOT}/NOTICE.md" "${EMU_DIR}/README.md" "${EMU_DIR}/libm/LICENSE"
            "${EMU_IMGUI}/LICENSE.txt" "${LXR_ROOT}/Middlewares/Third_Party/FatFs/src/ff.h"
        VERBATIM)
    add_custom_target(emu_app_bundle ALL DEPENDS "${CMAKE_BINARY_DIR}/app-bundle.stamp")
    # M21 over the GUI binary too: Dear ImGui and the system frameworks must not bring a name or an unlicensed file in
    list(APPEND EMU_GATE_BINARIES $<TARGET_FILE:lichomat-emu>)

    # lichomat-emu-shot: lichomat-emu-dev with `shot FILE.png`, the app's panel drawn without a window from the newest
    # snapshot (dev/dev_shot.h), for the screenshots of the documentation (tools/emu_shots.py). The bundle does not hold
    # it. The panel, its fonts and Dear ImGui are the app's sources, compiled again for this executable.
    add_executable(lichomat-emu-shot "${EMU_APP_DIR}/dev/dev_main.c" "${EMU_APP_DIR}/dev/shot.mm"
        "${EMU_APP_DIR}/gui/fonts.mm" "${EMU_APP_DIR}/gui/panel.cpp" "${EMU_APP_DIR}/gui/panel_font.c"
        "${EMU_APP_DIR}/gui/panel_layout.c" $<TARGET_OBJECTS:emu_imgui> ${EMU_APP_OBJECTS})
    target_include_directories(lichomat-emu-shot PRIVATE "${EMU_APP_DIR}/dev" "${EMU_APP_DIR}/gui" "${EMU_APP_DIR}/mac"
        "${EMU_APP_DIR}/engine" "${EMU_DIR}/core" "${EMU_DIR}/common" "${CMAKE_BINARY_DIR}")
    target_include_directories(lichomat-emu-shot SYSTEM PRIVATE "${EMU_IMGUI}" "${EMU_IMGUI}/backends")
    target_compile_definitions(lichomat-emu-shot PRIVATE IMGUI_DISABLE_DEFAULT_FONT DEV_SHOT)
    target_compile_options(lichomat-emu-shot PRIVATE ${EMU_APP_FLAGS} $<$<COMPILE_LANGUAGE:OBJCXX>:-fobjc-arc>)
    # Cocoa and GameController for the Cocoa backend in emu_imgui, which this tool never starts
    target_link_libraries(lichomat-emu-shot PRIVATE ${EMU_APP_FRAMEWORKS} "-framework Cocoa" "-framework Metal"
        "-framework MetalKit" "-framework QuartzCore" "-framework GameController" "-framework CoreText"
        "-framework CoreGraphics" "-framework ImageIO")
    list(APPEND EMU_GATE_BINARIES $<TARGET_FILE:lichomat-emu-shot>)
    # R4_bundle: the signed bundle, its Resources and the README (spec 9.2, 10.3). emu_app_bundle is part of ALL,
    # so the build has made and signed it by the time ctest runs. --sanitized: any sanitizer runtime is linked from
    # the toolchain, which the otool check of the shipped (Release) build must not find.
    if(LICHOMAT_EMU_SANITIZE)
        set(emu_any_sanitizer 1)
    else()
        set(emu_any_sanitizer 0)
    endif()
    add_test(NAME R4_bundle COMMAND ${Python3_EXECUTABLE} "${EMU_DIR}/tests/app_test.py"
        --app "$<TARGET_BUNDLE_DIR:lichomat-emu>" --sanitized ${emu_any_sanitizer} --root "${LXR_ROOT}"
        --work "${CMAKE_BINARY_DIR}/app-test" R4_bundle)
    set_tests_properties(R4_bundle PROPERTIES TIMEOUT 120)
    # R4_gui_clash: every object of the app that is not the firmware's or app_fw.c, to be compared with the firmware's names
    file(GENERATE OUTPUT "${CMAKE_BINARY_DIR}/gui/objects.txt" CONTENT
        "$<JOIN:$<TARGET_OBJECTS:emu_imgui>,\n>\n$<JOIN:$<TARGET_OBJECTS:lichomat-emu>,\n>\n$<JOIN:$<TARGET_OBJECTS:emu_app_mac>,\n>\n$<JOIN:$<TARGET_OBJECTS:emu_app_units>,\n>\n$<JOIN:$<TARGET_OBJECTS:emu_app_engine>,\n>\n")

    # the LCD's glyphs and the panel's layout tables are plain C: what the window shows is checked without one (E24)
    emu_add_app_test(test_app_font IDS R4_panel_font R4_panel_layout R4_panel_fader)
    target_sources(test_app_font PRIVATE "${EMU_APP_DIR}/gui/panel_font.c" "${EMU_APP_DIR}/gui/panel_layout.c")
    target_include_directories(test_app_font PRIVATE "${EMU_APP_DIR}/gui")
endif()

# M21 (see above): the gate over what the binaries were built from, the app's harness included
add_test(NAME M21 COMMAND ${EMU_GATE} "${LXR_ROOT}" "${CMAKE_BINARY_DIR}" ${EMU_GATE_BINARIES})

# The temporary folders: every test above gets TMPDIR = a folder of this build,
# which emu_tmp_setup empties first and emu_tmp_clean checks last. A test removes
# what it makes there, also when it fails (emu_testTempDir() at exit, the
# renderer at every exit but codes 3 and 4); one that aborts leaves its folder,
# and emu_tmp_clean names it. render_test.py gives each case a folder of its own
# inside it, so that tests running in parallel (ctest -j) do not see each other's
# card copies. These two ids stay last: the list takes the tests defined so far.
set(EMU_TEST_TMP "${CMAKE_BINARY_DIR}/tmp")
get_property(emu_tests DIRECTORY PROPERTY TESTS)
set_property(TEST ${emu_tests} APPEND PROPERTY ENVIRONMENT "TMPDIR=${EMU_TEST_TMP}")
set_property(TEST ${emu_tests} APPEND PROPERTY FIXTURES_REQUIRED emu_tmp)
add_test(NAME emu_tmp_setup COMMAND ${CMAKE_COMMAND} -DMODE=setup "-DDIR=${EMU_TEST_TMP}"
    -P "${EMU_DIR}/tests/check_tmp.cmake")
add_test(NAME emu_tmp_clean COMMAND ${CMAKE_COMMAND} -DMODE=check "-DDIR=${EMU_TEST_TMP}"
    -P "${EMU_DIR}/tests/check_tmp.cmake")
set_tests_properties(emu_tmp_setup PROPERTIES FIXTURES_SETUP emu_tmp)
set_tests_properties(emu_tmp_clean PROPERTIES FIXTURES_CLEANUP emu_tmp)
