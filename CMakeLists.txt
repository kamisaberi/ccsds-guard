# File: /home/kami/ccsds-guard/CMakeLists.txt

cmake_minimum_required(VERSION 3.20)
project(ccsds_guard VERSION 1.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

set(CMAKE_SKIP_BUILD_RPATH FALSE)
set(CMAKE_BUILD_WITH_INSTALL_RPATH FALSE)
set(CMAKE_INSTALL_RPATH "/usr/local/lib")
set(CMAKE_INSTALL_RPATH_USE_LINK_PATH TRUE)

if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    add_compile_options(
        -O3
        -march=native
        -Wall
        -Wextra
        -Werror=return-type
        -fno-omit-frame-pointer
    )
endif()

include(GNUInstallDirs)
include(CMakePackageConfigHelpers)

include_directories(
    ${CMAKE_CURRENT_SOURCE_DIR}/include
    /home/kami/blackbox-sentinel/include
    /usr/local/include
)

find_package(Threads REQUIRED)
find_package(SentinelCenturyPillars QUIET PATHS /usr/local/lib/cmake/SentinelCenturyPillars)
find_library(BLACKBOX_LIB blackbox REQUIRED PATHS /usr/local/lib /usr/lib)
find_library(XINFER_LIB xinfer REQUIRED PATHS /usr/local/lib /usr/lib)
find_library(SENTINELFS_LIB sentinelfs REQUIRED PATHS /usr/local/lib /usr/lib)

message(STATUS "[ccsds-guard] Linked Blackbox Essential: ${BLACKBOX_LIB}")
message(STATUS "[ccsds-guard] Linked Xinfer Essential:   ${XINFER_LIB}")
message(STATUS "[ccsds-guard] Century Pillars SDK Found: ${SentinelCenturyPillars_FOUND}")

set(LIB_SOURCES
    src/core/tsc_clock.cpp
    src/ccsds/tc_frame.cpp
    src/ccsds/sec_frame.cpp
    src/stanag/stanag4586_dli.cpp
    src/defense/sliding_window.cpp
    src/defense/gps_spoof_detector.cpp
    src/defense/telemetry_desync.cpp
    src/defense/actuator_airgap.cpp
    src/pipeline/guard_engine.cpp
    src/defense/rover_slip_cbf.cpp
)

add_library(ccsds_guard SHARED ${LIB_SOURCES})
add_library(ccsds_guard_static STATIC ${LIB_SOURCES})
set_target_properties(ccsds_guard_static PROPERTIES OUTPUT_NAME ccsds_guard)

target_include_directories(ccsds_guard PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<BUILD_INTERFACE:/home/kami/blackbox-sentinel/include>
    $<BUILD_INTERFACE:/usr/local/include>
    $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
)
target_include_directories(ccsds_guard_static PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<BUILD_INTERFACE:/home/kami/blackbox-sentinel/include>
    $<BUILD_INTERFACE:/usr/local/include>
    $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
)

target_link_libraries(ccsds_guard PUBLIC
    -Wl,--no-as-needed
    ${BLACKBOX_LIB}
    ${XINFER_LIB}
    -Wl,--as-needed
    Threads::Threads
)

target_link_libraries(ccsds_guard_static PUBLIC
    -Wl,--no-as-needed
    ${BLACKBOX_LIB}
    ${XINFER_LIB}
    -Wl,--as-needed
    Threads::Threads
)

add_executable(ccsds-guard-ctl tools/ccsds_guard_ctl/main.cpp)
target_link_libraries(ccsds-guard-ctl PRIVATE
    ccsds_guard
    -Wl,--no-as-needed
    ${BLACKBOX_LIB}
    ${XINFER_LIB}
    -Wl,--as-needed
)

add_executable(aryo-aerospace tools/aryo_aerospace/main.cpp)
target_link_libraries(aryo-aerospace PRIVATE
    ccsds_guard
    ${SENTINELFS_LIB}
    -Wl,--no-as-needed
    ${BLACKBOX_LIB}
    ${XINFER_LIB}
    -Wl,--as-needed
)

add_library(ccsds_guard_dissector_plugin SHARED
    tools/sentinel_plugin/ccsds_guard_plugin.cpp
)
target_link_libraries(ccsds_guard_dissector_plugin PRIVATE
    ccsds_guard
    -Wl,--no-as-needed
    ${BLACKBOX_LIB}
    ${XINFER_LIB}
    -Wl,--as-needed
)
if(SentinelCenturyPillars_FOUND)
    target_link_libraries(ccsds_guard_dissector_plugin PRIVATE
        SentinelCenturyPillars::sentinel_century_pillars
    )
    target_compile_definitions(ccsds_guard_dissector_plugin PRIVATE
        SENTINEL_HAS_CENTURY_PILLARS=1
    )
endif()
set_target_properties(ccsds_guard_dissector_plugin PROPERTIES
    PREFIX ""
    OUTPUT_NAME "ccsds_guard_dissector_plugin"
)

add_executable(bench_latency benchmarks/bench_latency.cpp)
target_link_libraries(bench_latency PRIVATE
    ccsds_guard
    -Wl,--no-as-needed
    ${BLACKBOX_LIB}
    ${XINFER_LIB}
    -Wl,--as-needed
)


add_executable(bench_apples_to_apples benchmarks/bench_apples_to_apples.cpp)
target_link_libraries(bench_apples_to_apples PRIVATE
    ccsds_guard
    -Wl,--no-as-needed
    ${BLACKBOX_LIB}
    ${XINFER_LIB}
    -Wl,--as-needed
)


enable_testing()

add_executable(test_replay tests/test_replay_window.cpp)
target_link_libraries(test_replay PRIVATE
    ccsds_guard
    -Wl,--no-as-needed
    ${BLACKBOX_LIB}
    ${XINFER_LIB}
    -Wl,--as-needed
)
add_test(NAME TestReplay COMMAND test_replay)

add_executable(test_stanag tests/test_stanag_validation.cpp)
target_link_libraries(test_stanag PRIVATE
    ccsds_guard
    -Wl,--no-as-needed
    ${BLACKBOX_LIB}
    ${XINFER_LIB}
    -Wl,--as-needed
)
add_test(NAME TestStanag COMMAND test_stanag)

add_executable(test_plugin tests/test_sentinel_plugin.cpp)
target_link_libraries(test_plugin PRIVATE
    ccsds_guard
    -Wl,--no-as-needed
    ${BLACKBOX_LIB}
    ${XINFER_LIB}
    -Wl,--as-needed
    ${CMAKE_DL_LIBS}
)
add_test(NAME TestSentinelPlugin COMMAND test_plugin)

add_executable(test_tier1_tier2_pipeline tests/test_tier1_tier2_pipeline.cpp)
target_link_libraries(test_tier1_tier2_pipeline PRIVATE
    ccsds_guard
    -Wl,--no-as-needed
    ${BLACKBOX_LIB}
    ${XINFER_LIB}
    -Wl,--as-needed
    ${CMAKE_DL_LIBS}
)
add_test(NAME TestTier1Tier2Pipeline COMMAND test_tier1_tier2_pipeline)

add_executable(test_rover_slip tests/test_rover_slip.cpp)
target_link_libraries(test_rover_slip PRIVATE ccsds_guard)
add_test(NAME TestRoverSlip COMMAND test_rover_slip)

add_executable(test_ccsds133_compliance tests/test_ccsds133_compliance.cpp)
target_link_libraries(test_ccsds133_compliance PRIVATE ccsds_guard)
add_test(NAME TestCcsds133Compliance COMMAND test_ccsds133_compliance)

if(SentinelCenturyPillars_FOUND)
    add_executable(test_century_dispatch tests/test_century_dispatch.cpp)
    add_dependencies(test_century_dispatch ccsds_guard_dissector_plugin)
    target_compile_definitions(test_century_dispatch PRIVATE
        SENTINEL_PLUGIN_PATH="$<TARGET_FILE:ccsds_guard_dissector_plugin>"
    )
    target_link_libraries(test_century_dispatch PRIVATE
        ccsds_guard
        SentinelCenturyPillars::sentinel_century_pillars
        ${CMAKE_DL_LIBS}
    )
    add_test(NAME TestCenturyDispatchCcsds COMMAND test_century_dispatch)
endif()

install(TARGETS ccsds_guard ccsds_guard_static ccsds-guard-ctl aryo-aerospace ccsds_guard_dissector_plugin
    EXPORT CcsdsGuardTargets
    LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
    ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
)

install(TARGETS ccsds_guard_dissector_plugin
    DESTINATION /usr/local/lib/blackbox
)

install(DIRECTORY include/ DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})

set(CONFIG_INSTALL_DIR ${CMAKE_INSTALL_LIBDIR}/cmake/CcsdsGuard)
configure_package_config_file(
    cmake/CcsdsGuardConfig.cmake.in
    ${CMAKE_CURRENT_BINARY_DIR}/CcsdsGuardConfig.cmake
    INSTALL_DESTINATION ${CONFIG_INSTALL_DIR}
)
write_basic_package_version_file(
    ${CMAKE_CURRENT_BINARY_DIR}/CcsdsGuardConfigVersion.cmake
    VERSION ${PROJECT_VERSION}
    COMPATIBILITY SameMajorVersion
)

install(FILES
    ${CMAKE_CURRENT_BINARY_DIR}/CcsdsGuardConfig.cmake
    ${CMAKE_CURRENT_BINARY_DIR}/CcsdsGuardConfigVersion.cmake
    DESTINATION ${CONFIG_INSTALL_DIR}
)
install(EXPORT CcsdsGuardTargets
    FILE CcsdsGuardTargets.cmake
    NAMESPACE CcsdsGuard::
    DESTINATION ${CONFIG_INSTALL_DIR}
)

configure_file(
    cmake/ccsds_guard.pc.in
    ${CMAKE_CURRENT_BINARY_DIR}/ccsds_guard.pc
    @ONLY
)
install(FILES ${CMAKE_CURRENT_BINARY_DIR}/ccsds_guard.pc
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/pkgconfig
)


add_test(NAME TestAryoAerospaceCentury COMMAND $<TARGET_FILE:aryo-aerospace> verify-century)
add_test(NAME TestAryoAerospaceOnnx COMMAND $<TARGET_FILE:aryo-aerospace> verify-onnx)



# --- L4 Formal Verification CTest Targets (CBMC + Z3) ---
find_program(CBMC_BIN cbmc)
find_program(Z3_BIN z3)
find_package(Python3 COMPONENTS Interpreter QUIET)

if(CBMC_BIN)
    add_test(
        NAME TestCbmcCcsdsFormal
        COMMAND ${CBMC_BIN}
            -DCB_FORMAL_CBMC=1
            ${CMAKE_CURRENT_SOURCE_DIR}/tests/formal/cbmc_ccsds_proof.c
            --bounds-check
            --pointer-check
            --signed-overflow-check
            --unsigned-overflow-check
            --undefined-shift-check
            --unwind 66
            --unwinding-assertions
    )
endif()

if(Z3_BIN AND Python3_FOUND)
    add_test(
        NAME TestZ3CcsdsFormal
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/formal/z3_ccsds_proof.py
    )
endif()