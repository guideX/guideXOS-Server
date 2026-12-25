cmake_minimum_required(VERSION 3.16)

project(guideXOSSecurity3H3R1RecoveryPilotNativeElf LANGUAGES CXX ASM)

if(CMAKE_HOST_WIN32 AND (NOT CMAKE_CXX_COMPILER_TARGET MATCHES "elf$" OR
                         NOT CMAKE_ASM_COMPILER_TARGET MATCHES "elf$"))
    message(FATAL_ERROR
        "SECURITY3H3R1 requires explicit C++ and ASM ELF compiler targets.")
endif()

set(CMAKE_CXX_STANDARD 11)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

set(GUIDEXOS_SAMPLE_ARCH "amd64")
get_filename_component(GUIDEXOS_SDK_ROOT "${CMAKE_CURRENT_LIST_DIR}/../.." ABSOLUTE)
get_filename_component(GUIDEXOS_REPO_ROOT "${GUIDEXOS_SDK_ROOT}/.." ABSOLUTE)
set(GUIDEXOS_APP_OUTPUT_DIR "" CACHE PATH
    "Isolated SECURITY3H3R1 package staging directory")
if(NOT GUIDEXOS_APP_OUTPUT_DIR)
    message(FATAL_ERROR "Set GUIDEXOS_APP_OUTPUT_DIR to an isolated directory")
endif()
set(GUIDEXOS_APP_BIN_DIR "${GUIDEXOS_APP_OUTPUT_DIR}/bin/${GUIDEXOS_SAMPLE_ARCH}")

# Fixed diagnostic bounds: 64 passes of 8,000,000 steps and two 200,000,000
# iteration RFLAGS loops. No manifest or user input controls guest work.
set(SECURITY3H3R1_PILOT_PASSES 64)
set(SECURITY3H3R1_RFLAGS_ITERATIONS 200000000)

if(CMAKE_HOST_WIN32 AND CMAKE_CXX_COMPILER_TARGET MATCHES "elf$")
    get_filename_component(GUIDEXOS_LLVM_BIN "${CMAKE_CXX_COMPILER}" DIRECTORY)
    find_program(GUIDEXOS_ELF_LINKER NAMES ld.lld lld HINTS "${GUIDEXOS_LLVM_BIN}")
    if(NOT GUIDEXOS_ELF_LINKER)
        message(FATAL_ERROR "An ELF-capable LLD linker is required for the Windows-hosted diagnostic build.")
    endif()
    add_library(security3h3r1pilot.objects OBJECT
        main.cpp ../schedulerpreemptionpilot/workload.S)
    target_include_directories(security3h3r1pilot.objects PRIVATE
        "${GUIDEXOS_SDK_ROOT}/include")
    target_compile_definitions(security3h3r1pilot.objects PRIVATE
        SECURITY3G_PILOT_PASSES=${SECURITY3H3R1_PILOT_PASSES}
        SECURITY3G_RFLAGS_PROBE_ITERATIONS=${SECURITY3H3R1_RFLAGS_ITERATIONS})
    target_compile_options(security3h3r1pilot.objects PRIVATE
        -O2 -ffreestanding -fno-builtin -fno-exceptions -fno-rtti
        -fno-stack-protector -fPIC -mno-red-zone)
    set(PILOT_ELF "${GUIDEXOS_APP_BIN_DIR}/schedulerpreemptionpilot.elf")
    add_custom_command(OUTPUT "${PILOT_ELF}"
        COMMAND "${CMAKE_COMMAND}" -E make_directory "${GUIDEXOS_APP_BIN_DIR}"
        COMMAND "${GUIDEXOS_ELF_LINKER}" -m elf_x86_64 -e gx_main
            --build-id=none -static --image-base=0x200000
            -o "${PILOT_ELF}" $<TARGET_OBJECTS:security3h3r1pilot.objects>
        COMMAND "${CMAKE_COMMAND}" -E copy_if_different
            "${CMAKE_CURRENT_LIST_DIR}/app.json" "${GUIDEXOS_APP_OUTPUT_DIR}/app.json"
        DEPENDS security3h3r1pilot.objects "${CMAKE_CURRENT_LIST_DIR}/app.json"
        COMMAND_EXPAND_LISTS
        COMMENT "Linking the bounded SECURITY3H3R1 AMD64 ELF diagnostic")
    add_custom_target(security3h3r1pilot.elf ALL DEPENDS "${PILOT_ELF}")
else()
    message(FATAL_ERROR "The SECURITY3H3R1 fixture is qualified only on Windows-hosted AMD64 ELF tools.")
endif()
