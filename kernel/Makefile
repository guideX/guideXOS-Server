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

# Reject empty or redirected output variables before dependency files can be
# remade. A missing BUILD_DIR must never turn $(OBJ_DIR) into /obj.
ifeq ($(strip $(BUILD_DIR)),)
$(error BUILD_DIR must be nonempty and inside the repository)
endif
ifneq ($(filter $(GUIDEXOS_REPO_ROOT)/%,$(abspath $(BUILD_DIR))),$(abspath $(BUILD_DIR)))
$(error BUILD_DIR must resolve inside the repository: $(BUILD_DIR))
endif
ifneq ($(filter $(abspath $(BUILD_DIR))/%,$(abspath $(OBJ_DIR) $(BIN_DIR))),$(abspath $(OBJ_DIR) $(BIN_DIR)))
$(error OBJ_DIR and BIN_DIR must resolve inside BUILD_DIR)
endif
ifneq ($(filter $(abspath $(BIN_DIR))/%,$(abspath $(KERNEL_PE) $(KERNEL))),$(abspath $(KERNEL_PE) $(KERNEL)))
$(error Kernel outputs must resolve inside BIN_DIR)
endif
BUILD_OUTPUT_PATH_CHECK := $(shell python -B ../tools/build_output_guard.py --build "$(BUILD_DIR)" "$(OBJ_DIR)" "$(BIN_DIR)" "$(KERNEL_PE)" "$(KERNEL)")
ifneq ($(BUILD_OUTPUT_PATH_CHECK),BUILD_OUTPUT_PATHS_OK)
$(error Build output path validation failed)
endif

# Opt-in NAVHTTPS30 builds use fixed paths. Check before make can remake any
# included dependency files. The wrapper also checks the tree before launch.
ifdef NAVHTTPS30_PROFILE
ifneq ($(filter $(NAVHTTPS30_PROFILE),ordinary qualification),$(NAVHTTPS30_PROFILE))
$(error Invalid NAVHTTPS30_PROFILE)
endif
NAVHTTPS30_EXPECTED := ../out/navhttps30-guest-qualification/build/$(NAVHTTPS30_PROFILE)
ifneq ($(BUILD_DIR),$(NAVHTTPS30_EXPECTED))
$(error NAVHTTPS30 BUILD_DIR must be $(NAVHTTPS30_EXPECTED))
endif
ifneq ($(OBJ_DIR),$(NAVHTTPS30_EXPECTED)/obj)
$(error Invalid NAVHTTPS30 OBJ_DIR)
endif
ifneq ($(BIN_DIR),$(NAVHTTPS30_EXPECTED)/bin)
$(error Invalid NAVHTTPS30 BIN_DIR)
endif
ifneq ($(KERNEL_PE),$(NAVHTTPS30_EXPECTED)/bin/kernel.pe)
$(error Invalid NAVHTTPS30 KERNEL_PE)
endif
ifneq ($(KERNEL),$(NAVHTTPS30_EXPECTED)/bin/kernel.elf)
$(error Invalid NAVHTTPS30 KERNEL)
endif
NAVHTTPS30_PATH_CHECK := $(shell python -B ../tools/navhttps30_paths.py)
ifneq ($(NAVHTTPS30_PATH_CHECK),NAVHTTPS30_PATHS_OK)
$(error NAVHTTPS30 output path validation failed)
endif
endif

# Architecture-specific settings (sets CXX, AS, LD, and ARCH_CFLAGS)
include arch/$(ARCH)/Makefile.arch
CC ?= $(subst g++,gcc,$(CXX))

MBEDTLS_GUIDEXOS_ENABLED := 0
MBEDTLS_GUIDEXOS_COMPILE_PROBE_ENABLED := 0
MBEDTLS_GUIDEXOS_LINK_ENABLED := 0
MBEDTLS_GUIDEXOS_REPO_ROOT := $(GUIDEXOS_REPO_ROOT)
MBEDTLS_GUIDEXOS_MANIFEST := $(GUIDEXOS_REPO_ROOT)/guidexos/mbedtls_sources.mk
ED25519_GUIDEXOS_MANIFEST := $(GUIDEXOS_REPO_ROOT)/guidexos/libsodium_ed25519_sources.mk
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

ifeq ($(wildcard $(ED25519_GUIDEXOS_MANIFEST)),)
ifeq ($(ARCH),amd64)
$(error guideXOS Ed25519 verification profile is missing)
endif
endif
ifeq ($(ARCH),amd64)
include $(ED25519_GUIDEXOS_MANIFEST)
ifeq ($(GUIDEXOS_ED25519_LAYOUT_READY),0)
$(error guideXOS Ed25519 dependency/profile is incomplete)
endif
else
GUIDEXOS_ED25519_C_SOURCES :=
GUIDEXOS_ED25519_CFLAGS :=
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
MBEDTLS_C_SOURCES := $(if $(filter 1,$(MBEDTLS_GUIDEXOS_LINK_ENABLED)),$(MBEDTLS_GUIDEXOS_C_SOURCES))
MBEDTLS_COMPILE_PROBE_C_SOURCES := $(if $(filter 1,$(MBEDTLS_GUIDEXOS_COMPILE_PROBE_ENABLED)),$(MBEDTLS_GUIDEXOS_COMPILE_PROBE_C_SOURCES))
ED25519_C_SOURCES := $(GUIDEXOS_ED25519_C_SOURCES)

# Object files
CORE_OBJS := $(patsubst core/%.cpp,$(OBJ_DIR)/core/%.o,$(CORE_SOURCES))
ARCH_OBJS := $(patsubst arch/$(ARCH)/%.cpp,$(OBJ_DIR)/arch/%.o,$(ARCH_SOURCES))
ASM_OBJS := $(patsubst arch/$(ARCH)/%.asm,$(OBJ_DIR)/arch/%.o,$(ASM_SOURCES))
ASM_OBJS += $(patsubst arch/$(ARCH)/%.s,$(OBJ_DIR)/arch/%.o,$(filter %.s,$(ASM_SOURCES)))
MBEDTLS_C_OBJS := $(patsubst $(GUIDEXOS_REPO_ROOT)/third_party/%.c,$(OBJ_DIR)/third_party/%.o,$(MBEDTLS_C_SOURCES))
MBEDTLS_COMPILE_PROBE_C_OBJS := $(patsubst $(GUIDEXOS_REPO_ROOT)/third_party/%.c,$(OBJ_DIR)/third_party/%.o,$(MBEDTLS_COMPILE_PROBE_C_SOURCES))
ED25519_C_OBJS := $(patsubst $(GUIDEXOS_REPO_ROOT)/third_party/%.c,$(OBJ_DIR)/third_party/%.o,$(ED25519_C_SOURCES))

ALL_OBJS := $(CORE_OBJS) $(ARCH_OBJS) $(ASM_OBJS) $(MBEDTLS_C_OBJS) $(ED25519_C_OBJS)
ifneq ($(filter $(abspath $(OBJ_DIR))/%,$(abspath $(ALL_OBJS) $(MBEDTLS_COMPILE_PROBE_C_OBJS))),$(abspath $(ALL_OBJS) $(MBEDTLS_COMPILE_PROBE_C_OBJS)))
$(error Object output escapes OBJ_DIR)
endif
ifdef NAVHTTPS30_PROFILE
ifneq ($(strip $(filter-out $(OBJ_DIR)/%,$(ALL_OBJS) $(MBEDTLS_COMPILE_PROBE_C_OBJS))),)
$(error NAVHTTPS30 object path escapes isolated output directory)
endif
endif
DEPFILES := $(CORE_OBJS:.o=.d) $(ARCH_OBJS:.o=.d) $(MBEDTLS_COMPILE_PROBE_C_OBJS:.o=.d) $(ED25519_C_OBJS:.o=.d)

# Targets
.PHONY: all clean info verify-mbedtls-guidexos verify-libsodium-ed25519 mbedtls-guidexos-compile-probe

all: verify-mbedtls-guidexos verify-libsodium-ed25519 mbedtls-guidexos-compile-probe $(KERNEL)

verify-mbedtls-guidexos:
	@powershell -NoProfile -ExecutionPolicy Bypass -File "$(GUIDEXOS_REPO_ROOT)/scripts/verify-mbedtls-profile.ps1" -DependencyRoot "$(GUIDEXOS_REPO_ROOT)/third_party/mbedtls" -RepoRoot "$(GUIDEXOS_REPO_ROOT)"

ifeq ($(ARCH),amd64)
verify-libsodium-ed25519:
	@powershell -NoProfile -ExecutionPolicy Bypass -File "$(GUIDEXOS_REPO_ROOT)/scripts/verify-libsodium-ed25519-profile.ps1" -RepoRoot "$(GUIDEXOS_REPO_ROOT)"
else
verify-libsodium-ed25519:
endif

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
$(KERNEL_PE): $(ALL_OBJS) $(ED25519_GUIDEXOS_MANIFEST) $(GUIDEXOS_REPO_ROOT)/guidexos/libsodium_ed25519_sources.sha256
	@$(call MKDIR,$(BIN_DIR))
	@echo "Linking $(ARCH) kernel (PE format)..."
ifeq ($(NAVHTTPS32_LINK_RESPONSE),1)
	$(file >$(BIN_DIR)/kernel-link.rsp,$(LDFLAGS) -o $@ $(ALL_OBJS) $(LIBS))
	$(LD) @$(BIN_DIR)/kernel-link.rsp
else
	$(LD) $(LDFLAGS) -o $@ $(ALL_OBJS) $(LIBS)
endif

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
	$(LD) $(LDFLAGS) -o $@ $(ALL_OBJS) $(LIBS)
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

$(OBJ_DIR)/arch/%.o: arch/$(ARCH)/%.s
	@$(call MKDIR,$(OBJ_DIR)/arch)
	@echo "Assembling $<..."
	$(AS) $(ASFLAGS) $< -o $@

$(OBJ_DIR)/third_party/%.o: $(GUIDEXOS_REPO_ROOT)/third_party/%.c
	@$(call MKDIR,$(dir $@))
	@echo "Compiling $<..."
	$(CXX) -x c $(filter-out -std=c++14 -fno-exceptions -fno-rtti -nostdinc++,$(CFLAGS)) $(DEPFLAGS) -c $< -o $@

$(OBJ_DIR)/third_party/libsodium/src/%.o: $(GUIDEXOS_REPO_ROOT)/third_party/libsodium/src/%.c | verify-libsodium-ed25519
	@$(call MKDIR,$(dir $@))
	@echo "Compiling pinned libsodium Ed25519 source $<..."
	$(CXX) -x c -std=c11 $(filter-out -std=c++14 -fno-exceptions -fno-rtti -nostdinc++,$(CFLAGS)) $(GUIDEXOS_ED25519_CFLAGS) $(DEPFLAGS) -c $< -o $@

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
