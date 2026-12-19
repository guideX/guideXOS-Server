cmake_minimum_required(VERSION 3.16)
project(guideXOSHealthFixture LANGUAGES CXX)
get_filename_component(SDK_ROOT "${CMAKE_CURRENT_LIST_DIR}/../.." ABSOLUTE)
set(HEALTH_FIXTURE_STAGE "" CACHE PATH "Isolated package staging directory")
if(NOT HEALTH_FIXTURE_STAGE)
    message(FATAL_ERROR "Set HEALTH_FIXTURE_STAGE to an isolated directory")
endif()
add_library(healthfixture OBJECT main.cpp)
target_include_directories(healthfixture PRIVATE "${SDK_ROOT}/include")
target_compile_options(healthfixture PRIVATE -O2 -ffreestanding -fno-builtin
    -fno-exceptions -fno-rtti -fno-stack-protector -fPIC -mno-red-zone)
find_program(ELF_LLD NAMES ld.lld REQUIRED)
add_custom_target(stage_healthfixture ALL
    COMMAND "${CMAKE_COMMAND}" -E make_directory "${HEALTH_FIXTURE_STAGE}/bin/amd64"
    COMMAND "${ELF_LLD}" -m elf_x86_64 -e gx_main --build-id=none -static
        --image-base=0x200000 -o "${HEALTH_FIXTURE_STAGE}/bin/amd64/healthfixture.elf"
        $<TARGET_OBJECTS:healthfixture>
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different
        "${CMAKE_CURRENT_LIST_DIR}/app.json" "${HEALTH_FIXTURE_STAGE}/app.json"
    DEPENDS healthfixture COMMAND_EXPAND_LISTS)
