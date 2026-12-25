#pragma once

#include "Uefi.h"
#include "Library/UefiLib.h"
#include "Library/MemoryAllocationLib.h"
#include "Library/BaseMemoryLib.h"
#include "Library/PrintLib.h"
#include "Protocol/SimpleFileSystem.h"
#include <stdint.h>

// ---- Minimal ELF64 definitions needed by elf.cpp ----
typedef uint16_t Elf64_Half;
typedef uint32_t Elf64_Word;
typedef int32_t  Elf64_Sword;
typedef uint64_t Elf64_Xword;
typedef int64_t  Elf64_Sxword;
typedef uint64_t Elf64_Addr;
typedef uint64_t Elf64_Off;

// ELF header
typedef struct {
    unsigned char e_ident[16];
    Elf64_Half    e_type;
    Elf64_Half    e_machine;
    Elf64_Word    e_version;
    Elf64_Addr    e_entry;
    Elf64_Off     e_phoff;
    Elf64_Off     e_shoff;
    Elf64_Word    e_flags;
    Elf64_Half    e_ehsize;
    Elf64_Half    e_phentsize;
    Elf64_Half    e_phnum;
    Elf64_Half    e_shentsize;
    Elf64_Half    e_shnum;
    Elf64_Half    e_shstrndx;
} Elf64_Ehdr;

// Program header
typedef struct {
    Elf64_Word  p_type;
    Elf64_Word  p_flags;
    Elf64_Off   p_offset;
    Elf64_Addr  p_vaddr;
    Elf64_Addr  p_paddr;
    Elf64_Xword p_filesz;
    Elf64_Xword p_memsz;
    Elf64_Xword p_align;
} Elf64_Phdr;

// Program header types we care about
#define PT_NULL  0
#define PT_LOAD  1

#define ELF_MACHINE_X86_64 62

// Lays out the ELF64 image held in Image[0..ImageBytes) in new pages. It reads
// only that buffer (the bytes boot_image::ReadVerified hashed), never the file.
EFI_STATUS LoadElf(
    EFI_SYSTEM_TABLE* SystemTable,
    CONST UINT8* Image,
    UINT64 ImageBytes,
    UINT64* kernelBase,
    UINT64* kernelEntryOffset,
    UINT64* outKernelTotalSizeBytes = nullptr,
    UINT64* outMinLoadVaddr = nullptr
);
