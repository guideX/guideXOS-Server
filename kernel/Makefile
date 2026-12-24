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
CPL3_DIAGNOSTIC ?= 0
BSP_APIC_BASE_GP_QUALIFICATION_DIAGNOSTIC ?= 0
ifeq ($(CPL3_DIAGNOSTIC),1)
CFLAGS += -DGXOS_ENABLE_CPL3_DIAGNOSTIC
endif
ifeq ($(ARCH),amd64)
ifeq ($(CPU_INVENTORY_DIAGNOSTIC),1)
CFLAGS += -DGXOS_ENABLE_CPU_INVENTORY_DIAGNOSTIC
endif
ifeq ($(BSP_APIC_DIAGNOSTIC),1)
CFLAGS += -DGXOS_ENABLE_BSP_APIC_DIAGNOSTIC
endif
ifeq ($(BSP_APIC_BASE_PROBE_DIAGNOSTIC),1)
ifeq ($(BSP_APIC_DIAGNOSTIC),1)
$(error BSP_APIC_BASE_PROBE_DIAGNOSTIC cannot be combined with the pre-IDT BSP_APIC_DIAGNOSTIC)
endif
CFLAGS += -DGXOS_ENABLE_BSP_APIC_BASE_PROBE_DIAGNOSTIC
endif
ifeq ($(BSP_APIC_BASE_GP_QUALIFICATION_DIAGNOSTIC),1)
ifneq ($(BSP_APIC_BASE_PROBE_DIAGNOSTIC),1)
$(error BSP_APIC_BASE_GP_QUALIFICATION_DIAGNOSTIC requires BSP_APIC_BASE_PROBE_DIAGNOSTIC=1)
endif
CFLAGS += -DGXOS_ENABLE_BSP_APIC_BASE_GP_QUALIFICATION_DIAGNOSTIC
endif
ifneq ($(filter 1,$(BSP_XAPIC_ADMISSION_DIAGNOSTIC) $(BSP_APIC_BASE_PROBE_DIAGNOSTIC)),)
CFLAGS += -DGXOS_ENABLE_BSP_XAPIC_ADMISSION_DIAGNOSTIC
endif
# CPU7C1 opt-in cold-boot #BP/#GP self-test of the production exception entry.
EXCEPTION_ENTRY_DIAGNOSTIC ?= 0
ifeq ($(EXCEPTION_ENTRY_DIAGNOSTIC),1)
CFLAGS += -DGXOS_ENABLE_EXCEPTION_ENTRY_DIAGNOSTIC
endif
# CPU7C2 opt-in interrupt-stack isolation guest diagnostic (1: IRQ->#BP resume, 2: also nested-entry fail-stop).
STACK_ISOLATION_DIAGNOSTIC ?= 0
ifneq ($(filter 1 2,$(STACK_ISOLATION_DIAGNOSTIC)),)
ifneq ($(EXCEPTION_ENTRY_DIAGNOSTIC),1)
$(error STACK_ISOLATION_DIAGNOSTIC requires EXCEPTION_ENTRY_DIAGNOSTIC=1)
endif
CFLAGS += -DGXOS_ENABLE_STACK_ISOLATION_DIAGNOSTIC=$(STACK_ISOLATION_DIAGNOSTIC)
endif
# CPU7C3 opt-in PIC acknowledgment guest diagnostic (synthetic spurious IRQ7/15, genuine LPT IRQ7 and IDE IRQ15).
PIC_ACK_DIAGNOSTIC ?= 0
ifeq ($(PIC_ACK_DIAGNOSTIC),1)
CFLAGS += -DGXOS_ENABLE_PIC_ACK_DIAGNOSTIC
endif
# CPU7D1: opt-in transactional kernel page-editor diagnostic (default off).
PAGE_EDITOR_DIAGNOSTIC ?= 0
ifeq ($(PAGE_EDITOR_DIAGNOSTIC),1)
CFLAGS += -DGXOS_ENABLE_PAGE_EDITOR_DIAGNOSTIC
endif
# CPU7D2: opt-in controlled guard-page hit (1: lifecycle overflow -> #DF on IST3,
# 2: boot-guard read -> classified #PF). Both halt the kernel. Default off.
GUARD_PAGE_DIAGNOSTIC ?= 0
ifneq ($(filter 1 2,$(GUARD_PAGE_DIAGNOSTIC)),)
CFLAGS += -DGXOS_ENABLE_GUARD_PAGE_DIAGNOSTIC=$(GUARD_PAGE_DIAGNOSTIC)
endif
# CPU7D3: opt-in Native ELF runtime stack diagnostic (1: guarded lifecycle +
# ordinary recovered fault, continues boot; 2: runtime overflow -> #DF on IST3;
# 3: runtime guard read -> classified #PF). TCG lanes only. Default off.
# CPU7D4: 4: caller IF/DF preserved across normal return and ordinary fault
# recovery (IF=1 with timer progress, IF=0, DF=1), continues boot; 5: simulated
# runtime-stack slot plan failure, Native ELF launches refused, boot continues.
RUNTIME_STACK_DIAGNOSTIC ?= 0
ifneq ($(filter 1 2 3 4 5,$(RUNTIME_STACK_DIAGNOSTIC)),)
CFLAGS += -DGXOS_ENABLE_RUNTIME_STACK_DIAGNOSTIC=$(RUNTIME_STACK_DIAGNOSTIC)
endif
endif
CFLAGS += -I. -I.. -Icore/include -Iarch/$(ARCH)/include
# CPU7D5: build.ps1 writes native_elf_admission_table.inc here. Without it the
# kernel links an empty admission table and refuses every Native ELF launch.
CFLAGS += -I$(BUILD_DIR)/generated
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
ifeq ($(filter 1,$(BSP_APIC_DIAGNOSTIC) $(BSP_XAPIC_ADMISSION_DIAGNOSTIC) $(BSP_APIC_BASE_PROBE_DIAGNOSTIC)),)
ARCH_SOURCES := $(filter-out arch/amd64/bsp_apic.cpp,$(ARCH_SOURCES))
endif
ifeq ($(filter 1,$(BSP_XAPIC_ADMISSION_DIAGNOSTIC) $(BSP_APIC_BASE_PROBE_DIAGNOSTIC)),)
ARCH_SOURCES := $(filter-out arch/amd64/bsp_xapic_admission.cpp,$(ARCH_SOURCES))
endif
ifneq ($(ARCH)$(PAGE_EDITOR_DIAGNOSTIC),amd641)
CORE_SOURCES := $(filter-out core/amd64_kernel_page_editor_diagnostic.cpp,$(CORE_SOURCES))
endif
ASM_SOURCES := $(wildcard arch/$(ARCH)/*.asm) $(wildcard arch/$(ARCH)/*.s)
ifeq ($(ARCH)$(filter 1 2,$(GUARD_PAGE_DIAGNOSTIC)),amd64)
CORE_SOURCES := $(filter-out core/amd64_guard_page_diagnostic.cpp,$(CORE_SOURCES))
ASM_SOURCES := $(filter-out arch/amd64/guard_page_diagnostic.asm,$(ASM_SOURCES))
endif
ifneq ($(ARCH),amd64)
CORE_SOURCES := $(filter-out core/amd64_guard_page_diagnostic.cpp,$(CORE_SOURCES))
endif
ifeq ($(ARCH)$(filter 1 2 3 4 5,$(RUNTIME_STACK_DIAGNOSTIC)),amd64)
ASM_SOURCES := $(filter-out arch/amd64/runtime_stack_diagnostic.asm,$(ASM_SOURCES))
endif
ifneq ($(BSP_APIC_BASE_PROBE_DIAGNOSTIC),1)
ARCH_SOURCES := $(filter-out arch/amd64/bsp_apic_base_probe.cpp,$(ARCH_SOURCES))
ASM_SOURCES := $(filter-out arch/amd64/bsp_apic_base_fixup.asm,$(ASM_SOURCES))
endif
ifneq ($(EXCEPTION_ENTRY_DIAGNOSTIC),1)
ASM_SOURCES := $(filter-out arch/amd64/exception_entry_selftest.asm,$(ASM_SOURCES))
endif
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

ifeq ($(ARCH),amd64)
# Recompile the affected entry points and relink when switching APIC profiles.
BSP_APIC_STAMP := $(OBJ_DIR)/arch/.bsp-apic-config-$(if $(filter 1,$(BSP_APIC_DIAGNOSTIC)),1,0)$(if $(filter 1,$(BSP_XAPIC_ADMISSION_DIAGNOSTIC)),1,0)$(if $(filter 1,$(BSP_APIC_BASE_PROBE_DIAGNOSTIC)),1,0)$(if $(filter 1,$(BSP_APIC_BASE_GP_QUALIFICATION_DIAGNOSTIC)),1,0)$(if $(filter 1,$(EXCEPTION_ENTRY_DIAGNOSTIC)),1,0)$(if $(filter 1 2,$(STACK_ISOLATION_DIAGNOSTIC)),$(STACK_ISOLATION_DIAGNOSTIC),0)$(if $(filter 1,$(PIC_ACK_DIAGNOSTIC)),1,0)$(if $(filter 1,$(PAGE_EDITOR_DIAGNOSTIC)),1,0)$(if $(filter 1 2,$(GUARD_PAGE_DIAGNOSTIC)),$(GUARD_PAGE_DIAGNOSTIC),0)$(if $(filter 1 2 3 4 5,$(RUNTIME_STACK_DIAGNOSTIC)),$(RUNTIME_STACK_DIAGNOSTIC),0)
$(OBJ_DIR)/core/native_elf_baremetal.o: $(BSP_APIC_STAMP)
$(OBJ_DIR)/arch/per_cpu.o $(OBJ_DIR)/arch/bsp_apic.o $(OBJ_DIR)/arch/interrupt_stacks.o: $(BSP_APIC_STAMP)
$(OBJ_DIR)/core/main.o $(OBJ_DIR)/core/interrupts.o: $(BSP_APIC_STAMP)
$(BSP_APIC_STAMP):
	@$(call MKDIR,$(OBJ_DIR)/arch)
ifeq ($(OS),Windows_NT)
	@if exist "$(subst /,\,$(OBJ_DIR)/arch/.bsp-apic-config-*)" del /q "$(subst /,\,$(OBJ_DIR)/arch/.bsp-apic-config-*)"
else
	@rm -f "$(OBJ_DIR)/arch"/.bsp-apic-config-*
endif
	@echo BSP_APIC_DIAGNOSTIC=$(BSP_APIC_DIAGNOSTIC) BSP_XAPIC_ADMISSION_DIAGNOSTIC=$(BSP_XAPIC_ADMISSION_DIAGNOSTIC) BSP_APIC_BASE_PROBE_DIAGNOSTIC=$(BSP_APIC_BASE_PROBE_DIAGNOSTIC) BSP_APIC_BASE_GP_QUALIFICATION_DIAGNOSTIC=$(BSP_APIC_BASE_GP_QUALIFICATION_DIAGNOSTIC) EXCEPTION_ENTRY_DIAGNOSTIC=$(EXCEPTION_ENTRY_DIAGNOSTIC) STACK_ISOLATION_DIAGNOSTIC=$(STACK_ISOLATION_DIAGNOSTIC) PIC_ACK_DIAGNOSTIC=$(PIC_ACK_DIAGNOSTIC) PAGE_EDITOR_DIAGNOSTIC=$(PAGE_EDITOR_DIAGNOSTIC) GUARD_PAGE_DIAGNOSTIC=$(GUARD_PAGE_DIAGNOSTIC) RUNTIME_STACK_DIAGNOSTIC=$(RUNTIME_STACK_DIAGNOSTIC) > "$@"
endif

$(OBJ_DIR)/arch/%.d: arch/$(ARCH)/%.cpp
	@$(call MKDIR,$(OBJ_DIR)/arch)
	@echo "Bootstrapping dependencies for $<..."
	$(CXX) $(CFLAGS) $(DEPFLAGS) -c $< -o $(OBJ_DIR)/arch/$*.o

$(OBJ_DIR)/arch/%.o: arch/$(ARCH)/%.asm
	@$(call MKDIR,$(OBJ_DIR)/arch)
	@echo "Assembling $<..."
	$(AS) $(ASFLAGS) $< -o $@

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
