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
ifneq ($(MBEDTLS_GUIDEXOS_COMPILE_PROBE_ENABLED),0)
CFLAGS += $(MBEDTLS_GUIDEXOS_CFLAGS)
endif
ifneq ($(wildcard mbedtls-guidexos-defines.h),)
CFLAGS += -imacros mbedtls-guidexos-defines.h
endif
DEPFLAGS := -MMD -MP
# Append architecture-specific flags
CFLAGS += $(ARCH_CFLAGS)

# The REXX integration remains opt-in. Its RECOVERY7 stack uses compiler page
# probes and the kernel-owned guarded supervisor mapping; the default profile
# keeps both the code and the compiler flag out of the build.
REXX_INTEGRATION ?= 0
REXX_NATIVE_QUALIFICATION ?= 0
REXX_IST_ASM := arch/amd64/rexx_ist_entry.asm
ifeq ($(REXX_NATIVE_QUALIFICATION),1)
ifneq ($(ARCH):$(REXX_INTEGRATION),amd64:1)
$(error REXX_NATIVE_QUALIFICATION=1 requires ARCH=amd64 and REXX_INTEGRATION=1)
endif
CFLAGS += -DGXOS_REXX_RECOVERY9_NATIVE_DIAGNOSTIC -DGXOS_REXX_RECOVERY8_PF_DIAGNOSTIC
ASFLAGS += -DGXOS_REXX_RECOVERY9_NATIVE_DIAGNOSTIC=1
REXX_IST_ASM := arch/amd64/rexx_ist_entry_recovery9.asm
endif
ifeq ($(ARCH),amd64)
ifeq ($(REXX_INTEGRATION),1)
CFLAGS += -DGXOS_REXX_INTEGRATION -DGXOS_REXX_RECOVERY7_GUARDED_STACK
REXX_STACK_PROBE_FLAGS := -fstack-clash-protection
REXX_C_SOURCES := $(addprefix $(GUIDEXOS_REPO_ROOT)/, \
	rexx_lexer.c \
	rexx_parser.c \
	rexx_compiler.c \
	rexx_data_stack.c \
	rexx_vm.c \
	rexx_builtin.c \
	rexx_numeric.c \
	rexx_output.c \
	rexx_os_io.c \
	rexx_cli.c)
REXX_CPP_SOURCES := ../kernel/shell/rexx_shell_cmd.cpp \
	../kernel/shell/rexx_vfs_bridge.cpp \
	../kernel/shell/rexx_alloc.cpp \
	../kernel/shell/rexx_invocation_gate.cpp \
	../kernel/shell/rexx_private_stack.cpp \
	core/guarded_supervisor_stack.cpp
REXX_ASM_SOURCE := arch/amd64/rexx_private_stack.asm $(REXX_IST_ASM)
endif
endif

# C11 flags inherit the current kernel security, architecture, include, and
# dependency-profile flags while removing only C++-language switches.
REXX_CFLAGS := $(filter-out -std=c++14 -fno-exceptions -fno-rtti -nostdinc++,$(CFLAGS))
REXX_CFLAGS += $(REXX_STACK_PROBE_FLAGS)
REXX_CFLAGS += -std=c11 -ffreestanding -fno-builtin \
	-Dmalloc=guidexos_rexx_malloc \
	-Dcalloc=guidexos_rexx_calloc \
	-Drealloc=guidexos_rexx_realloc \
	-Dfree=guidexos_rexx_free

# Linker flags
# LINKER_SCRIPT_FLAG is defined per-arch: compiler-driver arches (x86) use -Wl,-T,
# while plain ld arches (amd64) use -T directly.
# Compiler-driver-only flags like -ffreestanding/-nostdlib live in ARCH_LDFLAGS.
LDFLAGS := $(LINKER_SCRIPT_FLAG)arch/$(ARCH)/linker.ld $(ARCH_LDFLAGS)
# LIBS is set per-arch in Makefile.arch

# Source files
CORE_SOURCES := $(filter-out core/guarded_supervisor_stack.cpp,$(wildcard core/*.cpp))
SETTINGS_PRESENTATION_SOURCE := $(GUIDEXOS_REPO_ROOT)/settings_presentation_core.cpp
ARCH_SOURCES := $(wildcard arch/$(ARCH)/*.cpp)
ASM_SOURCES := $(filter-out arch/$(ARCH)/rexx_private_stack.asm arch/$(ARCH)/rexx_ist_entry.asm arch/$(ARCH)/rexx_ist_entry_recovery9.asm,$(wildcard arch/$(ARCH)/*.asm)) $(wildcard arch/$(ARCH)/*.s)
ASM_SOURCES += $(REXX_ASM_SOURCE)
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
REXX_C_OBJS := $(patsubst $(GUIDEXOS_REPO_ROOT)/%.c,$(OBJ_DIR)/rexx/%.o,$(REXX_C_SOURCES))
REXX_CPP_OBJS := $(patsubst ../kernel/shell/%.cpp,$(OBJ_DIR)/rexx/%.o,\
	$(filter ../kernel/shell/%.cpp,$(REXX_CPP_SOURCES)))
REXX_CPP_OBJS += $(patsubst core/%.cpp,$(OBJ_DIR)/rexx/core/%.o,\
	$(filter core/%.cpp,$(REXX_CPP_SOURCES)))

ALL_OBJS := $(CORE_OBJS) $(ARCH_OBJS) $(ASM_OBJS) $(MBEDTLS_C_OBJS) $(REXX_C_OBJS) $(REXX_CPP_OBJS)
DEPFILES := $(CORE_OBJS:.o=.d) $(ARCH_OBJS:.o=.d) $(MBEDTLS_COMPILE_PROBE_C_OBJS:.o=.d) $(REXX_C_OBJS:.o=.d) $(REXX_CPP_OBJS:.o=.d)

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

$(OBJ_DIR)/rexx/%.o: $(GUIDEXOS_REPO_ROOT)/%.c
	@$(call MKDIR,$(OBJ_DIR)/rexx)
	@echo "Compiling REXX C11 source $<..."
	$(CXX) -x c $(REXX_CFLAGS) $(DEPFLAGS) -c $< -o $@

$(OBJ_DIR)/rexx/%.o: ../kernel/shell/%.cpp
	@$(call MKDIR,$(OBJ_DIR)/rexx)
	@echo "Compiling REXX shell bridge $<..."
	$(CXX) $(CFLAGS) $(REXX_STACK_PROBE_FLAGS) $(DEPFLAGS) -c $< -o $@

$(OBJ_DIR)/rexx/core/%.o: core/%.cpp
	@$(call MKDIR,$(dir $@))
	@echo "Compiling REXX memory support $<..."
	$(CXX) $(CFLAGS) $(REXX_STACK_PROBE_FLAGS) $(DEPFLAGS) -c $< -o $@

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

ifeq ($(ARCH):$(REXX_INTEGRATION),amd64:1)
# Build the callback-free compile continuation as a separate audit object.
# Use a fresh BUILD_DIR and EXTRA_CFLAGS="-fstack-usage -fcallgraph-info=su".
# The regular kernel link never consumes this object.
REXX_COMPILE_AUDIT_OBJ := $(OBJ_DIR)/rexx-audit/rexx_private_stack.o
.PHONY: rexx-compile-stack-audit
rexx-compile-stack-audit: $(REXX_COMPILE_AUDIT_OBJ) $(OBJ_DIR)/arch/rexx_private_stack.o
rexx-compile-stack-audit: $(addprefix $(OBJ_DIR)/rexx/,rexx_lexer.o rexx_parser.o rexx_compiler.o rexx_alloc.o) $(OBJ_DIR)/core/cxx_runtime.o

$(REXX_COMPILE_AUDIT_OBJ): ../kernel/shell/rexx_private_stack.cpp
	@$(call MKDIR,$(OBJ_DIR)/rexx-audit)
	$(CXX) $(CFLAGS) $(REXX_STACK_PROBE_FLAGS) -DGXOS_REXX_COMPILE_STACK_AUDIT $(DEPFLAGS) -c $< -o $@

-include $(REXX_COMPILE_AUDIT_OBJ:.o=.d)
endif

-include $(DEPFILES)
