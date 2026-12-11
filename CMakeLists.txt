cmake_minimum_required(VERSION 3.21)
project(DawnOfFate LANGUAGES CXX)

find_package(Python3 3.14 REQUIRED COMPONENTS Interpreter)
set(DAWN_OF_FATE_ISO ""
    CACHE FILEPATH "Local SLES-50922 ISO")

add_custom_target(inspect_disc
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tools/inspect_disc.py"
        "${DAWN_OF_FATE_ISO}"
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tools/inspect_game.py"
    BYPRODUCTS
        "${CMAKE_CURRENT_SOURCE_DIR}/reports/disc.json"
        "${CMAKE_CURRENT_SOURCE_DIR}/reports/elf.json"
        "${CMAKE_CURRENT_SOURCE_DIR}/reports/game.json"
    VERBATIM USES_TERMINAL
)


set(DAWN_EE_SOURCE "${CMAKE_CURRENT_SOURCE_DIR}/generated/ee")
if(EXISTS "${DAWN_EE_SOURCE}/sources.txt")
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${DAWN_EE_SOURCE}/sources.txt")
    file(STRINGS "${DAWN_EE_SOURCE}/sources.txt" DAWN_EE_UNITS)
    list(TRANSFORM DAWN_EE_UNITS PREPEND "${DAWN_EE_SOURCE}/")
    add_library(dawn_ee_objects OBJECT EXCLUDE_FROM_ALL
        ${DAWN_EE_UNITS}
        "${DAWN_EE_SOURCE}/register_functions.cpp"
    )
    target_compile_features(dawn_ee_objects PRIVATE cxx_std_20)
    target_include_directories(dawn_ee_objects PRIVATE
        "${DAWN_EE_SOURCE}"
        "${CMAKE_CURRENT_SOURCE_DIR}/third_party/PS2Recomp-0.4/ps2xRuntime/include"
        "${CMAKE_CURRENT_SOURCE_DIR}/third_party/PS2Recomp-0.4/ps2xRuntime/src/lib/Kernel"
    )
    if(MSVC)
        target_compile_options(dawn_ee_objects PRIVATE /bigobj)
    else()
        target_compile_options(dawn_ee_objects PRIVATE -msse4.1 -Wa,-mbig-obj)
    endif()
endif()

set(DAWN_VU_SOURCE "${CMAKE_CURRENT_SOURCE_DIR}/generated/vu")
if(EXISTS "${DAWN_VU_SOURCE}/vu_programs.cpp")
    add_library(dawn_vu STATIC
        "${DAWN_VU_SOURCE}/vu_programs.cpp"
        runtime/vu/vu_micro_memory.cpp
        runtime/vu/vu_micro_executor.cpp
        runtime/vu/vif1_stream.cpp
        runtime/vu/vif1_dma.cpp
        runtime/vu/dmac_vif1.cpp
    )
    target_compile_features(dawn_vu PUBLIC cxx_std_20)
    if(MSVC)
        target_compile_options(dawn_vu PRIVATE /fp:strict)
    else()
        target_compile_options(dawn_vu PRIVATE -ffp-contract=off)
    endif()
    target_include_directories(dawn_vu PUBLIC "${DAWN_VU_SOURCE}" runtime/vu)

    add_executable(vif1_stream_check EXCLUDE_FROM_ALL tests/vif1_stream_check.cpp)
    target_link_libraries(vif1_stream_check PRIVATE dawn_vu)
    add_executable(vif1_dma_check EXCLUDE_FROM_ALL tests/vif1_dma_check.cpp)
    target_link_libraries(vif1_dma_check PRIVATE dawn_ee_mmio)
    add_custom_target(check_vif1
        COMMAND vif1_stream_check
        COMMAND vif1_dma_check
        DEPENDS vif1_stream_check vif1_dma_check
        VERBATIM
    )
endif()

if(TARGET dawn_vu)
    set(DAWN_PS2_RUNTIME "${CMAKE_CURRENT_SOURCE_DIR}/third_party/PS2Recomp-0.4/ps2xRuntime")
    add_library(dawn_ee_mmio STATIC
        runtime/vu/ee_vif1.cpp
        "${DAWN_PS2_RUNTIME}/src/lib/ps2_memory.cpp"
        "${DAWN_PS2_RUNTIME}/src/lib/ps2_vif1_interpreter.cpp"
        "${DAWN_PS2_RUNTIME}/src/lib/ps2_gif_arbiter.cpp"
    )
    target_include_directories(dawn_ee_mmio PUBLIC "${DAWN_PS2_RUNTIME}/include")
    target_link_libraries(dawn_ee_mmio PUBLIC dawn_vu)
    if(NOT MSVC)
        target_compile_options(dawn_ee_mmio PUBLIC -msse4.1)
    endif()
endif()

option(DAWN_BUILD_GAME "Build the experimental Windows bootstrap executable" OFF)
if(DAWN_BUILD_GAME)
    if(NOT WIN32 OR NOT TARGET dawn_ee_objects OR NOT TARGET dawn_vu)
        message(FATAL_ERROR "The bootstrap requires Windows and generated EE/VU sources")
    endif()
    enable_language(C RC)
    add_subdirectory("${DAWN_PS2_RUNTIME}" build-ps2-runtime EXCLUDE_FROM_ALL)
    add_executable(DawnOfFate
        runtime/runner/main.cpp
        runtime/vu/ee_vif1.cpp
        $<TARGET_OBJECTS:dawn_ee_objects>
    )
    target_link_libraries(DawnOfFate PRIVATE ps2_runtime dawn_vu)
    # Nested recompiled EE calls use the native stack during guest startup.
    if(MSVC)
        target_link_options(DawnOfFate PRIVATE "LINKER:/STACK:8388608")
    else()
        target_link_options(DawnOfFate PRIVATE "LINKER:--stack,8388608")
    endif()
    if(NOT MSVC)
        target_compile_options(DawnOfFate PRIVATE $<$<COMPILE_LANGUAGE:CXX>:-msse4.1>)
        target_compile_options(ps2_runtime PRIVATE -msse4.1)
    endif()
    add_executable(asp_rpc_check EXCLUDE_FROM_ALL
        tests/asp_rpc_check.cpp
        $<TARGET_OBJECTS:dawn_ee_objects>
    )
    target_include_directories(asp_rpc_check PRIVATE "${DAWN_EE_SOURCE}")
    target_link_libraries(asp_rpc_check PRIVATE ps2_runtime)
    target_compile_features(asp_rpc_check PRIVATE cxx_std_20)
    if(NOT MSVC)
        target_compile_options(asp_rpc_check PRIVATE -msse4.1)
    endif()
    add_custom_target(check_asp_rpc
        COMMAND asp_rpc_check "${CMAKE_CURRENT_SOURCE_DIR}/extracted/SLES_509.22"
        DEPENDS asp_rpc_check
        VERBATIM
    )
    add_executable(sif_fileio_check EXCLUDE_FROM_ALL tests/sif_fileio_check.cpp)
    target_link_libraries(sif_fileio_check PRIVATE ps2_runtime)
    target_compile_features(sif_fileio_check PRIVATE cxx_std_20)
    if(NOT MSVC)
        target_compile_options(sif_fileio_check PRIVATE -msse4.1)
    endif()
    add_custom_target(check_fileio
        COMMAND sif_fileio_check "${CMAKE_CURRENT_SOURCE_DIR}/extracted"
        DEPENDS sif_fileio_check
        VERBATIM
    )
endif()
