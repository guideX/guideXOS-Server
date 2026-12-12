cmake_minimum_required(VERSION 3.16)

project(guideXOSSchedulerPreemptionPilotNativeElf LANGUAGES CXX ASM)

if(CMAKE_HOST_WIN32 AND (NOT CMAKE_CXX_COMPILER_TARGET MATCHES "elf$" OR
                         NOT CMAKE_ASM_COMPILER_TARGET MATCHES "elf$"))
    message(FATAL_ERROR
        "On Windows, the SECURITY3G pilot requires explicit C++ and ASM ELF compiler targets.")
endif()

set(CMAKE_CXX_STANDARD 11)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

set(GUIDEXOS_SAMPLE_ARCH "amd64" CACHE STRING "guideXOS app target architecture")
set_property(CACHE GUIDEXOS_SAMPLE_ARCH PROPERTY STRINGS amd64)
if(NOT GUIDEXOS_SAMPLE_ARCH STREQUAL "amd64")
    message(FATAL_ERROR "The SECURITY3G Timer Preemption Pilot currently supports amd64 only.")
endif()

get_filename_component(GUIDEXOS_SDK_ROOT "${CMAKE_CURRENT_LIST_DIR}/../.." ABSOLUTE)
get_filename_component(GUIDEXOS_REPO_ROOT "${GUIDEXOS_SDK_ROOT}/.." ABSOLUTE)
set(GUIDEXOS_APP_OUTPUT_DIR "${GUIDEXOS_REPO_ROOT}/Apps/SchedulerPreemptionPilot"
    CACHE PATH "Staging directory for the SECURITY3G pilot package")
set(GUIDEXOS_APP_BIN_DIR "${GUIDEXOS_APP_OUTPUT_DIR}/bin/${GUIDEXOS_SAMPLE_ARCH}")

set(SECURITY3G_PILOT_PASSES "32" CACHE STRING
    "Number of bounded 8,000,000-iteration passes in the SECURITY3G pilot (1-64)")
if(NOT SECURITY3G_PILOT_PASSES MATCHES "^[0-9]+$" OR
   SECURITY3G_PILOT_PASSES LESS 1 OR SECURITY3G_PILOT_PASSES GREATER 64)
    message(FATAL_ERROR "SECURITY3G_PILOT_PASSES must be an integer from 1 through 64.")
endif()

set(SECURITY3G_RFLAGS_PROBE_ITERATIONS "50000000" CACHE STRING
    "Bounded LOOP iterations for each SECURITY3G RFLAGS probe (1-1000000000)")
if(NOT SECURITY3G_RFLAGS_PROBE_ITERATIONS MATCHES "^[0-9]+$" OR
   SECURITY3G_RFLAGS_PROBE_ITERATIONS LESS 1 OR
   SECURITY3G_RFLAGS_PROBE_ITERATIONS GREATER 1000000000)
    message(FATAL_ERROR
        "SECURITY3G_RFLAGS_PROBE_ITERATIONS must be an integer from 1 through 1000000000.")
endif()

if(CMAKE_HOST_WIN32 AND CMAKE_CXX_COMPILER_TARGET MATCHES "elf$")
    # A Windows-hosted Clang build can emit ELF objects, but its normal CMake
    # executable link rule selects the host MinGW linker. Use LLD explicitly
    # for this opt-in ELF target so the resulting package stays ELF64.
    get_filename_component(GUIDEXOS_LLVM_BIN "${CMAKE_CXX_COMPILER}" DIRECTORY)
    find_program(GUIDEXOS_ELF_LINKER NAMES ld.lld lld HINTS "${GUIDEXOS_LLVM_BIN}")
    if(NOT GUIDEXOS_ELF_LINKER)
        message(FATAL_ERROR "An ELF-capable LLD linker is required for the Windows-hosted pilot build.")
    endif()
    add_library(schedulerpreemptionpilot.objects OBJECT main.cpp workload.S)
    set(PILOT_OBJECT_TARGET schedulerpreemptionpilot.objects)
    target_include_directories(${PILOT_OBJECT_TARGET} PRIVATE "${GUIDEXOS_SDK_ROOT}/include")
    target_compile_definitions(${PILOT_OBJECT_TARGET} PRIVATE
        SECURITY3G_PILOT_PASSES=${SECURITY3G_PILOT_PASSES}
        SECURITY3G_RFLAGS_PROBE_ITERATIONS=${SECURITY3G_RFLAGS_PROBE_ITERATIONS})
    target_compile_options(${PILOT_OBJECT_TARGET} PRIVATE
        -O2 -ffreestanding -fno-builtin -fno-exceptions -fno-rtti -fno-stack-protector
        -fno-pic -fno-pie -mno-red-zone)

    set(PILOT_ELF "${GUIDEXOS_APP_BIN_DIR}/schedulerpreemptionpilot.elf")
    add_custom_command(OUTPUT "${PILOT_ELF}"
        COMMAND "${CMAKE_COMMAND}" -E make_directory "${GUIDEXOS_APP_BIN_DIR}"
        COMMAND "${GUIDEXOS_ELF_LINKER}" -m elf_x86_64 -e gx_main
            --build-id=none -static --image-base=0x200000
            -o "${PILOT_ELF}" $<TARGET_OBJECTS:${PILOT_OBJECT_TARGET}>
        COMMAND "${CMAKE_COMMAND}" -E copy_if_different
            "${CMAKE_CURRENT_LIST_DIR}/app.json" "${GUIDEXOS_APP_OUTPUT_DIR}/app.json"
        DEPENDS ${PILOT_OBJECT_TARGET} "${CMAKE_CURRENT_LIST_DIR}/app.json"
        COMMAND_EXPAND_LISTS
        COMMENT "Linking and staging the AMD64 ELF SECURITY3G pilot")
    add_custom_target(schedulerpreemptionpilot.elf ALL DEPENDS "${PILOT_ELF}")
else()
    add_executable(schedulerpreemptionpilot.elf main.cpp workload.S)
    set(PILOT_OBJECT_TARGET schedulerpreemptionpilot.elf)
    target_include_directories(${PILOT_OBJECT_TARGET} PRIVATE "${GUIDEXOS_SDK_ROOT}/include")
    target_compile_definitions(${PILOT_OBJECT_TARGET} PRIVATE
        SECURITY3G_PILOT_PASSES=${SECURITY3G_PILOT_PASSES}
        SECURITY3G_RFLAGS_PROBE_ITERATIONS=${SECURITY3G_RFLAGS_PROBE_ITERATIONS})
    if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
        target_compile_options(${PILOT_OBJECT_TARGET} PRIVATE
            -O2 -ffreestanding -fno-builtin -fno-exceptions -fno-rtti -fno-stack-protector
            -fno-pic -fno-pie -mno-red-zone)
        target_link_options(${PILOT_OBJECT_TARGET} PRIVATE
            -nostdlib -static -no-pie -Wl,-e,gx_main -Wl,--build-id=none)
    endif()
    set_target_properties(${PILOT_OBJECT_TARGET} PROPERTIES
        RUNTIME_OUTPUT_DIRECTORY "${GUIDEXOS_APP_BIN_DIR}"
        OUTPUT_NAME "schedulerpreemptionpilot"
        SUFFIX ".elf")
    add_custom_command(TARGET ${PILOT_OBJECT_TARGET} POST_BUILD
        COMMAND "${CMAKE_COMMAND}" -E make_directory "${GUIDEXOS_APP_OUTPUT_DIR}"
        COMMAND "${CMAKE_COMMAND}" -E copy_if_different
            "${CMAKE_CURRENT_LIST_DIR}/app.json" "${GUIDEXOS_APP_OUTPUT_DIR}/app.json"
        COMMENT "Staging the SECURITY3G Timer Preemption Pilot package")
endif()
