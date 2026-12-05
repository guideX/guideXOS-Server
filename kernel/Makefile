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
# The guideXOS Mbed TLS profile (lock, config pair, source manifest, patch
# series) is tracked under ../guidexos and ../patches/mbedtls, adopted from Main
# Integration. ../third_party/mbedtls is reconstructed from that lock by
# ../scripts/bootstrap-mbedtls.ps1 -Install and checked by
# ../scripts/verify-mbedtls-profile.ps1. The kernel is built with make -C
# kernel, so the repository root is the kernel-relative "..".
MBEDTLS_GUIDEXOS_REPO_ROOT := ..
MBEDTLS_GUIDEXOS_MANIFEST := ../guidexos/mbedtls_sources.mk
MBEDTLS_GUIDEXOS_VERSION_HEADER := ../third_party/mbedtls/include/mbedtls/version.h
ifeq ($(wildcard $(MBEDTLS_GUIDEXOS_MANIFEST)),)
$(error guideXOS Mbed TLS profile is missing: $(MBEDTLS_GUIDEXOS_MANIFEST))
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
$(error guideXOS Mbed TLS dependency is incomplete; run ../scripts/bootstrap-mbedtls.ps1 -Install)
endif

MBEDTLS_GUIDEXOS_IMPORT_STATE_DEPS := \
	../third_party/mbedtls \
	../guidexos \
	../third_party/mbedtls/include \
	../third_party/mbedtls/include/mbedtls \
	../third_party/mbedtls/library \
	../third_party/mbedtls/tf-psa-crypto \
	../guidexos/mbedtls_sources.mk \
	../guidexos/mbedtls_config.h \
	../guidexos/crypto_config.h

# Common compiler flags
CFLAGS := -std=c++14 -ffreestanding -O2 -Wall -Wextra -fno-exceptions -fno-rtti
CFLAGS += -nostdlib -nostdinc++ -fno-builtin
CFLAGS += -DGXOS_BARE_METAL -DGXOS_TRUE_VIRTUAL_MEMORY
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

# DOTNET_RECOVERY3-R1: CPL3 diagnostic profile (default off).
# CPL3_DIAGNOSTIC=1 links the adapted S22R28 protected-task entry assembly and
# the readiness report. It never enters CPL3 in R1. The define may only come
# from this switch so the assembly and C++ sides cannot disagree.
CPL3_DIAGNOSTIC ?= 0
ifneq ($(filter -DGXOS_ENABLE_CPL3_DIAGNOSTIC%,$(EXTRA_CFLAGS)),)
$(error GXOS_ENABLE_CPL3_DIAGNOSTIC must be selected with CPL3_DIAGNOSTIC=1, not EXTRA_CFLAGS)
endif
ifeq ($(CPL3_DIAGNOSTIC),1)
ifneq ($(ARCH),amd64)
$(error CPL3_DIAGNOSTIC=1 is AMD64 only)
endif
CFLAGS += -DGXOS_ENABLE_CPL3_DIAGNOSTIC
ASFLAGS += -DGXOS_ENABLE_CPL3_DIAGNOSTIC
else ifneq ($(CPL3_DIAGNOSTIC),0)
$(error CPL3_DIAGNOSTIC must be 0 or 1)
endif

# DOTNET_RECOVERY3-R2: CPU7C2 exception-entry port profile (default off).
# EXCEPTION_ENTRY_PORT=1 assembles arch/amd64/exception_entry.asm, links the
# CPU7C2 interrupt/exception stacks and the C++ dispatcher, installs the 32
# exception gates and moves the PIC gates to IST1. It never enters CPL3 and
# installs no vector 0x80 gate. The define may only come from this switch so
# the assembly and C++ sides cannot disagree, and it cannot be combined with
# CPL3_DIAGNOSTIC=1 in R2.
EXCEPTION_ENTRY_PORT ?= 0
ifneq ($(filter -DGXOS_ENABLE_EXCEPTION_ENTRY_PORT%,$(EXTRA_CFLAGS)),)
$(error GXOS_ENABLE_EXCEPTION_ENTRY_PORT must be selected with EXCEPTION_ENTRY_PORT=1, not EXTRA_CFLAGS)
endif
ifeq ($(EXCEPTION_ENTRY_PORT),1)
ifneq ($(ARCH),amd64)
$(error EXCEPTION_ENTRY_PORT=1 is AMD64 only)
endif
ifeq ($(CPL3_DIAGNOSTIC),1)
$(error EXCEPTION_ENTRY_PORT=1 cannot be combined with CPL3_DIAGNOSTIC=1 in RECOVERY3-R2)
endif
CFLAGS += -DGXOS_ENABLE_EXCEPTION_ENTRY_PORT
ASFLAGS += -DGXOS_ENABLE_EXCEPTION_ENTRY_PORT
else ifneq ($(EXCEPTION_ENTRY_PORT),0)
$(error EXCEPTION_ENTRY_PORT must be 0 or 1)
endif

# DOTNET_RECOVERY3-R3A: task-address-space port profile (default off).
# TASK_ADDRESS_SPACE_PORT=1 links the shared S22R27 frame owner and private
# task address space with the .NET adapter, a 2 MiB kernel-image task arena
# and a boot report that builds and destroys task roots without loading them.
# It never loads a task CR3, enters CPL3, installs a gate or arms TSS.RSP0.
# The define may only come from this switch, and in R3A it is qualified alone:
# it cannot be combined with CPL3_DIAGNOSTIC=1 or EXCEPTION_ENTRY_PORT=1.
TASK_ADDRESS_SPACE_PORT ?= 0
ifneq ($(filter -DGXOS_ENABLE_TASK_ADDRESS_SPACE_PORT%,$(EXTRA_CFLAGS)),)
$(error GXOS_ENABLE_TASK_ADDRESS_SPACE_PORT must be selected with TASK_ADDRESS_SPACE_PORT=1, not EXTRA_CFLAGS)
endif
ifneq ($(filter -DGXOS_DOTNET_TASK_MEMORY_HOSTED_TEST%,$(EXTRA_CFLAGS)),)
$(error GXOS_DOTNET_TASK_MEMORY_HOSTED_TEST is for the hosted regression only)
endif
ifeq ($(TASK_ADDRESS_SPACE_PORT),1)
ifneq ($(ARCH),amd64)
$(error TASK_ADDRESS_SPACE_PORT=1 is AMD64 only)
endif
ifeq ($(CPL3_DIAGNOSTIC),1)
$(error TASK_ADDRESS_SPACE_PORT=1 cannot be combined with CPL3_DIAGNOSTIC=1 in RECOVERY3-R3A)
endif
ifeq ($(EXCEPTION_ENTRY_PORT),1)
$(error TASK_ADDRESS_SPACE_PORT=1 cannot be combined with EXCEPTION_ENTRY_PORT=1 in RECOVERY3-R3A)
endif
CFLAGS += -DGXOS_ENABLE_TASK_ADDRESS_SPACE_PORT
else ifneq ($(TASK_ADDRESS_SPACE_PORT),0)
$(error TASK_ADDRESS_SPACE_PORT must be 0 or 1)
endif
ifeq ($(ARCH),amd64)
ASFLAGS += -Iarch/$(ARCH)/
endif

# Linker flags
# LINKER_SCRIPT_FLAG is defined per-arch: compiler-driver arches (x86) use -Wl,-T,
# while plain ld arches (amd64) use -T directly.
# Compiler-driver-only flags like -ffreestanding/-nostdlib live in ARCH_LDFLAGS.
LDFLAGS := $(LINKER_SCRIPT_FLAG)arch/$(ARCH)/linker.ld $(ARCH_LDFLAGS)
# LIBS is set per-arch in Makefile.arch

# Source files
CORE_SOURCES := $(wildcard core/*.cpp)
ARCH_SOURCES := $(wildcard arch/$(ARCH)/*.cpp)
ASM_SOURCES := $(wildcard arch/$(ARCH)/*.asm) $(wildcard arch/$(ARCH)/*.s)
ifneq ($(CPL3_DIAGNOSTIC),1)
ASM_SOURCES := $(filter-out arch/amd64/protected_task.asm,$(ASM_SOURCES))
endif
# The port sources are left out of the default profile entirely (not just
# compiled empty), so the production link and kernel image stay identical
# to RECOVERY3-R1.
ifneq ($(EXCEPTION_ENTRY_PORT),1)
ASM_SOURCES := $(filter-out arch/amd64/exception_entry.asm,$(ASM_SOURCES))
ARCH_SOURCES := $(filter-out arch/amd64/exception_dispatch.cpp arch/amd64/interrupt_stacks.cpp,$(ARCH_SOURCES))
endif
# RECOVERY3-R3A: the shared memory foundation and the .NET adapter are left
# out of every other profile, so the production object set is unchanged.
ifneq ($(TASK_ADDRESS_SPACE_PORT),1)
CORE_SOURCES := $(filter-out core/physical_frame_owner.cpp core/task_address_space.cpp core/dotnet_task_memory.cpp core/dotnet_task_memory_platform.cpp,$(CORE_SOURCES))
endif
MBEDTLS_C_SOURCES := $(if $(filter 1,$(MBEDTLS_GUIDEXOS_LINK_ENABLED)),$(MBEDTLS_GUIDEXOS_C_SOURCES))
MBEDTLS_COMPILE_PROBE_C_SOURCES := $(if $(filter 1,$(MBEDTLS_GUIDEXOS_COMPILE_PROBE_ENABLED)),$(MBEDTLS_GUIDEXOS_COMPILE_PROBE_C_SOURCES))

# Runtime-neutral synchronization sources used by the freestanding kernel.
# They remain outside the .NET tree and are the first scheduler wait consumer.
RUNTIME_SOURCES := ../runtime/synchronization/guidexos_scheduler_wait.cpp ../runtime/synchronization/guidexos_event_baremetal.cpp ../runtime/thread/guidexos_native_thread_baremetal.cpp ../runtime/memory/guidexos_virtual_memory_region.cpp
RUNTIME_SOURCES += ../runtime/memory/guidexos_virtual_memory_region_baremetal.cpp
RUNTIME_SOURCES += ../runtime/synchronization/guidexos_mutex_baremetal.cpp
RUNTIME_SOURCES += ../runtime/local_storage/guidexos_local_storage.cpp
RUNTIME_SOURCES += ../runtime/thread/guidexos_native_stack_bounds.cpp

# Inactive NativeAOT PAL ownership adapter used by the opt-in QEMU VM probe.
# The normal kernel path does not call collector startup.
RUNTIME_PACK_SOURCES := ../tools/dotnet/runtime-pack/src/platform/guidexos_nativeaot_virtual_memory_adapter.cpp
RUNTIME_PACK_SOURCES += ../tools/dotnet/runtime-pack/src/platform/guidexos_nativeaot_pal_abi_bridge.cpp
RUNTIME_PACK_SOURCES += ../tools/dotnet/runtime-pack/src/platform/guidexos_nativeaot_fls_adapter.cpp
RUNTIME_PACK_SOURCES += ../tools/dotnet/runtime-pack/src/platform/guidexos_nativeaot_stack_bounds_adapter.cpp
RUNTIME_PACK_SOURCES += ../tools/dotnet/runtime-pack/src/platform/guidexos_nativeaot_threadstore_adapter.cpp

# Object files
CORE_OBJS := $(patsubst core/%.cpp,$(OBJ_DIR)/core/%.o,$(CORE_SOURCES))
ARCH_OBJS := $(patsubst arch/$(ARCH)/%.cpp,$(OBJ_DIR)/arch/%.o,$(ARCH_SOURCES))
ASM_OBJS := $(patsubst arch/$(ARCH)/%.asm,$(OBJ_DIR)/arch/%.o,$(ASM_SOURCES))
ASM_OBJS += $(patsubst arch/$(ARCH)/%.s,$(OBJ_DIR)/arch/%.o,$(filter %.s,$(ASM_SOURCES)))
MBEDTLS_C_OBJS := $(patsubst ../third_party/%.c,$(OBJ_DIR)/third_party/%.o,$(MBEDTLS_C_SOURCES))
MBEDTLS_COMPILE_PROBE_C_OBJS := $(patsubst ../third_party/%.c,$(OBJ_DIR)/third_party/%.o,$(MBEDTLS_COMPILE_PROBE_C_SOURCES))
RUNTIME_OBJS := $(patsubst ../runtime/synchronization/%.cpp,$(OBJ_DIR)/runtime/%.o,$(filter ../runtime/synchronization/%,$(RUNTIME_SOURCES)))
RUNTIME_OBJS += $(patsubst ../runtime/thread/%.cpp,$(OBJ_DIR)/runtime/thread/%.o,$(filter ../runtime/thread/%,$(RUNTIME_SOURCES)))
RUNTIME_OBJS += $(patsubst ../runtime/memory/%.cpp,$(OBJ_DIR)/runtime/memory/%.o,$(filter ../runtime/memory/%,$(RUNTIME_SOURCES)))
RUNTIME_OBJS += $(patsubst ../runtime/local_storage/%.cpp,$(OBJ_DIR)/runtime/local_storage/%.o,$(filter ../runtime/local_storage/%,$(RUNTIME_SOURCES)))

RUNTIME_PACK_OBJS := $(patsubst ../tools/dotnet/runtime-pack/src/platform/%.cpp,$(OBJ_DIR)/runtime-pack/%.o,$(RUNTIME_PACK_SOURCES))

ALL_OBJS := $(CORE_OBJS) $(ARCH_OBJS) $(ASM_OBJS) $(MBEDTLS_C_OBJS) $(RUNTIME_OBJS) $(RUNTIME_PACK_OBJS)
ifneq ($(filter 1,$(GXOS_NATIVEAOT_PAL_QEMU_TEST)),)
ALL_OBJS += $(BUILD_DIR)/pal-probe-artifact.o
else ifneq ($(filter 1,$(GXOS_NATIVEAOT_GC_STARTUP_QEMU_TEST) $(GXOS_NATIVEAOT_GC_FIRST_ALLOCATION_QEMU_TEST) $(GXOS_NATIVEAOT_GC_FIRST_REFILL_QEMU_TEST) $(GXOS_NATIVEAOT_GC_SEGMENT_BOUNDARY_QEMU_TEST) $(GXOS_NATIVEAOT_GC_SEGMENT_TRANSITION_QEMU_TEST) $(GXOS_NATIVEAOT_GC_SINGLE_THREAD_SUSPEND_EE_QEMU_TEST) $(GXOS_NATIVEAOT_THREAD_STATIC_QEMU_TEST)),)
ALL_OBJS += $(BUILD_DIR)/gc-startup-artifact.o
else ifneq ($(strip $(NATIVEAOT_PAL_QEMU_ARTIFACT_OBJ)),)
ALL_OBJS += $(NATIVEAOT_PAL_QEMU_ARTIFACT_OBJ)
endif
DEPFILES := $(CORE_OBJS:.o=.d) $(ARCH_OBJS:.o=.d) $(MBEDTLS_COMPILE_PROBE_C_OBJS:.o=.d) $(RUNTIME_OBJS:.o=.d) $(RUNTIME_PACK_OBJS:.o=.d)

# Targets
.PHONY: all clean info mbedtls-guidexos-compile-probe

all: mbedtls-guidexos-compile-probe $(KERNEL)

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

$(OBJ_DIR)/core/gxos_tls_foundation.o: $(MBEDTLS_GUIDEXOS_IMPORT_STATE_DEPS)

$(OBJ_DIR)/core/kernel_apps.o: $(MBEDTLS_GUIDEXOS_IMPORT_STATE_DEPS)

$(OBJ_DIR)/core/%.d: core/%.cpp
	@$(call MKDIR,$(OBJ_DIR)/core)
	@echo "Bootstrapping dependencies for $<..."
	$(CXX) $(CFLAGS) $(DEPFLAGS) -c $< -o $(OBJ_DIR)/core/$*.o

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

$(OBJ_DIR)/arch/protected_task.o: arch/$(ARCH)/amd64_privilege_contract.inc

$(OBJ_DIR)/arch/%.o: arch/$(ARCH)/%.s
	@$(call MKDIR,$(OBJ_DIR)/arch)
	@echo "Assembling $<..."
	$(AS) $(ASFLAGS) $< -o $@

$(OBJ_DIR)/runtime/%.o: ../runtime/synchronization/%.cpp
	@$(call MKDIR,$(dir $@))
	@echo "Compiling $<..."
	$(CXX) $(CFLAGS) $(DEPFLAGS) -c $< -o $@

$(OBJ_DIR)/runtime/thread/%.o: ../runtime/thread/%.cpp
	@$(call MKDIR,$(dir $@))
	@echo "Compiling $<..."
	$(CXX) $(CFLAGS) $(DEPFLAGS) -c $< -o $@

$(OBJ_DIR)/runtime/memory/%.o: ../runtime/memory/%.cpp
	@$(call MKDIR,$(dir $@))
	@echo "Compiling $<..."
	$(CXX) $(CFLAGS) $(DEPFLAGS) -c $< -o $@

$(OBJ_DIR)/runtime/local_storage/%.o: ../runtime/local_storage/%.cpp
	@$(call MKDIR,$(dir $@))
	@echo "Compiling $<..."
	$(CXX) $(CFLAGS) $(DEPFLAGS) -c $< -o $@

$(OBJ_DIR)/runtime-pack/%.o: ../tools/dotnet/runtime-pack/src/platform/%.cpp
	@$(call MKDIR,$(dir $@))
	@echo "Compiling $<..."
	$(CXX) $(CFLAGS) $(DEPFLAGS) -c $< -o $@

$(BUILD_DIR)/gc-startup-artifact.o: $(NATIVEAOT_GC_STARTUP_QEMU_ARTIFACT_OBJ)
	@$(call MKDIR,$(dir $@))
	@echo "Embedding $(NATIVEAOT_GC_STARTUP_QEMU_ARTIFACT_OBJ)..."
	copy /Y "$(subst /,\\,$<)" "$(subst /,\\,$@)" >NUL

$(OBJ_DIR)/third_party/%.o: ../third_party/%.c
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
