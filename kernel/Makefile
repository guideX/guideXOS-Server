# guideXOS Kernel Build System
#
# Copyright (c) 2024 guideX
#

# Detect OS for cross-platform compatibility
ifeq ($(OS),Windows_NT)
    MKDIR = if not exist "$(subst /,\,$1)" mkdir "$(subst /,\,$1)"
    RM = if exist "$(subst /,\,$1)" rmdir /s /q "$(subst /,\,$1)"
else
    MKDIR = mkdir -p $1
    RM = rm -rf $1
endif

# Resolve repository paths from this Makefile rather than from the caller's
# current directory.  The build wrappers invoke make from kernel/; absolute
# dependency paths keep the profile checks independent of that wrapper detail.
GUIDEXOS_KERNEL_DIR := $(abspath $(dir $(lastword $(MAKEFILE_LIST))))
GUIDEXOS_REPO_ROOT := $(abspath $(GUIDEXOS_KERNEL_DIR)/..)

# Detect architecture if not specified
ifndef ARCH
    ARCH := $(shell uname -m)
    ifeq ($(ARCH),x86_64)
        ARCH := amd64
    endif
    ifeq ($(ARCH),i686)
        ARCH := x86
    endif
    ifeq ($(ARCH),armv7l)
        ARCH := arm
    endif
    ifeq ($(ARCH),riscv64)
        ARCH := riscv64
    endif
endif

# Validate architecture
VALID_ARCHS := amd64 x86 arm arm64 ia64 sparc sparc64 riscv64 ppc64 loongarch64 mips64
ifeq ($(filter $(ARCH),$(VALID_ARCHS)),)
    $(error Invalid ARCH: $(ARCH). Valid options: $(VALID_ARCHS))
endif

# Output directories
BUILD_DIR := build/$(ARCH)
OBJ_DIR := $(BUILD_DIR)/obj
BIN_DIR := $(BUILD_DIR)/bin

# Kernel binary outputs
KERNEL_PE := $(BIN_DIR)/kernel.pe
KERNEL := $(BIN_DIR)/kernel.elf

# Architecture-specific settings (sets CXX, AS, LD, and ARCH_CFLAGS)
include arch/$(ARCH)/Makefile.arch
CC ?= $(subst g++,gcc,$(CXX))

MBEDTLS_GUIDEXOS_ENABLED := 0
MBEDTLS_GUIDEXOS_COMPILE_PROBE_ENABLED := 0
MBEDTLS_GUIDEXOS_LINK_ENABLED := 0
MBEDTLS_GUIDEXOS_REPO_ROOT := $(GUIDEXOS_REPO_ROOT)
MBEDTLS_GUIDEXOS_MANIFEST := $(GUIDEXOS_REPO_ROOT)/guidexos/mbedtls_sources.mk
MBEDTLS_GUIDEXOS_VERSION_HEADER := $(GUIDEXOS_REPO_ROOT)/third_party/mbedtls/include/mbedtls/version.h
ifeq ($(wildcard $(MBEDTLS_GUIDEXOS_MANIFEST)),)
$(error guideXOS Mbed TLS profile is missing; run ../scripts/bootstrap-mbedtls.ps1 -Install before building)
endif
ifneq ($(wildcard $(MBEDTLS_GUIDEXOS_MANIFEST)),)
include $(MBEDTLS_GUIDEXOS_MANIFEST)
ifeq ($(MBEDTLS_GUIDEXOS_COMPILE_READY),1)
MBEDTLS_GUIDEXOS_COMPILE_PROBE_ENABLED := 1
MBEDTLS_GUIDEXOS_ENABLED := 1
endif
ifeq ($(MBEDTLS_GUIDEXOS_LINK_READY),1)
MBEDTLS_GUIDEXOS_LINK_ENABLED := 1
endif
endif
ifeq ($(MBEDTLS_GUIDEXOS_LAYOUT_READY),0)
$(error guideXOS Mbed TLS dependency/profile is incomplete or generated files are missing; run ../scripts/bootstrap-mbedtls.ps1 -Install)
endif

# These prerequisites make kernel objects rebuild if the pinned dependency or
# tracked guideXOS profile changes.  Missing dependency/profile state is a
# hard build error above; there is no SourceMissing fallback for TLS anymore.
MBEDTLS_GUIDEXOS_IMPORT_STATE_DEPS := \
	$(wildcard $(GUIDEXOS_REPO_ROOT)/third_party/mbedtls) \
	$(wildcard $(GUIDEXOS_REPO_ROOT)/guidexos) \
	$(wildcard $(GUIDEXOS_REPO_ROOT)/third_party/mbedtls/include) \
	$(wildcard $(GUIDEXOS_REPO_ROOT)/third_party/mbedtls/include/mbedtls) \
	$(wildcard $(GUIDEXOS_REPO_ROOT)/third_party/mbedtls/library) \
	$(wildcard $(GUIDEXOS_REPO_ROOT)/third_party/mbedtls/tf-psa-crypto) \
	$(wildcard $(GUIDEXOS_REPO_ROOT)/guidexos/mbedtls_sources.mk) \
	$(wildcard $(GUIDEXOS_REPO_ROOT)/guidexos/mbedtls_config.h) \
	$(wildcard $(GUIDEXOS_REPO_ROOT)/guidexos/crypto_config.h) \
	$(wildcard $(GUIDEXOS_REPO_ROOT)/third_party/mbedtls/include/mbedtls/version.h)

# Common compiler flags
CFLAGS := -std=c++14 -ffreestanding -O2 -Wall -Wextra -fno-exceptions -fno-rtti
CFLAGS += -nostdlib -nostdinc++ -fno-builtin
CFLAGS += -DGXOS_BARE_METAL
# The release build wrapper forwards EXTRA_CFLAGS to make. Select the complete
# diagnostic profile here so C++ and NASM receive matching feature flags.
ifneq ($(findstring -DGXOS_S22R36_DIAGNOSTIC_BUILD,$(EXTRA_CFLAGS)),)
CPL3_DIAGNOSTIC := 1
CPL3_FAULT_RECOVERY_DIAGNOSTIC := 1
S22R30_TIMER_PREEMPTION_DIAGNOSTIC := 1
S22R31_CPL3_TERMINATION_DIAGNOSTIC := 1
S22R32_MULTITASK_DIAGNOSTIC := 1
S22R33_ISOLATION_DIAGNOSTIC := 1
S22R34_PROCESSOR_STATE_DIAGNOSTIC := 1
S22R36_PROTECTED_SYSCALL_DIAGNOSTIC := 1
endif
ifneq ($(findstring -DGXOS_S22R38_DIAGNOSTIC_BUILD,$(EXTRA_CFLAGS)),)
S22R37_PROTECTED_ELF_DIAGNOSTIC := 1
S22R38_PROTECTED_EXECUTION_DIAGNOSTIC := 1
endif
CPL3_DIAGNOSTIC ?= 0
ifeq ($(CPL3_DIAGNOSTIC),1)
CFLAGS += -DGXOS_ENABLE_CPL3_DIAGNOSTIC
endif
CPL3_FAULT_RECOVERY_DIAGNOSTIC ?= 0
ifeq ($(CPL3_FAULT_RECOVERY_DIAGNOSTIC),1)
ifneq ($(CPL3_DIAGNOSTIC),1)
$(error CPL3_FAULT_RECOVERY_DIAGNOSTIC=1 requires CPL3_DIAGNOSTIC=1)
endif
CFLAGS += -DGXOS_ENABLE_CPL3_FAULT_RECOVERY_DIAGNOSTIC
endif
S22R30_TIMER_PREEMPTION_DIAGNOSTIC ?= 0
ifeq ($(S22R30_TIMER_PREEMPTION_DIAGNOSTIC),1)
ifneq ($(CPL3_DIAGNOSTIC),1)
$(error S22R30_TIMER_PREEMPTION_DIAGNOSTIC=1 requires CPL3_DIAGNOSTIC=1)
endif
ifneq ($(CPL3_FAULT_RECOVERY_DIAGNOSTIC),1)
$(error S22R30_TIMER_PREEMPTION_DIAGNOSTIC=1 requires CPL3_FAULT_RECOVERY_DIAGNOSTIC=1)
endif
CFLAGS += -DGXOS_ENABLE_S22R30_TIMER_PREEMPTION_DIAGNOSTIC
ASFLAGS += -DGXOS_ENABLE_S22R30_TIMER_PREEMPTION_DIAGNOSTIC=1
endif
S22R31_CPL3_TERMINATION_DIAGNOSTIC ?= 0
ifeq ($(S22R31_CPL3_TERMINATION_DIAGNOSTIC),1)
ifneq ($(CPL3_DIAGNOSTIC),1)
$(error S22R31_CPL3_TERMINATION_DIAGNOSTIC=1 requires CPL3_DIAGNOSTIC=1)
endif
ifneq ($(CPL3_FAULT_RECOVERY_DIAGNOSTIC),1)
$(error S22R31_CPL3_TERMINATION_DIAGNOSTIC=1 requires CPL3_FAULT_RECOVERY_DIAGNOSTIC=1)
endif
ifneq ($(S22R30_TIMER_PREEMPTION_DIAGNOSTIC),1)
$(error S22R31_CPL3_TERMINATION_DIAGNOSTIC=1 requires S22R30_TIMER_PREEMPTION_DIAGNOSTIC=1)
endif
CFLAGS += -DGXOS_ENABLE_S22R31_CPL3_TERMINATION_DIAGNOSTIC
ASFLAGS += -DGXOS_ENABLE_S22R31_CPL3_TERMINATION_DIAGNOSTIC=1
endif
S22R32_MULTITASK_DIAGNOSTIC ?= 0
ifeq ($(S22R32_MULTITASK_DIAGNOSTIC),1)
ifneq ($(S22R31_CPL3_TERMINATION_DIAGNOSTIC),1)
$(error S22R32_MULTITASK_DIAGNOSTIC=1 requires S22R31_CPL3_TERMINATION_DIAGNOSTIC=1)
endif
CFLAGS += -DGXOS_ENABLE_S22R32_MULTITASK_DIAGNOSTIC
ASFLAGS += -DGXOS_ENABLE_S22R32_MULTITASK_DIAGNOSTIC=1
endif
S22R33_ISOLATION_DIAGNOSTIC ?= 0
ifeq ($(S22R33_ISOLATION_DIAGNOSTIC),1)
ifneq ($(S22R32_MULTITASK_DIAGNOSTIC),1)
$(error S22R33_ISOLATION_DIAGNOSTIC=1 requires S22R32_MULTITASK_DIAGNOSTIC=1)
endif
CFLAGS += -DGXOS_ENABLE_S22R33_ISOLATION_DIAGNOSTIC
ASFLAGS += -DGXOS_ENABLE_S22R33_ISOLATION_DIAGNOSTIC=1
endif
S22R34_PROCESSOR_STATE_DIAGNOSTIC ?= 0
ifeq ($(S22R34_PROCESSOR_STATE_DIAGNOSTIC),1)
ifneq ($(S22R33_ISOLATION_DIAGNOSTIC),1)
$(error S22R34_PROCESSOR_STATE_DIAGNOSTIC=1 requires S22R33_ISOLATION_DIAGNOSTIC=1)
endif
CFLAGS += -DGXOS_ENABLE_S22R34_PROCESSOR_STATE_DIAGNOSTIC
ASFLAGS += -DGXOS_ENABLE_S22R34_PROCESSOR_STATE_DIAGNOSTIC=1
endif
S22R36_PROTECTED_SYSCALL_DIAGNOSTIC ?= 0
ifeq ($(S22R36_PROTECTED_SYSCALL_DIAGNOSTIC),1)
ifneq ($(S22R34_PROCESSOR_STATE_DIAGNOSTIC),1)
$(error S22R36_PROTECTED_SYSCALL_DIAGNOSTIC=1 requires S22R34_PROCESSOR_STATE_DIAGNOSTIC=1)
endif
ifeq ($(findstring -DGXOS_PUBLIC_PREVIEW_SECURITY_PROFILE,$(EXTRA_CFLAGS)),)
$(error S22R36_PROTECTED_SYSCALL_DIAGNOSTIC=1 requires the S22R18 Public Preview security profile)
endif
CFLAGS += -DGXOS_ENABLE_S22R36_PROTECTED_SYSCALL_DIAGNOSTIC
ASFLAGS += -DGXOS_ENABLE_S22R36_PROTECTED_SYSCALL_DIAGNOSTIC=1
endif
# Fixed S22R37 diagnostic foundation. No public launch entry is enabled.
S22R37_PROTECTED_ELF_DIAGNOSTIC ?= 0
ifeq ($(S22R37_PROTECTED_ELF_DIAGNOSTIC),1)
ifneq ($(S22R36_PROTECTED_SYSCALL_DIAGNOSTIC),1)
$(error S22R37_PROTECTED_ELF_DIAGNOSTIC=1 requires S22R36_PROTECTED_SYSCALL_DIAGNOSTIC=1)
endif
ifeq ($(findstring -DGXOS_PUBLIC_PREVIEW_SECURITY_PROFILE,$(EXTRA_CFLAGS)),)
$(error S22R37_PROTECTED_ELF_DIAGNOSTIC=1 requires the Public Preview security profile)
endif
CFLAGS += -DGXOS_ENABLE_S22R37_PROTECTED_ELF_DIAGNOSTIC
endif
# The execution gate is available only with the authenticated fixed image.
S22R38_PROTECTED_EXECUTION_DIAGNOSTIC ?= 0
ifeq ($(S22R38_PROTECTED_EXECUTION_DIAGNOSTIC),1)
ifneq ($(S22R37_PROTECTED_ELF_DIAGNOSTIC),1)
$(error S22R38 requires S22R37_PROTECTED_ELF_DIAGNOSTIC=1)
endif
CFLAGS += -DGXOS_ENABLE_S22R38_PROTECTED_EXECUTION_DIAGNOSTIC
ASFLAGS += -DGXOS_ENABLE_S22R38_PROTECTED_EXECUTION_DIAGNOSTIC=1
endif
FAT_MOUNT_DIAGNOSTICS ?= 0
ifeq ($(FAT_MOUNT_DIAGNOSTICS),1)
CFLAGS += -DGXOS_FAT_MOUNT_DIAGNOSTICS
endif
RAMDISK_STAGE_FINGERPRINTS ?= 0
ifeq ($(RAMDISK_STAGE_FINGERPRINTS),1)
CFLAGS += -DGXOS_RAMDISK_STAGE_FINGERPRINTS
endif
RAMDISK_INTEGRITY_DIAGNOSTICS ?= 0
ifeq ($(RAMDISK_INTEGRITY_DIAGNOSTICS),1)
CFLAGS += -DGXOS_RAMDISK_INTEGRITY_DIAGNOSTICS
ASFLAGS += -DGXOS_RAMDISK_INTEGRITY_DIAGNOSTICS=1
endif
CFLAGS += -I. -I.. -Icore/include -Iarch/$(ARCH)/include
CFLAGS += $(EXTRA_CFLAGS)
ifneq ($(findstring -DGXOS_S22R51_NOTEPAD,$(EXTRA_CFLAGS)),)
ifeq ($(findstring -DGXOS_ENABLE_S22R42_PROTECTED_WINDOWS,$(EXTRA_CFLAGS)),)
$(error S22R51 Notepad requires protected windows)
endif
ifneq ($(filter -DGXOS_S22R49_PAINT -DGXOS_S22R47_CALCULATOR -DGXOS_ENABLE_S22R43_TALLY_COUNTER,$(EXTRA_CFLAGS)),)
$(error S22R51 Notepad requires an exclusive application profile)
endif
endif
ifneq ($(findstring -DGXOS_S22R49_PAINT,$(EXTRA_CFLAGS)),)
ifeq ($(findstring -DGXOS_ENABLE_S22R42_PROTECTED_WINDOWS,$(EXTRA_CFLAGS)),)
$(error S22R49 Paint requires protected windows)
endif
ifneq ($(filter -DGXOS_S22R47_CALCULATOR -DGXOS_ENABLE_S22R43_TALLY_COUNTER,$(EXTRA_CFLAGS)),)
$(error S22R49 Paint requires an exclusive application profile)
endif
endif
ifneq ($(findstring -DGXOS_S22R47_CALCULATOR,$(EXTRA_CFLAGS)),)
ifeq ($(findstring -DGXOS_ENABLE_S22R42_PROTECTED_WINDOWS,$(EXTRA_CFLAGS)),)
$(error S22R47 Calculator requires protected windows)
endif
ifneq ($(findstring -DGXOS_ENABLE_S22R43_TALLY_COUNTER,$(EXTRA_CFLAGS)),)
$(error S22R47 Calculator and tally profiles are exclusive)
endif
endif
ifneq ($(findstring -DGXOS_ENABLE_S22R43R2_SECURITY_DIAGNOSTIC,$(EXTRA_CFLAGS)),)
ifeq ($(findstring -DGXOS_ENABLE_S22R43_TALLY_COUNTER,$(EXTRA_CFLAGS)),)
$(error S22R43R2 diagnostics require the pinned tally profile)
endif
endif
ifneq ($(findstring -DGXOS_ENABLE_S22R43_TALLY_COUNTER,$(EXTRA_CFLAGS)),)
ifeq ($(findstring -DGXOS_ENABLE_S22R42_PROTECTED_WINDOWS,$(EXTRA_CFLAGS)),)
$(error S22R43 tally counter requires S22R42 protected windows)
endif
endif
ifneq ($(findstring -DGXOS_ENABLE_S22R42_PROTECTED_WINDOWS,$(EXTRA_CFLAGS)),)
ifeq ($(findstring -DGXOS_S22R40_MANIFEST_VIEWER,$(EXTRA_CFLAGS)),)
$(error S22R42 windows require the authenticated Manifest Viewer profile)
endif
ifeq ($(S22R38_PROTECTED_EXECUTION_DIAGNOSTIC),1)
ASFLAGS += -DGXOS_ENABLE_S22R42_PROTECTED_WINDOWS=1
else
$(error S22R42 windows require the S22R38 diagnostic build)
endif
endif
ifneq ($(MBEDTLS_GUIDEXOS_COMPILE_PROBE_ENABLED),0)
CFLAGS += $(MBEDTLS_GUIDEXOS_CFLAGS)
endif
ifneq ($(wildcard mbedtls-guidexos-defines.h),)
CFLAGS += -imacros mbedtls-guidexos-defines.h
endif
DEPFLAGS := -MMD -MP
# Append architecture-specific flags
CFLAGS += $(ARCH_CFLAGS)

# Linker flags
# LINKER_SCRIPT_FLAG is defined per-arch: compiler-driver arches (x86) use -Wl,-T,
# while plain ld arches (amd64) use -T directly.
# Compiler-driver-only flags like -ffreestanding/-nostdlib live in ARCH_LDFLAGS.
LDFLAGS := $(LINKER_SCRIPT_FLAG)arch/$(ARCH)/linker.ld $(ARCH_LDFLAGS)
# LIBS is set per-arch in Makefile.arch

# Source files
CORE_SOURCES := $(wildcard core/*.cpp)
SETTINGS_PRESENTATION_SOURCE := $(GUIDEXOS_REPO_ROOT)/settings_presentation_core.cpp
ARCH_SOURCES := $(wildcard arch/$(ARCH)/*.cpp)
ASM_SOURCES := $(wildcard arch/$(ARCH)/*.asm) $(wildcard arch/$(ARCH)/*.s)
MBEDTLS_C_SOURCES := $(if $(filter 1,$(MBEDTLS_GUIDEXOS_LINK_ENABLED)),$(MBEDTLS_GUIDEXOS_C_SOURCES))
MBEDTLS_COMPILE_PROBE_C_SOURCES := $(if $(filter 1,$(MBEDTLS_GUIDEXOS_COMPILE_PROBE_ENABLED)),$(MBEDTLS_GUIDEXOS_COMPILE_PROBE_C_SOURCES))

# Object files
CORE_OBJS := $(patsubst core/%.cpp,$(OBJ_DIR)/core/%.o,$(CORE_SOURCES))
CORE_OBJS += $(OBJ_DIR)/core/settings_presentation_core.o
ARCH_OBJS := $(patsubst arch/$(ARCH)/%.cpp,$(OBJ_DIR)/arch/%.o,$(ARCH_SOURCES))
ASM_OBJS := $(patsubst arch/$(ARCH)/%.asm,$(OBJ_DIR)/arch/%.o,$(ASM_SOURCES))
ASM_OBJS += $(patsubst arch/$(ARCH)/%.s,$(OBJ_DIR)/arch/%.o,$(filter %.s,$(ASM_SOURCES)))
MBEDTLS_C_OBJS := $(patsubst $(GUIDEXOS_REPO_ROOT)/third_party/%.c,$(OBJ_DIR)/third_party/%.o,$(MBEDTLS_C_SOURCES))
MBEDTLS_COMPILE_PROBE_C_OBJS := $(patsubst $(GUIDEXOS_REPO_ROOT)/third_party/%.c,$(OBJ_DIR)/third_party/%.o,$(MBEDTLS_COMPILE_PROBE_C_SOURCES))

ALL_OBJS := $(CORE_OBJS) $(ARCH_OBJS) $(ASM_OBJS) $(MBEDTLS_C_OBJS)
DEPFILES := $(CORE_OBJS:.o=.d) $(ARCH_OBJS:.o=.d) $(MBEDTLS_COMPILE_PROBE_C_OBJS:.o=.d)

# Targets
.PHONY: all clean info verify-mbedtls-guidexos mbedtls-guidexos-compile-probe

all: verify-mbedtls-guidexos mbedtls-guidexos-compile-probe $(KERNEL)

verify-mbedtls-guidexos:
	@powershell -NoProfile -ExecutionPolicy Bypass -File "$(GUIDEXOS_REPO_ROOT)/scripts/verify-mbedtls-profile.ps1" -DependencyRoot "$(GUIDEXOS_REPO_ROOT)/third_party/mbedtls" -RepoRoot "$(GUIDEXOS_REPO_ROOT)"

ifneq ($(MBEDTLS_GUIDEXOS_COMPILE_PROBE_ENABLED),0)
mbedtls-guidexos-compile-probe: $(MBEDTLS_COMPILE_PROBE_C_OBJS)
	@echo "Mbed TLS/TF-PSA freestanding compile probe complete."
else
mbedtls-guidexos-compile-probe:
endif

# ----------------------------------------------------------------
# Link step - architecture-dependent
#
# amd64 (MinGW): link to PE, then convert PE to ELF64 with objcopy
# Everything else: linker outputs native ELF directly
# ----------------------------------------------------------------

ifeq ($(ARCH),amd64)

# Step 1: Link to PE format (amd64 / MinGW)
$(KERNEL_PE): $(ALL_OBJS)
	@$(call MKDIR,$(BIN_DIR))
	@echo "Linking $(ARCH) kernel (PE format)..."
	$(LD) $(LDFLAGS) -o $@ $^ $(LIBS)

# Step 2: Convert PE to ELF64 format
$(KERNEL): $(KERNEL_PE)
	@echo "Converting to ELF64 format..."
	objcopy -I pei-x86-64 -O elf64-x86-64 \
		--change-section-address .boot+0x100000 \
		--change-section-address .text+0 \
		--change-section-address .rdata+0 \
		--change-section-address .data+0 \
		--change-section-address .bss+0 \
		--change-section-address .reloc+0 \
		--set-start 0x100000 $< $@
	@echo "Built: $@"

else
# All other architectures: direct ELF link

$(KERNEL): $(ALL_OBJS)
	@$(call MKDIR,$(BIN_DIR))
	@echo "Linking $(ARCH) kernel..."
	$(LD) $(LDFLAGS) -o $@ $^ $(LIBS)
	@echo "Built: $@"

endif

$(OBJ_DIR)/core/%.o: core/%.cpp
	@$(call MKDIR,$(OBJ_DIR)/core)
	@echo "Compiling $<..."
	$(CXX) $(CFLAGS) $(DEPFLAGS) -c $< -o $@

$(OBJ_DIR)/core/settings_presentation_core.o: $(SETTINGS_PRESENTATION_SOURCE)
	@$(call MKDIR,$(OBJ_DIR)/core)
	@echo "Compiling shared Settings presentation core $<..."
	$(CXX) $(CFLAGS) $(DEPFLAGS) -c $< -o $@

$(OBJ_DIR)/core/gxos_tls_foundation.o: $(MBEDTLS_GUIDEXOS_IMPORT_STATE_DEPS)

$(OBJ_DIR)/core/kernel_apps.o: $(MBEDTLS_GUIDEXOS_IMPORT_STATE_DEPS)

$(OBJ_DIR)/core/%.d: core/%.cpp
	@$(call MKDIR,$(OBJ_DIR)/core)
	@echo "Bootstrapping dependencies for $<..."
	$(CXX) $(CFLAGS) $(DEPFLAGS) -c $< -o $(OBJ_DIR)/core/$*.o

$(OBJ_DIR)/core/settings_presentation_core.d: $(SETTINGS_PRESENTATION_SOURCE)
	@$(call MKDIR,$(OBJ_DIR)/core)
	@echo "Bootstrapping dependencies for shared Settings presentation core $<..."
	$(CXX) $(CFLAGS) $(DEPFLAGS) -c $< -o $(OBJ_DIR)/core/settings_presentation_core.o

$(OBJ_DIR)/arch/%.o: arch/$(ARCH)/%.cpp
	@$(call MKDIR,$(OBJ_DIR)/arch)
	@echo "Compiling $<..."
	$(CXX) $(CFLAGS) $(DEPFLAGS) -c $< -o $@

$(OBJ_DIR)/arch/%.d: arch/$(ARCH)/%.cpp
	@$(call MKDIR,$(OBJ_DIR)/arch)
	@echo "Bootstrapping dependencies for $<..."
	$(CXX) $(CFLAGS) $(DEPFLAGS) -c $< -o $(OBJ_DIR)/arch/$*.o

$(OBJ_DIR)/arch/%.o: arch/$(ARCH)/%.asm
	@$(call MKDIR,$(OBJ_DIR)/arch)
	@echo "Assembling $<..."
	$(AS) $(ASFLAGS) $< -o $@

ifeq ($(S22R36_PROTECTED_SYSCALL_DIAGNOSTIC),1)
$(OBJ_DIR)/arch/protected_task.o: $(GUIDEXOS_REPO_ROOT)/tests/fixtures/s22r36-pacman-resource-app.json
endif

$(OBJ_DIR)/arch/%.o: arch/$(ARCH)/%.s
	@$(call MKDIR,$(OBJ_DIR)/arch)
	@echo "Assembling $<..."
	$(AS) $(ASFLAGS) $< -o $@

$(OBJ_DIR)/third_party/%.o: $(GUIDEXOS_REPO_ROOT)/third_party/%.c
	@$(call MKDIR,$(dir $@))
	@echo "Compiling $<..."
	$(CXX) -x c $(filter-out -std=c++14 -fno-exceptions -fno-rtti -nostdinc++,$(CFLAGS)) $(DEPFLAGS) -c $< -o $@

clean:
	@$(call RM,build/$(ARCH))

info:
	@echo "Architecture: $(ARCH)"
	@echo "Compiler: $(CXX)"
	@echo "C compiler: $(CC)"
	@echo "Assembler: $(AS)"
	@echo "Linker: $(LD)"
	@echo "Build directory: $(BUILD_DIR)"
	@echo "Kernel output: $(KERNEL)"

-include $(DEPFILES)
