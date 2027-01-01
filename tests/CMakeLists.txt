# Host tests for the LICHOMAT sequencer timing core
# (Core/Src/Soundengine/Sequencer/seq_core.c).
#
# A CMake project of its own, built with the host C compiler. It is not part of the
# firmware build, which always uses the arm-none-eabi toolchain file:
#
#   cmake -S tests -B build/host-tests -G Ninja -DCMAKE_BUILD_TYPE=Debug
#   cmake --build build/host-tests
#   ctest --test-dir build/host-tests --output-on-failure
#
# tools/check.sh and .github/workflows/build.yml run these steps.
#
# Copyright (C) 2026 Tomasz Krzywicki
# SPDX-License-Identifier: GPL-3.0-only
#
# Licensed under the GNU General Public License version 3, with the additional
# permission and terms in NOTICE.md. See LICENSE and NOTICE.md in the root of
# the repository.

cmake_minimum_required(VERSION 3.21)
project(lichomat_host_tests LANGUAGES C)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Debug CACHE STRING "Build type" FORCE)
endif()

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

get_filename_component(LXR_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/.." ABSOLUTE)
set(SEQC_CORE_SOURCE "${LXR_ROOT}/Core/Src/Soundengine/Sequencer/seq_core.c")

# Sanitizers, as for -fsanitize=. CI uses address,undefined. The default leaves out
# AddressSanitizer, because ASan binaries hang inside the macOS sandbox that Claude
# Code runs commands in.
set(SEQC_SANITIZE "undefined" CACHE STRING "Sanitizers for the host tests (e.g. address,undefined; empty = none)")
set(SEQC_TEST_TIMEOUT 120 CACHE STRING "Time limit per test in seconds")
option(SEQC_REQUIRE_ALL_TESTS "Fail if a test file listed below is missing" OFF)

# Options for everything built here.
add_library(seqc_options INTERFACE)
target_compile_options(seqc_options INTERFACE -Wall -Wextra -Werror)
if(SEQC_SANITIZE)
    target_compile_options(seqc_options INTERFACE
        -fsanitize=${SEQC_SANITIZE} -fno-sanitize-recover=all -fno-omit-frame-pointer)
    target_link_options(seqc_options INTERFACE -fsanitize=${SEQC_SANITIZE})
endif()
if(NOT WIN32)
    target_link_libraries(seqc_options INTERFACE m)
endif()

# The timing core, compiled from the firmware source. Only Core/Inc is on the
# include path and no HAL or CMSIS directory is, so an include of main.h or of a HAL
# header fails here. It gets the firmware's floating-point options
# (lxr_board_config in ../CMakeLists.txt), so the tests run the same optimisation
# model as the device; the tests themselves are built without them.
#
# An OBJECT library, as in the firmware build: as a static library, a core without
# symbols (an early skeleton) makes macOS ranlib print a "warning:" that
# tools/check.sh counts.
if(NOT EXISTS "${SEQC_CORE_SOURCE}")
    message(FATAL_ERROR "${SEQC_CORE_SOURCE} is missing: the host tests need the timing core")
endif()
add_library(seq_core OBJECT "${SEQC_CORE_SOURCE}")
target_include_directories(seq_core PUBLIC "${LXR_ROOT}/Core/Inc")
target_compile_options(seq_core PRIVATE -ffast-math -freciprocal-math)
target_link_libraries(seq_core PUBLIC seqc_options)

# The fake host (pattern data, song mode, recorder) and the runner header.
add_library(seqc_fake_host OBJECT fake_host.c)
target_include_directories(seqc_fake_host PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(seqc_fake_host PUBLIC seq_core)

enable_testing()

# T19 fills the event queue, which 7 tracks cannot do with SEQC_QUEUE_SIZE
# entries (see SEQC_QUEUE_CAPACITY in seq_core.c). It runs against a second copy
# of the core with a 16-entry queue.
add_library(seq_core_small_queue OBJECT "${SEQC_CORE_SOURCE}")
target_include_directories(seq_core_small_queue PUBLIC "${LXR_ROOT}/Core/Inc")
target_compile_definitions(seq_core_small_queue PRIVATE SEQC_QUEUE_CAPACITY=16)
target_compile_options(seq_core_small_queue PRIVATE -ffast-math -freciprocal-math)
target_link_libraries(seq_core_small_queue PUBLIC seqc_options)

# The queue tests (E1.16) count the queue elements the core writes and insert,
# pop and choke directly, through the test-only block of seq_core.h. They run
# against a copy of the core with SEQC_QUEUE_TEST, and the firmware's queue size.
add_library(seq_core_queue_test OBJECT "${SEQC_CORE_SOURCE}")
target_include_directories(seq_core_queue_test PUBLIC "${LXR_ROOT}/Core/Inc")
target_compile_definitions(seq_core_queue_test PUBLIC SEQC_QUEUE_TEST)
target_compile_options(seq_core_queue_test PRIVATE -ffast-math -freciprocal-math)
target_link_libraries(seq_core_queue_test PUBLIC seqc_options)

# The strict copies of the core (stage 1b, emulator spec §8.2). The emulator builds
# the firmware without -ffast-math and without fused multiply-adds, and with
# Clang's saturating float-to-int casts. Stage 1's T-tests run against these copies
# too, as the ctest ids <id>_strict; T19 needs its 16-entry queue here as well.
# GCC, which builds tests/ on Linux in CI, rejects -fno-strict-float-cast-overflow.
set(SEQC_STRICT_FP_OPTIONS -fno-fast-math -ffp-contract=off)
if(CMAKE_C_COMPILER_ID MATCHES "Clang")
    list(APPEND SEQC_STRICT_FP_OPTIONS -fno-strict-float-cast-overflow)
endif()
add_library(seq_core_strict OBJECT "${SEQC_CORE_SOURCE}")
target_include_directories(seq_core_strict PUBLIC "${LXR_ROOT}/Core/Inc")
target_compile_options(seq_core_strict PRIVATE ${SEQC_STRICT_FP_OPTIONS})
target_link_libraries(seq_core_strict PUBLIC seqc_options)

add_library(seq_core_strict_small_queue OBJECT "${SEQC_CORE_SOURCE}")
target_include_directories(seq_core_strict_small_queue PUBLIC "${LXR_ROOT}/Core/Inc")
target_compile_definitions(seq_core_strict_small_queue PRIVATE SEQC_QUEUE_CAPACITY=16)
target_compile_options(seq_core_strict_small_queue PRIVATE ${SEQC_STRICT_FP_OPTIONS})
target_link_libraries(seq_core_strict_small_queue PUBLIC seqc_options)

# seqc_add_test(<name> IDS <id>... [EXTRA <source>...] [CORE <library>] [STRICT_CORE <library>])
#
# Builds <name>.c (plus the EXTRA sources) with the fake host into the executable
# <name>, and registers one ctest test per id: ctest runs "<name> <id>", which
# runs the tests named <id> and <id>_... (seqc_test.h). The ids are the test ids
# of the spec (§13.1). CORE picks the core library (default seq_core). Until a
# test file exists, its line here only prints a note; with SEQC_REQUIRE_ALL_TESTS
# a missing file is an error. STRICT_CORE builds <name> once more as
# <name>_strict, against that library, and registers "<name>_strict <id>" as the
# ctest test <id>_strict.
function(seqc_add_test name)
    cmake_parse_arguments(ARG "" "CORE;STRICT_CORE" "IDS;EXTRA" ${ARGN})
    if(NOT ARG_CORE)
        set(ARG_CORE seq_core)
    endif()
    if(NOT EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/${name}.c")
        if(SEQC_REQUIRE_ALL_TESTS)
            message(FATAL_ERROR "tests/${name}.c is missing (${ARG_IDS})")
        endif()
        message(STATUS "host tests: tests/${name}.c not written yet (${ARG_IDS})")
        return()
    endif()
    add_executable(${name} ${name}.c ${ARG_EXTRA})
    # Both, directly: CMake links the objects of an OBJECT library only into
    # targets that name it, not through another OBJECT library.
    target_link_libraries(${name} PRIVATE seqc_fake_host ${ARG_CORE})
    foreach(id IN LISTS ARG_IDS)
        add_test(NAME ${id} COMMAND ${name} ${id})
        set_tests_properties(${id} PROPERTIES TIMEOUT ${SEQC_TEST_TIMEOUT})
    endforeach()
    if(ARG_STRICT_CORE)
        add_executable(${name}_strict ${name}.c ${ARG_EXTRA})
        target_link_libraries(${name}_strict PRIVATE seqc_fake_host ${ARG_STRICT_CORE})
        foreach(id IN LISTS ARG_IDS)
            add_test(NAME ${id}_strict COMMAND ${name}_strict ${id})
            set_tests_properties(${id}_strict PROPERTIES TIMEOUT ${SEQC_TEST_TIMEOUT})
        endforeach()
    endif()
endfunction()

# One file per area, in the order of the stage 1 tasks (tracker E1.x).
seqc_add_test(test_harness   IDS harness)            # E1.1  runner, fake host, song walk
if(TARGET test_harness)
    # a "FAIL harness_..." line fails the test even if the exit status were broken
    set_tests_properties(harness PROPERTIES FAIL_REGULAR_EXPRESSION "FAIL harness_")
endif()
seqc_add_test(test_layout    IDS layout step_micro vel_types)  # E1.2  Step and StepTiming layout; v0.6 the microtiming split, TrackTemplate; v0.7 the velocity and own templates
seqc_add_test(test_clock     IDS T1 STRICT_CORE seq_core_strict)                 # E1.3  master clock accuracy
seqc_add_test(test_tracks    IDS T10 STRICT_CORE seq_core_strict)                # E1.4  track counters, master wrap, pattern end
seqc_add_test(test_generate  IDS T2 T3 T4 T8 STRICT_CORE seq_core_strict)        # E1.5  grid, swing, shift, ratchet, probability
seqc_add_test(test_fire      IDS T7 T9 T15 STRICT_CORE seq_core_strict)          # E1.6  choke, mutes, note-off
seqc_add_test(test_lookahead IDS T11 T12 STRICT_CORE seq_core_strict)            # E1.7  pattern change, edits before the boundary
seqc_add_test(test_clockout  IDS T5 T6 STRICT_CORE seq_core_strict)              # E1.8  MIDI clock out, clock out pulses
seqc_add_test(test_roll      IDS T13 T14 STRICT_CORE seq_core_strict)            # E1.9  roll, recording phase, skip-once
seqc_add_test(test_slave     IDS T16 T18 STRICT_CORE seq_core_strict)            # E1.10 MIDI and jack slave, tempo estimate
seqc_add_test(test_transport IDS T17 STRICT_CORE seq_core_strict)                # E1.11 Start, Continue, Stop, SPP, song mode
seqc_add_test(test_overflow  IDS T19 EXTRA queue_equiv.c CORE seq_core_small_queue STRICT_CORE seq_core_strict_small_queue)  # E1.12 queue overflow, stats
seqc_add_test(test_fw17      IDS T20 EXTRA fw17_adapter.c STRICT_CORE seq_core_strict)  # E1.13 fw 1.7 replica (reference/)
seqc_add_test(test_tempo     IDS TT1 TT2 TT3 TT4 TT5 TT6 TT7 STRICT_CORE seq_core_strict)    # v0.2 V2 per-track tempo
seqc_add_test(test_groove    IDS HD1 HD2 HD3 HD4 STRICT_CORE seq_core_strict)    # v0.2 V4 delay and humanize
seqc_add_test(test_conditions IDS TC1 TC2 TC3 STRICT_CORE seq_core_strict)    # v0.2 V5 trig conditions
seqc_add_test(test_perform IDS RL1 RL2 SL1 STRICT_CORE seq_core_strict)    # v0.3 P1 rolls, P2 slide
seqc_add_test(test_lines   IDS LN1 LN2 LN3 LN4 LN5 STRICT_CORE seq_core_strict)    # v0.11 the bar and phrase lines a glide home arrives on
seqc_add_test(test_spread IDS SP1 SP2 SP3 STRICT_CORE seq_core_strict)    # v0.13 the early parts of a 16th later, the pattern read in place
seqc_add_test(test_slide IDS GL1)    # v0.3 P3 glide
seqc_add_test(test_itemtime  IDS seqc_itemtime STRICT_CORE seq_core_strict)    # v0.5 Task 2 seqc_itemTime()
seqc_add_test(test_micro     IDS micro_offsets templates micro_choke record_place EXTRA queue_equiv.c STRICT_CORE seq_core_strict)    # v0.6 Task 3 microtiming, templates (Task 7: record_place)
seqc_add_test(test_dynamics  IDS vel_scale vel_templates own_templates EXTRA queue_equiv.c STRICT_CORE seq_core_strict)    # v0.7 Task 3 velocity templates, own templates
# LICHOMAT v0.8 (plan v0.8 Tasks 2-3, G15): the pattern generator, plain C11, against the
# prototype's golden vectors, tools/gen/vectors.json, turned into a C header here
set(PGEN_SOURCE ${LXR_ROOT}/Core/Src/Soundengine/Sequencer/PatternGen.c)
# LICHOMAT v0.11: the rhythm page's claves and spreads
set(RHYTHM_SOURCE ${LXR_ROOT}/Core/Src/Soundengine/Sequencer/rhythm.c)
seqc_add_test(test_rhythm IDS RH1 RH2 RH3 RH4 RH5 RH6 RH7 RH8 EXTRA ${RHYTHM_SOURCE})
set(PGEN_VECTORS ${LXR_ROOT}/tools/gen/vectors.json)
if(NOT EXISTS "${PGEN_VECTORS}")
    message(FATAL_ERROR "${PGEN_VECTORS} is missing: the pattern generator's tests need it")
endif()
find_package(Python3 REQUIRED COMPONENTS Interpreter)
add_custom_command(OUTPUT ${CMAKE_CURRENT_BINARY_DIR}/pattern_gen_vectors.h
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/pattern_gen_vectors.py ${PGEN_VECTORS}
        ${CMAKE_CURRENT_BINARY_DIR}/pattern_gen_vectors.h
    DEPENDS ${PGEN_VECTORS} ${CMAKE_CURRENT_SOURCE_DIR}/pattern_gen_vectors.py VERBATIM)
seqc_add_test(test_pattern_gen IDS pgen_core pgen_vectors EXTRA ${PGEN_SOURCE}
    ${CMAKE_CURRENT_BINARY_DIR}/pattern_gen_vectors.h)    # v0.8 Tasks 2-3 the pattern generator
if(TARGET test_pattern_gen)
    target_include_directories(test_pattern_gen PRIVATE ${CMAKE_CURRENT_BINARY_DIR})
endif()
# LICHOMAT v0.8 (E10.17): the differential fuzz of the generator. tools/gen/fuzz_c.py sends random
# cases (masks of spec 11 included) through pattern_gen_fuzz, PatternGen.c as it is, and through the
# prototype tools/gen/gen.py, which must agree byte for byte; pgen_fuzz runs a fixed seed and count
add_executable(pattern_gen_fuzz pattern_gen_fuzz.c ${PGEN_SOURCE})
target_include_directories(pattern_gen_fuzz PRIVATE ${LXR_ROOT}/Core/Inc)
target_link_libraries(pattern_gen_fuzz PRIVATE seqc_options)
add_test(NAME pgen_fuzz COMMAND ${Python3_EXECUTABLE} ${LXR_ROOT}/tools/gen/fuzz_c.py
    $<TARGET_FILE:pattern_gen_fuzz> 3000 1)
set_tests_properties(pgen_fuzz PROPERTIES TIMEOUT ${SEQC_TEST_TIMEOUT})
# LICHOMAT v0.5 (plan Task 3): the voice scheduler, plain C11 like the core, with its test
# hooks (VSCHED_TEST); a second build with the fix-up's split cap 3 (S20) runs vsched_cap
set(VSCHED_SOURCE ${LXR_ROOT}/Core/Src/Soundengine/vsched.c)
seqc_add_test(test_vsched    IDS vsched_offsets vsched_window vsched_rings vsched_cap vsched_stamps EXTRA ${VSCHED_SOURCE})
if(TARGET test_vsched)
    target_compile_definitions(test_vsched PRIVATE VSCHED_TEST)
    add_executable(test_vsched_cap3 test_vsched.c ${VSCHED_SOURCE})
    target_link_libraries(test_vsched_cap3 PRIVATE seqc_fake_host seq_core)
    target_compile_definitions(test_vsched_cap3 PRIVATE VSCHED_TEST VSCHED_SPLIT_CAP=3)
    add_test(NAME vsched_cap3 COMMAND test_vsched_cap3 vsched_cap)
    set_tests_properties(vsched_cap3 PROPERTIES TIMEOUT ${SEQC_TEST_TIMEOUT})
endif()
seqc_add_test(test_queue     IDS queue EXTRA queue_equiv.c CORE seq_core_queue_test)  # E1.16, E1.18 queue order and real-time cost
seqc_add_test(test_syncq     IDS syncq EXTRA ${LXR_ROOT}/Core/Src/Soundengine/Sequencer/seq_syncq.c)  # E2.1  sync input queues (seq_platform)
seqc_add_test(test_cpumeter  IDS cpumeter EXTRA ${LXR_ROOT}/Core/Src/Soundengine/cpuMeter.c)  # E3.3 CPU meter
if(TARGET test_cpumeter)
    # cpuMeter_reset(), the test hook, exists only with CPUMETER_TEST (E4.1 F34)
    target_compile_definitions(test_cpumeter PRIVATE CPUMETER_TEST)
endif()
# LICHOMAT v0.13: the random words kept ahead (random.c), with a source of the test's own (RNG_TEST)
seqc_add_test(test_random    IDS RN1 RN2 RN3 EXTRA ${LXR_ROOT}/Core/Src/Soundengine/DSPAudio/random.c)
if(TARGET test_random)
    target_include_directories(test_random BEFORE PRIVATE stubs)
    target_include_directories(test_random SYSTEM PRIVATE ${LXR_ROOT}/Core/Inc)
    target_compile_definitions(test_random PRIVATE RNG_TEST _DEFAULT_SOURCE)
endif()

# The front-panel buttons (E2.7): test_buttons compiles the firmware's
# buttonHandler.c as it is. The headers in stubs/buttons/ and stubs/ come first
# on its include path and stand in for the FX bus, the HAL and FatFs. Core/Inc is
# a system directory for it, so that -Wextra warnings in fw 1.7 headers do not
# stop -Werror, and buttonHandler.c, fw 1.7 code that the firmware build checks,
# is compiled without warnings.
seqc_add_test(test_buttons   IDS buttons EXTRA ${LXR_ROOT}/Core/Src/buttonHandler.c ${LXR_ROOT}/Core/Src/Soundengine/MIDI/playTarget.c)  # E2.7  buttons of the global menu
if(TARGET test_buttons)
    target_include_directories(test_buttons BEFORE PRIVATE stubs/buttons stubs)
    target_include_directories(test_buttons SYSTEM PRIVATE ${LXR_ROOT}/Core/Inc)
    set_source_files_properties(${LXR_ROOT}/Core/Src/buttonHandler.c PROPERTIES COMPILE_OPTIONS -w)
endif()

# LICHOMAT v0.14: the four pots, adcPots.c as it is with the test's own menu page
seqc_add_test(test_pots      IDS PO1 PO2 PO3 PO4 PO5 EXTRA ${LXR_ROOT}/Core/Src/IO/adcPots.c)
if(TARGET test_pots)
    target_include_directories(test_pots BEFORE PRIVATE stubs/buttons stubs)
    target_include_directories(test_pots SYSTEM PRIVATE ${LXR_ROOT}/Core/Inc)
    target_compile_definitions(test_pots PRIVATE _DEFAULT_SOURCE INDTCMZ=)
    set_source_files_properties(${LXR_ROOT}/Core/Src/IO/adcPots.c PROPERTIES COMPILE_OPTIONS -w)
endif()

# LICHOMAT v0.11: the way back to the defaults, perfHome.c as it is with the test's own clock and sequencer
seqc_add_test(test_perfhome  IDS PH0 PH1 PH2 PH3 PH4 PH5 PH6 PH7 PH8 PH9 PH10 PH11 PH12 PH13 PH14
    PH15 PH16 PH17 PH18 PH19 PH20 PH21 PH22 EXTRA ${LXR_ROOT}/Core/Src/perfHome.c ${LXR_ROOT}/Core/Src/Soundengine/MIDI/playTarget.c)
if(TARGET test_perfhome)
    target_include_directories(test_perfhome BEFORE PRIVATE stubs/buttons stubs)
    target_include_directories(test_perfhome SYSTEM PRIVATE ${LXR_ROOT}/Core/Inc)
    # the test's own, beside those of the core every test links
    target_compile_definitions(test_perfhome PRIVATE seqc_currentBpm=test_currentBpm seqc_clockLost=test_clockLost)
endif()

# LICHOMAT v0.14: the display: menu.c, lcd.c and screensaver.c as they are, down to a model of the
# HD44780, with the interrupts let in between the main loop's writes. The three are compiled for
# ThreadSanitizer, which puts a call before each access to memory; its library is not linked, the
# calls are test_lcd.c's.
set(LCD_SOURCES
    ${LXR_ROOT}/Core/Src/menu/menu.c
    ${LXR_ROOT}/Core/Src/lcd.c
    ${LXR_ROOT}/Core/Src/menu/screensaver.c)
seqc_add_test(test_lcd       IDS LC1 LC2 LC3 LC4 LC5 LC6 LC7 LC8 LC9 LC10 LC11 EXTRA ${LCD_SOURCES} ${LXR_ROOT}/Core/Src/menu/Cc2Text.c ${LXR_ROOT}/Core/Src/Soundengine/MIDI/playTarget.c)
if(TARGET test_lcd)
    target_include_directories(test_lcd BEFORE PRIVATE stubs/lcd stubs/presets stubs)
    target_include_directories(test_lcd SYSTEM PRIVATE
        ${LXR_ROOT}/Core/Inc
        ${LXR_ROOT}/Middlewares/Third_Party/FatFs/src
        ${LXR_ROOT}/FATFS/Target)
    set_source_files_properties(${LCD_SOURCES} PROPERTIES
        COMPILE_OPTIONS "-w;-fno-sanitize=all;-fsanitize=thread;-DLCD_TEST_FIRMWARE")
    set_source_files_properties(${LXR_ROOT}/Core/Src/menu/Cc2Text.c PROPERTIES COMPILE_OPTIONS -w)
endif()

seqc_add_test(test_usbtx     IDS usbtx EXTRA ${LXR_ROOT}/Core/Src/Soundengine/USB/usb_midiTx.c)  # E2.8  USB MIDI out packets and ring

# The CC handler's table of original values (E4.5): test_midicc compiles the
# firmware's MidiParser.c with the stand-in headers in stubs/ (the HAL, the USB
# device class) and the firmware's own FX bus header. For this target the table,
# midiParser_originalCcValues, is a pointer to a 255-byte array, which the test
# points into a buffer with guard bytes around it.
seqc_add_test(test_midicc    IDS midicc EXTRA ${LXR_ROOT}/Core/Src/Soundengine/MIDI/MidiParser.c ${LXR_ROOT}/Core/Src/Soundengine/MIDI/playTarget.c)  # E4.5  CC values stay in their table; E4.8 the step page's Note On
if(TARGET test_midicc)
    target_include_directories(test_midicc BEFORE PRIVATE stubs)
    target_include_directories(test_midicc SYSTEM PRIVATE ${LXR_ROOT}/Core/Inc)
    target_compile_definitions(test_midicc PRIVATE "midiParser_originalCcValues=(*midiParser_ccTable)")
    set_source_files_properties(${LXR_ROOT}/Core/Src/Soundengine/MIDI/MidiParser.c PROPERTIES COMPILE_OPTIONS -w)
endif()

# The sequencer glue (E4.6): test_sequencer compiles the firmware's sequencer.c
# with the timing core, the stand-in headers in stubs/ (the HAL with the interrupt
# mask of the mailbox) and the firmware's own FX bus header. The song it edits is
# a buffer of the test with guard bytes after the 64 entries. stubs/seq_random_test.h
# is forced into sequencer.c: its probability draw, SEQ_RANDOM(), becomes the
# test's seqTest_random() (stage 1b F5). LICHOMAT v0.8 (plan v0.8 Task 4): with the pattern
# generator, PatternGen.c, which keeps its warnings (-w is sequencer.c's only).
seqc_add_test(test_sequencer IDS sequencer record_micro own_capture gen_glue rhythm_glue EXTRA ${LXR_ROOT}/Core/Src/Soundengine/Sequencer/sequencer.c ${PGEN_SOURCE} ${RHYTHM_SOURCE} ${LXR_ROOT}/Core/Src/Soundengine/MIDI/playTarget.c)  # E4.6  song page position, automation step; stage 1b F5 SEQ_RANDOM(); v0.8 Task 4 the generator's glue
if(TARGET test_sequencer)
    target_include_directories(test_sequencer BEFORE PRIVATE stubs)
    target_include_directories(test_sequencer SYSTEM PRIVATE ${LXR_ROOT}/Core/Inc)
    set_source_files_properties(${LXR_ROOT}/Core/Src/Soundengine/Sequencer/sequencer.c PROPERTIES
        COMPILE_OPTIONS "-w;-include;${CMAKE_CURRENT_SOURCE_DIR}/stubs/seq_random_test.h")
endif()

# The preset manager (E4.7): test_presets compiles the firmware's presetManager.c
# and frontPanelParser.c with the stand-in headers in stubs/presets/ (FatFs
# without the SD card driver) and stubs/ (the HAL), the firmware's FatFs header
# and configuration, and an in-memory card in the test. For this target
# currentFolder, savefileNames and mainParameters are pointers to arrays of their
# size, which the test points into buffers with guard bytes after the arrays.
seqc_add_test(test_presets   IDS presets pattern_block2 pattern_block3 user_templates EXTRA ${LXR_ROOT}/Core/Src/Preset/presetManager.c ${LXR_ROOT}/Core/Src/frontPanelParser.c ${LXR_ROOT}/Core/Src/Soundengine/MIDI/playTarget.c)  # E4.7  project re-save, kit and project slot numbers; E4.8 NRPN 121
if(TARGET test_presets)
    target_include_directories(test_presets BEFORE PRIVATE stubs/presets stubs)
    target_include_directories(test_presets SYSTEM PRIVATE
        ${LXR_ROOT}/Core/Inc
        ${LXR_ROOT}/Middlewares/Third_Party/FatFs/src
        ${LXR_ROOT}/FATFS/Target)
    target_compile_definitions(test_presets PRIVATE
        "currentFolder=(*preset_folderBuf)"
        "savefileNames=(*preset_namesTable)"
        "mainParameters=(*preset_mainTable)")
    set_source_files_properties(
        ${LXR_ROOT}/Core/Src/Preset/presetManager.c
        ${LXR_ROOT}/Core/Src/frontPanelParser.c
        PROPERTIES COMPILE_OPTIONS -w)
endif()

# The ping-pong delay (E4.8): test_delay compiles the firmware's Delay.c with the
# stand-in headers in stubs/ (the HAL with the CMSIS intrinsics of the delay).
# For this target FX_BUFFER is a pointer to an array of its size, which the test
# points into a buffer with guard entries after the array.
seqc_add_test(test_delay     IDS delay DY2 EXTRA ${LXR_ROOT}/Core/Src/Soundengine/DSPAudio/FX/Delay.c)  # E4.8  delay type switch; v0.4 the knobs while synced
if(TARGET test_delay)
    target_include_directories(test_delay BEFORE PRIVATE stubs)
    target_include_directories(test_delay SYSTEM PRIVATE ${LXR_ROOT}/Core/Inc)
    target_compile_definitions(test_delay PRIVATE "FX_BUFFER=(*delay_fxBuffer)")
    set_source_files_properties(${LXR_ROOT}/Core/Src/Soundengine/DSPAudio/FX/Delay.c PROPERTIES COMPILE_OPTIONS -w)
endif()

# LICHOMAT v0.4 (plan A2): the files that define TiltEq_*, setOnePoleCoef and calcOnePole,
# which the reverb calls (real functions, not header-inline)
set(ATMO_DSP_SOURCES
    ${LXR_ROOT}/Core/Src/Soundengine/DSPAudio/TiltEq.c
    ${LXR_ROOT}/Core/Src/Soundengine/DSPAudio/1PoleLp.c)
# LICHOMAT v0.4 (plan A2): the reverb and its tools with the stand-ins of test_delay. As
# with Delay.c, the firmware files build without warnings here (fw 1.7 has unused
# parameters and functions); test_atmo.c keeps -Wall -Wextra -Werror.
set(ATMO_REVERB_SOURCES
    ${LXR_ROOT}/Core/Src/Soundengine/DSPAudio/FX/Reverb.c
    ${LXR_ROOT}/Core/Src/Soundengine/DSPAudio/FX/VerbTools/AllpassDelay.c
    ${LXR_ROOT}/Core/Src/Soundengine/DSPAudio/FX/VerbTools/VerbDelay.c
    ${LXR_ROOT}/Core/Src/Soundengine/DSPAudio/FX/VerbTools/VerbKernels.c
    ${LXR_ROOT}/Core/Src/Soundengine/DSPAudio/FX/VerbTools/VerbModDelay.c
    ${LXR_ROOT}/Core/Src/Soundengine/DSPAudio/FX/VerbTools/sinCos.c)
seqc_add_test(test_atmo      IDS RV1 RV2 RV3 RV4 RV5 RV6 RV7 DK1 EXTRA ${LXR_ROOT}/Core/Src/Soundengine/DSPAudio/FX/atmo.c ${LXR_ROOT}/Core/Src/Soundengine/DSPAudio/FX/bed.c ${LXR_ROOT}/Core/Src/Soundengine/DSPAudio/FX/perfFx.c ${LXR_ROOT}/Core/Src/Soundengine/cpuMeter.c ${ATMO_REVERB_SOURCES} ${ATMO_DSP_SOURCES})  # v0.4 A2  every unit of the reverb carries signal; A7 RT60 at both rates, the stage; A8 freeze; A9 rumble; Q31 the tone
if(TARGET test_atmo)
    target_include_directories(test_atmo BEFORE PRIVATE stubs)
    target_include_directories(test_atmo SYSTEM PRIVATE ${LXR_ROOT}/Core/Inc)
    # plan A7: atmo.c, a firmware file, builds without warnings too
    set_source_files_properties(${ATMO_REVERB_SOURCES} ${ATMO_DSP_SOURCES}
        ${LXR_ROOT}/Core/Src/Soundengine/DSPAudio/FX/atmo.c PROPERTIES COMPILE_OPTIONS -w)
    # sinCos.c, TiltEq.c, TiltEq.h and 1PoleLp.h use M_PI, which the C library of Linux
    # defines under strict C11 only with _DEFAULT_SOURCE (as for test_dsp below)
    target_compile_definitions(test_atmo PRIVATE _DEFAULT_SOURCE)
endif()
# LICHOMAT v0.12: the reverb by blocks against its per-sample code
seqc_add_test(test_verbblock IDS VB1 VB2 VB3 VB4 VB5 EXTRA ${ATMO_REVERB_SOURCES} ${ATMO_DSP_SOURCES})
if(TARGET test_verbblock)
    target_include_directories(test_verbblock BEFORE PRIVATE stubs)
    target_include_directories(test_verbblock SYSTEM PRIVATE ${LXR_ROOT}/Core/Inc)
    target_compile_definitions(test_verbblock PRIVATE _DEFAULT_SOURCE)	# M_PI, as test_atmo
    # both sides rounded after each operation, on any host: the bits are compared
    target_compile_options(test_verbblock PRIVATE -ffp-contract=off)
endif()
# LICHOMAT v0.4 (plan A5, A6): the synced delay's arithmetic (fxsync.h) and the DJ filter's
# math (djfilter.h), both headers
seqc_add_test(test_fxsync    IDS DY1 DJ1 DJ2 DJ3 DJ4 DJ5 EXTRA ${LXR_ROOT}/Core/Src/Soundengine/DSPAudio/FX/DjFilter.c)  # v0.4 A5 synced delay, A6 DJ filter
if(TARGET test_fxsync)
    # DJ3, DJ4: DjFilter.c with the stand-in HAL (__SSAT)
    target_include_directories(test_fxsync BEFORE PRIVATE stubs)
    target_include_directories(test_fxsync SYSTEM PRIVATE ${LXR_ROOT}/Core/Inc)
    target_compile_definitions(test_fxsync PRIVATE _DEFAULT_SOURCE)	# M_PI, as test_atmo
endif()
# LICHOMAT v0.10: the macro effects of the PLAY screen; v0.12: GU, the guard, with a stand-in for the CPU meter
seqc_add_test(test_perffx    IDS PF1 PF2 PF3 PF5 PF6 PF7 PF8 PF9 PF10 PF11 PF12 PF13 PF14 GU1 GU2 GU3 GU4 GU5 GU6 GU7 GU8 GU9 GU10 GU11 GU12 EXTRA ${LXR_ROOT}/Core/Src/Soundengine/DSPAudio/FX/bed.c ${LXR_ROOT}/Core/Src/Soundengine/DSPAudio/FX/perfFx.c ${LXR_ROOT}/Core/Src/Soundengine/DSPAudio/FX/VerbTools/VerbKernels.c)
if(TARGET test_perffx)
    target_include_directories(test_perffx BEFORE PRIVATE stubs)
    target_include_directories(test_perffx SYSTEM PRIVATE ${LXR_ROOT}/Core/Inc)
    target_compile_definitions(test_perffx PRIVATE _DEFAULT_SOURCE)
endif()
# LICHOMAT v0.11: the void with the kit's reverb and the DJ filter, all of them the real ones; v0.14: the bed in it
seqc_add_test(test_void      IDS VO1 VO2 VO3 VO4 VO5 VO6 VO7 VO8 VO9 VO10 VO11 VO12 VO13 VO14 VO15 VO16 VO17 VO18 VO19 VO20 VO21 VO22 VO23 VO24 VO25 VO26 VO27 VO28 VO29 VO30 VO31 VO32 VO33 VO34 VO35 VO36 VO37 VO38 VO39 VO40 VO41 VO42 VO43 VO44 VO45 VO46 VO47 VO48 EXTRA ${LXR_ROOT}/Core/Src/Soundengine/cpuMeter.c ${LXR_ROOT}/Core/Src/Soundengine/DSPAudio/FX/atmo.c ${LXR_ROOT}/Core/Src/Soundengine/DSPAudio/FX/bed.c ${LXR_ROOT}/Core/Src/Soundengine/DSPAudio/FX/perfFx.c ${LXR_ROOT}/Core/Src/Soundengine/DSPAudio/FX/DjFilter.c ${ATMO_REVERB_SOURCES} ${ATMO_DSP_SOURCES})
if(TARGET test_void)
    target_include_directories(test_void BEFORE PRIVATE stubs)
    target_include_directories(test_void SYSTEM PRIVATE ${LXR_ROOT}/Core/Inc)
    target_compile_definitions(test_void PRIVATE _DEFAULT_SOURCE)	# M_PI, as test_atmo
endif()
# LICHOMAT v0.4 (plan A3): the preset manager calls the kit block's defaults and checks in
# atmo.c, which brings the reverb with it; built without warnings as presetManager.c is.
if(TARGET test_presets)
    target_sources(test_presets PRIVATE
        ${LXR_ROOT}/Core/Src/Soundengine/DSPAudio/FX/atmo.c ${LXR_ROOT}/Core/Src/Soundengine/DSPAudio/FX/bed.c ${LXR_ROOT}/Core/Src/Soundengine/DSPAudio/FX/perfFx.c ${LXR_ROOT}/Core/Src/Soundengine/cpuMeter.c ${ATMO_REVERB_SOURCES} ${ATMO_DSP_SOURCES}
        ${LXR_ROOT}/Core/Src/Soundengine/DSPAudio/FX/DjFilter.c)
    set_source_files_properties(${LXR_ROOT}/Core/Src/Soundengine/DSPAudio/FX/atmo.c
        ${LXR_ROOT}/Core/Src/Soundengine/DSPAudio/FX/DjFilter.c PROPERTIES COMPILE_OPTIONS -w)
    target_compile_definitions(test_presets PRIVATE _DEFAULT_SOURCE)	# M_PI, as test_atmo
endif()

# The sound engine's broken states (E4.9): test_dsp compiles the firmware's DSP
# files with the stand-in headers in stubs/ at -O3, as the device build has them.
# ResonantFilter.c, Oscillator.c and wavetable.c get the firmware's floating-point
# options, so that the compiler may remove a NaN test as GCC does on the device
# (clang removes more than GCC). Decay.c gets strict IEEE math: on the device the
# pitch EG's slope 127 divides by an exact 0, but under -ffast-math clang rewrites
# that expression to a division by a tiny number. A NaN or Inf converted to an
# integer sample is undefined in C; the device's VCVT gives 0 or saturates, so that
# check of UBSan is off for these files. ResonantFilter.c uses M_PI, which the
# firmware gets from its GNU C mode; the C library of Linux defines it under strict
# C11 only with _DEFAULT_SOURCE.
set(DSP_FAST_MATH_SOURCES
    ${LXR_ROOT}/Core/Src/Soundengine/DSPAudio/ResonantFilter.c
    ${LXR_ROOT}/Core/Src/Soundengine/DSPAudio/Oscillator.c
    ${LXR_ROOT}/Core/Src/Soundengine/DSPAudio/wavetable.c)
set(DSP_STRICT_MATH_SOURCES ${LXR_ROOT}/Core/Src/Soundengine/DSPAudio/Decay.c)
seqc_add_test(test_dsp       IDS dsp EXTRA ${DSP_FAST_MATH_SOURCES} ${DSP_STRICT_MATH_SOURCES})  # E4.9  filter NaN state, pitch EG slope, waveforms of 6 or more
if(TARGET test_dsp)
    target_include_directories(test_dsp BEFORE PRIVATE stubs)
    target_include_directories(test_dsp SYSTEM PRIVATE ${LXR_ROOT}/Core/Inc)
    target_compile_definitions(test_dsp PRIVATE _DEFAULT_SOURCE)
    set_source_files_properties(${DSP_FAST_MATH_SOURCES}
        PROPERTIES COMPILE_OPTIONS "-w;-O3;-ffast-math;-freciprocal-math;-fno-sanitize=float-cast-overflow")
    set_source_files_properties(${DSP_STRICT_MATH_SOURCES}
        PROPERTIES COMPILE_OPTIONS "-w;-O3;-fno-sanitize=float-cast-overflow")
endif()
# LICHOMAT v0.5 (plan Task 6): the voices rendered in parts (spec 9.1 dsp_split, id voice_split),
# with test_dsp's DSP files and options
set(VOICE_SPLIT_SOURCES
    ${LXR_ROOT}/Core/Src/Soundengine/DSPAudio/DrumVoice.c
    ${LXR_ROOT}/Core/Src/Soundengine/DSPAudio/Snare.c
    ${LXR_ROOT}/Core/Src/Soundengine/DSPAudio/CymbalVoice.c
    ${LXR_ROOT}/Core/Src/Soundengine/DSPAudio/HiHat.c
    ${LXR_ROOT}/Core/Src/Soundengine/DSPAudio/SlopeEg2.c
    ${LXR_ROOT}/Core/Src/Soundengine/DSPAudio/snapEg.c
    ${LXR_ROOT}/Core/Src/Soundengine/DSPAudio/transientGenerator.c
    ${LXR_ROOT}/Core/Src/Soundengine/DSPAudio/transientTables.c
    ${LXR_ROOT}/Core/Src/Soundengine/DSPAudio/distortion.c)
seqc_add_test(test_voicesplit IDS voice_split EXTRA ${VOICE_SPLIT_SOURCES} ${DSP_FAST_MATH_SOURCES}
    ${DSP_STRICT_MATH_SOURCES} ${LXR_ROOT}/Core/Src/Soundengine/DSPAudio/1PoleLp.c)
if(TARGET test_voicesplit)
    target_include_directories(test_voicesplit BEFORE PRIVATE stubs)
    target_include_directories(test_voicesplit SYSTEM PRIVATE ${LXR_ROOT}/Core/Inc)
    target_compile_definitions(test_voicesplit PRIVATE _DEFAULT_SOURCE)
    set_source_files_properties(${VOICE_SPLIT_SOURCES}
        PROPERTIES COMPILE_OPTIONS "-w;-O3;-ffast-math;-freciprocal-math;-fno-sanitize=float-cast-overflow")
endif()
# LICHOMAT v0.12: the voices' and the delay's loops against fw 1.7's own lines. voiceloops_fw.c
# includes the firmware files, as this test needs them in strict IEEE arithmetic, like the
# emulator's, and the lists above give their files -ffast-math
seqc_add_test(test_voiceloops IDS voice_loops EXTRA voiceloops_fw.c ${LXR_ROOT}/Core/Src/Soundengine/DSPAudio/wavetable.c)
if(TARGET test_voiceloops)
    target_include_directories(test_voiceloops BEFORE PRIVATE stubs)
    target_include_directories(test_voiceloops SYSTEM PRIVATE ${LXR_ROOT}/Core/Inc)
    target_compile_definitions(test_voiceloops PRIVATE _DEFAULT_SOURCE)
    set_source_files_properties(test_voiceloops.c PROPERTIES COMPILE_OPTIONS "${SEQC_STRICT_FP_OPTIONS}")
    set_source_files_properties(voiceloops_fw.c PROPERTIES COMPILE_OPTIONS "-w;-O2;${SEQC_STRICT_FP_OPTIONS}")
endif()
seqc_add_test(test_mixseg    IDS mixer_segments)  # v0.5 Task 7 the mixer's segments
if(TARGET test_mixseg)
    target_include_directories(test_mixseg BEFORE PRIVATE stubs)
    target_include_directories(test_mixseg SYSTEM PRIVATE ${LXR_ROOT}/Core/Inc)
endif()

# The modulation nodes (stage 1b F1): test_modnode compiles the firmware's
# modulationNode.c with the stand-in headers in stubs/. A node at destination 0,
# PAR_NONE, has no parameter pointer, and fw 1.7 read its original value through
# it at every CC 1.
seqc_add_test(test_modnode   IDS modnode EXTRA ${LXR_ROOT}/Core/Src/Soundengine/DSPAudio/modulationNode.c ${LXR_ROOT}/Core/Src/Soundengine/MIDI/playTarget.c)  # stage 1b F1  nodes at PAR_NONE keep their value
if(TARGET test_modnode)
    target_include_directories(test_modnode BEFORE PRIVATE stubs)
    target_include_directories(test_modnode SYSTEM PRIVATE ${LXR_ROOT}/Core/Inc)
    set_source_files_properties(${LXR_ROOT}/Core/Src/Soundengine/DSPAudio/modulationNode.c PROPERTIES COMPILE_OPTIONS -w)
endif()

# The float-to-uint32 conversion of the oscillators (stage 1b F6): test_f2u32
# checks f2u32_sat() (Core/Inc/Soundengine/DSPAudio/f2u32.h) at its edge values,
# and against arm64's FCVTZU on an arm64 host.
seqc_add_test(test_f2u32     IDS f2u32 f2i16_wrap f2i32_sat)  # stage 1b F6  saturating float-to-uint32; LICHOMAT F15  float-to-int16 as stored

# The codec's DMA buffers (stage 1b F7): test_dmabuf includes the firmware's
# AudioCodecManager.c itself, because the alignment of a definition is visible
# only in its own translation unit. The stand-in headers in stubs/ come first.
seqc_add_test(test_dmabuf    IDS dmabuf)  # stage 1b F7  4-byte aligned DMA buffers
if(TARGET test_dmabuf)
    target_include_directories(test_dmabuf BEFORE PRIVATE stubs)
    target_include_directories(test_dmabuf SYSTEM PRIVATE ${LXR_ROOT}/Core/Inc)
endif()
