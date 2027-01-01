cmake_minimum_required(VERSION 3.25)

# Builds the same universal binary as the makefile, from the same sources and
# frameworks. The makefile remains the upstream build; this file adds
# out-of-tree builds, sanitizers, tests and a compile_commands.json that
# language servers can use.

# Must precede project() so the compiler checks already use it. The makefile
# targets macOS 10.13 for x86_64 and 11 for arm64; one target serves both here.
set(CMAKE_OSX_DEPLOYMENT_TARGET 11.0 CACHE STRING "Minimum macOS version")

project(sketchybar LANGUAGES C OBJC)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Debug CACHE STRING "Build type" FORCE)
endif()

# The makefile keeps assertions in its optimised build.
foreach(lang C OBJC)
    string(REPLACE "-DNDEBUG" "" CMAKE_${lang}_FLAGS_RELEASE "${CMAKE_${lang}_FLAGS_RELEASE}")
endforeach()

set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

set(SKETCHYBAR_ARCHITECTURES "x86_64;arm64" CACHE STRING "Architectures of the sketchybar binary")
set(SKETCHYBAR_SANITIZE "" CACHE STRING "Sanitizers for sketchybar and its tests: empty, address or thread")
set(SKETCHYBAR_CODESIGN_IDENTITY "" CACHE STRING "Code signing identity applied to sketchybar after linking")
option(SKETCHYBAR_LINK_COMPILE_COMMANDS "Point compile_commands.json in the source tree at this build directory" ON)

set(SRC ${CMAKE_CURRENT_SOURCE_DIR}/src)
set(PRIVATE_FRAMEWORKS /System/Library/PrivateFrameworks)

# The sources of the makefile, by layer (see tools/check-layers.sh).
set(SKETCHYBAR_SOURCES
    platform/context.c platform/display.c platform/display_nsscreen.m
    platform/layer.m platform/native_menu_windows.c platform/spaces.c
    platform/surface.c platform/window.c platform/window_reuse.c
    platform/workspace.m
    ipc/mach.c ipc/script.c
    render/alias.c render/animation.c render/background.c render/color.c
    render/font.c render/graph.c render/image.c render/shadow.c render/slider.c
    render/text.c
    event.c
    providers/app_windows.c providers/display_events.c providers/media.m
    providers/mouse.c providers/power.c providers/volume.c providers/wifi.m
    providers/workspace_observer.m
    core/bar.c core/bar_item.c core/bar_manager.c core/custom_events.c
    core/display_layout.c core/display_reconcile.c core/group.c core/hotload.c
    core/popup.c
    protocol/message.c protocol/protocol.c)
list(TRANSFORM SKETCHYBAR_SOURCES PREPEND ${SRC}/)

set(SKETCHYBAR_FRAMEWORKS
    "-framework Carbon" "-framework AppKit" "-framework QuartzCore"
    "-framework CoreAudio" "-framework CoreWLAN" "-framework CoreVideo"
    "-framework IOKit" "-framework SkyLight" "-framework DisplayServices"
    "-framework MediaRemote" bsm)

if(SKETCHYBAR_SANITIZE STREQUAL "address")
    set(SKETCHYBAR_SANITIZE_FLAGS -fsanitize=address,undefined -fno-sanitize-recover=undefined -fno-omit-frame-pointer)
elseif(SKETCHYBAR_SANITIZE STREQUAL "thread")
    set(SKETCHYBAR_SANITIZE_FLAGS -fsanitize=thread,undefined -fno-sanitize-recover=undefined -fno-omit-frame-pointer)
elseif(NOT SKETCHYBAR_SANITIZE STREQUAL "")
    message(FATAL_ERROR "SKETCHYBAR_SANITIZE must be empty, address or thread")
endif()

# Everything but main, which the message tests link against as well.
add_library(sketchybar_objects OBJECT ${SKETCHYBAR_SOURCES})
add_executable(sketchybar ${SRC}/sketchybar.c)

foreach(target sketchybar_objects sketchybar)
    set_target_properties(${target} PROPERTIES
        OSX_ARCHITECTURES "${SKETCHYBAR_ARCHITECTURES}"
        C_STANDARD 99 C_EXTENSIONS OFF
        OBJC_STANDARD 99 OBJC_EXTENSIONS OFF)
    target_include_directories(${target} PRIVATE ${SRC})
    target_compile_options(${target} PRIVATE
        # Every warning of -Wextra but the one that the signatures of callbacks
        # and of the handler tables raise.
        -Wall -Wextra -Wno-unused-parameter
        -Wmissing-prototypes -Wstrict-prototypes
        -Wshadow -Wformat=2 -Wconditional-uninitialized -Wunreachable-code
        -fvisibility=hidden -fno-common
        $<$<CONFIG:Release>:-O3 -ffast-math>
        ${SKETCHYBAR_SANITIZE_FLAGS})
endforeach()

set_target_properties(sketchybar PROPERTIES RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin)
target_link_options(sketchybar PRIVATE -F${PRIVATE_FRAMEWORKS} ${SKETCHYBAR_SANITIZE_FLAGS})
target_link_libraries(sketchybar PRIVATE sketchybar_objects ${SKETCHYBAR_FRAMEWORKS})

if(SKETCHYBAR_CODESIGN_IDENTITY)
    add_custom_command(TARGET sketchybar POST_BUILD
        COMMAND codesign -fs ${SKETCHYBAR_CODESIGN_IDENTITY} $<TARGET_FILE:sketchybar>
        VERBATIM)
endif()

# Unit tests of the fork, see docs/testing.md. They exercise code without
# opening windows or talking to the running bar.
enable_testing()

# The client prints the version before it contacts a daemon or the window server.
add_test(NAME version COMMAND sketchybar --version)
set_tests_properties(version PROPERTIES PASS_REGULAR_EXPRESSION "^sketchybar-v[0-9]+\\.[0-9]+\\.[0-9]+")

add_test(NAME layers COMMAND ${CMAKE_CURRENT_SOURCE_DIR}/tools/check-layers.sh)

# Adds a test executable built from the given sources, with the sources
# directory on the include path and the sanitizers of the build.
function(sketchybar_test name)
    add_executable(${name} ${ARGN})
    set_target_properties(${name} PROPERTIES
        RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/tests
        C_STANDARD 99 C_EXTENSIONS OFF)
    target_include_directories(${name} PRIVATE ${SRC})
    target_compile_options(${name} PRIVATE -UNDEBUG ${SKETCHYBAR_SANITIZE_FLAGS})
    target_link_options(${name} PRIVATE ${SKETCHYBAR_SANITIZE_FLAGS})
    add_test(NAME ${name} COMMAND ${name})
endfunction()

sketchybar_test(display_layout_tests tests/display/layout.c)
target_link_libraries(display_layout_tests PRIVATE "-framework CoreGraphics")

# The reconciliation runs against stubs of the bar manager and simulated
# displays, with a 50 ms quiet period and a 2 s settle period.
sketchybar_test(display_reconcile_tests tests/display/reconcile.c ${SRC}/core/display_reconcile.c)
target_compile_definitions(display_reconcile_tests PRIVATE
    "DISPLAY_RECONCILE_QUIET_NS=(50 * NSEC_PER_MSEC)"
    "DISPLAY_WAKE_SETTLE_NS=(2 * NSEC_PER_SEC)")
target_link_libraries(display_reconcile_tests PRIVATE "-framework CoreFoundation" "-framework CoreGraphics")

sketchybar_test(bar_level_tests tests/bar/level.c)
sketchybar_test(native_menu_switch_tests tests/bar/native_menu_switch.c)

# Includes window.c in the test translation unit to drive its internal
# post-decode callback with WindowServer and surface calls stubbed.
sketchybar_test(window_deferred_tests tests/window/deferred.c)
target_link_options(window_deferred_tests PRIVATE -F${PRIVATE_FRAMEWORKS})
target_link_libraries(window_deferred_tests PRIVATE ${SKETCHYBAR_FRAMEWORKS})

sketchybar_test(window_reuse_tests tests/window/reuse.c)
target_link_options(window_reuse_tests PRIVATE -F${PRIVATE_FRAMEWORKS})
target_link_libraries(window_reuse_tests PRIVATE ${SKETCHYBAR_FRAMEWORKS})

# The Mach receive callback runs on a private port instead of the bootstrap
# port, with a recording handler.
sketchybar_test(mach_server_tests tests/mach/server.c ${SRC}/ipc/mach.c)
target_link_libraries(mach_server_tests PRIVATE "-framework CoreFoundation" bsm)

# Event sends to a full queue time out; without the timeout the test hangs
# until CTest stops it.
sketchybar_test(mach_send_tests tests/mach/send.c ${SRC}/ipc/mach.c)
target_link_libraries(mach_send_tests PRIVATE "-framework CoreFoundation" bsm)
target_compile_definitions(mach_send_tests PRIVATE MACH_CLIENT_SEND_TIMEOUT_MS=200)
set_tests_properties(mach_send_tests PROPERTIES TIMEOUT 20)

# Scripts run in a temporary directory, with a one-second alarm.
sketchybar_test(script_tests tests/script/script.c ${SRC}/ipc/script.c)
target_compile_definitions(script_tests PRIVATE FORK_TIMEOUT=1)

sketchybar_test(reload_gate_tests tests/reload/gate.c ${SRC}/core/hotload.c)
target_link_options(reload_gate_tests PRIVATE -F${PRIVATE_FRAMEWORKS})
target_link_libraries(reload_gate_tests PRIVATE ${SKETCHYBAR_FRAMEWORKS})

# The CoreAudio listeners run on a foreign thread against stubs.
sketchybar_test(volume_listener_tests tests/volume/listener.c)
target_link_libraries(volume_listener_tests PRIVATE "-framework CoreFoundation" "-framework CoreAudio")
set_tests_properties(volume_listener_tests PROPERTIES TIMEOUT 20)

# Distributed notifications reach the observer through the run loop.
sketchybar_test(workspace_observer_tests tests/workspace/observer.m ${SRC}/providers/workspace_observer.m)
target_link_libraries(workspace_observer_tests PRIVATE "-framework AppKit" "-framework ApplicationServices")

# Count WindowServer registrations across a complete Desktop-window scan.
sketchybar_test(app_window_registration_tests tests/app_windows/registration.c ${SRC}/platform/spaces.c)
target_link_options(app_window_registration_tests PRIVATE -F${PRIVATE_FRAMEWORKS})
target_link_libraries(app_window_registration_tests PRIVATE ${SKETCHYBAR_FRAMEWORKS})

# The message handlers of the daemon, without bars and hence without windows
# (tests/message/harness.h).
function(sketchybar_message_test name source)
    sketchybar_test(${name} ${source} tests/message/harness.c)
    set_target_properties(${name} PROPERTIES OSX_ARCHITECTURES "${SKETCHYBAR_ARCHITECTURES}")
    target_link_options(${name} PRIVATE -F${PRIVATE_FRAMEWORKS})
    target_link_libraries(${name} PRIVATE sketchybar_objects ${SKETCHYBAR_FRAMEWORKS})
endfunction()

sketchybar_message_test(message_animation_tests tests/message/animation.c)
sketchybar_message_test(animator_lifetime_tests tests/message/animator_lifetime.c)
sketchybar_message_test(event_thread_tests tests/message/event_threads.c)
set_tests_properties(event_thread_tests PROPERTIES TIMEOUT 20)
sketchybar_message_test(message_protocol_tests tests/message/protocol.c)
sketchybar_message_test(message_bracket_tests tests/message/brackets.c)
sketchybar_message_test(message_input_tests tests/message/inputs.c)
sketchybar_message_test(message_windowserver_tests tests/message/windowserver.c)
sketchybar_message_test(refused_window_tests tests/message/refused_window.c)
sketchybar_message_test(message_memory_tests tests/message/memory.c)
sketchybar_message_test(port_lifetime_tests tests/message/port_lifetime.c)
sketchybar_message_test(mouse_global_tests tests/message/mouse_global.c)
sketchybar_message_test(message_removal_tests tests/message/removal.c)
sketchybar_message_test(mask_bounds_tests tests/message/mask_bounds.c)
sketchybar_message_test(space_snapshot_tests tests/message/space_snapshot.c)
sketchybar_message_test(space_notifications_tests tests/message/space_notifications.c)

# libFuzzer targets for the message protocol, see docs/testing.md. They need a
# clang that ships libFuzzer, which Apple's does not. Each also runs as a short
# CTest test, writing new inputs to the build directory.
option(SKETCHYBAR_FUZZ "Build the libFuzzer targets and run them as tests" OFF)
set(SKETCHYBAR_FUZZ_SECONDS 30 CACHE STRING "Seconds each fuzz target runs as a test")

if(SKETCHYBAR_FUZZ)
    set(SKETCHYBAR_FUZZ_FLAGS -fsanitize=fuzzer,address,undefined -fno-sanitize-recover=undefined)

    foreach(target tokens message)
        add_executable(fuzz_${target} tests/fuzz/${target}.c)
        target_include_directories(fuzz_${target} PRIVATE ${SRC})
        set_target_properties(fuzz_${target} PROPERTIES
            RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/fuzz
            C_STANDARD 99 C_EXTENSIONS OFF)
        target_compile_options(fuzz_${target} PRIVATE -g -UNDEBUG ${SKETCHYBAR_FUZZ_FLAGS})
        target_link_options(fuzz_${target} PRIVATE ${SKETCHYBAR_FUZZ_FLAGS})

        set(corpus ${CMAKE_BINARY_DIR}/fuzz/corpus/${target})
        file(MAKE_DIRECTORY ${corpus})
        add_test(NAME fuzz_${target}
            COMMAND fuzz_${target} -max_total_time=${SKETCHYBAR_FUZZ_SECONDS} -timeout=10 -print_final_stats=1
                -artifact_prefix=${CMAKE_BINARY_DIR}/fuzz/
                ${corpus} ${CMAKE_CURRENT_SOURCE_DIR}/tests/fuzz/corpus/${target})
    endforeach()

    # Exercise the daemon's command handlers with the message harness. Keep
    # every handler instrumented, but replace script execution and bootstrap
    # lookups; replies still travel through the harness's private Mach port.
    set(FUZZ_DOMAIN_SOURCES ${SKETCHYBAR_SOURCES})
    list(REMOVE_ITEM FUZZ_DOMAIN_SOURCES ${SRC}/ipc/script.c ${SRC}/ipc/mach.c)
    add_library(fuzz_mach OBJECT ${SRC}/ipc/mach.c)
    target_include_directories(fuzz_mach PRIVATE ${SRC})
    target_compile_definitions(fuzz_mach PRIVATE mach_get_bs_port=fuzz_mach_get_bs_port)
    target_compile_options(fuzz_mach PRIVATE ${SKETCHYBAR_FUZZ_FLAGS})

    add_executable(fuzz_domains tests/fuzz/domains.c tests/message/harness.c
        ${FUZZ_DOMAIN_SOURCES} $<TARGET_OBJECTS:fuzz_mach>)
    set_target_properties(fuzz_domains PROPERTIES
        RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/fuzz
        C_STANDARD 99 C_EXTENSIONS OFF
        OBJC_STANDARD 99 OBJC_EXTENSIONS OFF)
    target_include_directories(fuzz_domains PRIVATE ${SRC} ${CMAKE_CURRENT_SOURCE_DIR}/tests/message)
    target_compile_options(fuzz_domains PRIVATE -g -UNDEBUG ${SKETCHYBAR_FUZZ_FLAGS})
    target_link_options(fuzz_domains PRIVATE -F${PRIVATE_FRAMEWORKS} ${SKETCHYBAR_FUZZ_FLAGS})
    target_link_libraries(fuzz_domains PRIVATE ${SKETCHYBAR_FRAMEWORKS})

    set(domain_corpus ${CMAKE_BINARY_DIR}/fuzz/corpus/domains)
    file(MAKE_DIRECTORY ${domain_corpus})
    add_test(NAME fuzz_domains
        COMMAND fuzz_domains -max_total_time=${SKETCHYBAR_FUZZ_SECONDS} -max_len=514 -timeout=10 -print_final_stats=1
            -artifact_prefix=${CMAKE_BINARY_DIR}/fuzz/
            ${domain_corpus} ${CMAKE_CURRENT_SOURCE_DIR}/tests/fuzz/corpus/domains)
endif()

# Tools that inspect the running bar, see docs/testing.md. They are never run
# as tests.
option(SKETCHYBAR_BUILD_TOOLS "Build the tools that inspect the running bar" ON)

if(SKETCHYBAR_BUILD_TOOLS)
    add_executable(window_order tools/window_order.m)
    set_target_properties(window_order PROPERTIES
        RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/tools)
    target_compile_options(window_order PRIVATE -Wall -fobjc-arc)
    target_link_libraries(window_order PRIVATE "-framework Foundation" "-framework CoreGraphics")
endif()

# Editors that only look for compile_commands.json in the workspace root follow
# the most recently configured build directory.
if(SKETCHYBAR_LINK_COMPILE_COMMANDS AND NOT CMAKE_BINARY_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
    file(CREATE_LINK ${CMAKE_BINARY_DIR}/compile_commands.json
        ${CMAKE_CURRENT_SOURCE_DIR}/compile_commands.json SYMBOLIC)
endif()
