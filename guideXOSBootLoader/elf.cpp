#include <Uefi.h>
#include "elf.h"
#include "amd64_boot_paging.h"
#include "uefi_shim.h"

EFI_STATUS LoadElf(
    EFI_SYSTEM_TABLE* SystemTable,
    CONST UINT8* Image,
    UINT64 ImageBytes,
    UINT64* kernelBase,
    UINT64* kernelEntryOffset,
    UINT64* outKernelTotalSizeBytes,
    UINT64* outMinLoadVaddr
)
{
    // --- 1. ELF header ---
    Elf64_Ehdr ehdr;
    if (!Image || ImageBytes < sizeof(ehdr)) {
        Print((CONST CHAR16*)L"ELF: Image is too small\n");
        return EFI_LOAD_ERROR;
    }
    CopyMem(&ehdr, Image, sizeof(ehdr));

    // Basic ELF sanity checks (64-bit, etc.)
    if (ehdr.e_ident[0] != 0x7F ||
        ehdr.e_ident[1] != 'E'  ||
        ehdr.e_ident[2] != 'L'  ||
        ehdr.e_ident[3] != 'F') {
        Print((CONST CHAR16*)L"ELF: Not an ELF file\n");
        return EFI_LOAD_ERROR;
    }

    if (ehdr.e_ident[4] != 2) { // EI_CLASS == ELFCLASS64
        Print((CONST CHAR16*)L"ELF: Not ELF64\n");
        return EFI_LOAD_ERROR;
    }

    if (ehdr.e_machine != ELF_MACHINE_X86_64) {
        Print((CONST CHAR16*)L"ELF: Not an x86-64 kernel\n");
        return EFI_LOAD_ERROR;
    }

    if (ehdr.e_phoff == 0 || ehdr.e_phnum == 0 || ehdr.e_phentsize != sizeof(Elf64_Phdr)) {
        Print((CONST CHAR16*)L"ELF: Invalid program header table\n");
        return EFI_LOAD_ERROR;
    }

    // --- 2. Copy the program headers (e_phoff may be unaligned) ---
    UINTN phTableSize = (UINTN)ehdr.e_phnum * ehdr.e_phentsize;
    if (ehdr.e_phoff > ImageBytes || phTableSize > ImageBytes - ehdr.e_phoff) {
        Print((CONST CHAR16*)L"ELF: Program header table is outside the image\n");
        return EFI_LOAD_ERROR;
    }
    Elf64_Phdr* phdrs = (Elf64_Phdr*)LocalAllocatePool(SystemTable, phTableSize);
    if (!phdrs) {
        Print((CONST CHAR16*)L"ELF: Failed to allocate program header table\n");
        return EFI_OUT_OF_RESOURCES;
    }

    CopyMem(phdrs, Image + ehdr.e_phoff, phTableSize);

    // --- 3. Find min/max vaddr to determine total image span ---
    UINT64 minLoadVaddr = (UINT64)-1;
    UINT64 maxLoadVaddr = 0;

    using namespace guideXOS::amd64_boot_paging;
    for (UINT16 i = 0; i < ehdr.e_phnum; ++i) {
        Elf64_Phdr* ph = (Elf64_Phdr*)((UINT8*)phdrs + i * ehdr.e_phentsize);

        if (ph->p_type != PT_LOAD || ph->p_memsz == 0) {
            continue;
        }

        if (ph->p_vaddr >= kIdentityLimit ||
            ph->p_memsz > kIdentityLimit - ph->p_vaddr ||
            ph->p_filesz > ph->p_memsz ||
            ph->p_offset > ImageBytes ||
            ph->p_filesz > ImageBytes - ph->p_offset) {
            Print((CONST CHAR16*)L"ELF: Invalid PT_LOAD range\n");
            LocalFreePool(SystemTable, phdrs, phTableSize);
            return EFI_LOAD_ERROR;
        }

        if (ph->p_vaddr < minLoadVaddr) {
            minLoadVaddr = ph->p_vaddr;
        }

        UINT64 segEnd = ph->p_vaddr + ph->p_memsz;
        if (segEnd > maxLoadVaddr) {
            maxLoadVaddr = segEnd;
        }
    }

    if (minLoadVaddr == (UINT64)-1 || (minLoadVaddr & kPageMask) != 0) {
        Print((CONST CHAR16*)L"ELF: No usable PT_LOAD segments\n");
        LocalFreePool(SystemTable, phdrs, phTableSize);
        return EFI_LOAD_ERROR;
    }

    bool entryValid = false;
    for (UINT16 i = 0; i < ehdr.e_phnum; ++i) {
        const Elf64_Phdr* ph = &phdrs[i];
        if (ph->p_type == PT_LOAD && ehdr.e_entry >= ph->p_vaddr &&
            ehdr.e_entry - ph->p_vaddr < ph->p_memsz) {
            entryValid = true;
            break;
        }
    }
    if (!entryValid) {
        Print((CONST CHAR16*)L"ELF: Entry point 0x%lx is not in any PT_LOAD segment\n", ehdr.e_entry);
        LocalFreePool(SystemTable, phdrs, phTableSize);
        return EFI_LOAD_ERROR;
    }

    UINT64 totalSize = maxLoadVaddr - minLoadVaddr;

    Print((CONST CHAR16*)L"ELF: vaddr range 0x%lx - 0x%lx (size 0x%lx)\n", 
          minLoadVaddr, maxLoadVaddr, totalSize);

    // --- 4. Allocate contiguous physical memory ---
    UINTN numPages = (UINTN)((totalSize + EFI_PAGE_SIZE - 1) / EFI_PAGE_SIZE);
    EFI_PHYSICAL_ADDRESS physBase = kIdentityLimit - 1;

    EFI_STATUS status = SystemTable->BootServices->AllocatePages(
        AllocateMaxAddress,
        EfiLoaderData,
        numPages,
        &physBase
    );
    if (EFI_ERROR(status)) {
        Print((CONST CHAR16*)L"ELF: AllocatePages failed: %r\n", status);
        LocalFreePool(SystemTable, phdrs, phTableSize);
        return status;
    }
    if (physBase == 0 || (physBase & kPageMask) != 0 ||
        physBase >= kIdentityLimit || totalSize > kIdentityLimit - physBase) {
        SystemTable->BootServices->FreePages(physBase, numPages);
        LocalFreePool(SystemTable, phdrs, phTableSize);
        return EFI_NO_MAPPING;
    }

    UINT8* basePtr = (UINT8*)(UINTN)physBase;

    // Zero the entire region first (handles gaps and BSS)
    SetMem(basePtr, (UINTN)totalSize, 0);

    Print((CONST CHAR16*)L"ELF: Allocated %u pages at 0x%lx\n", (UINT32)numPages, physBase);

    // --- 5. Load each PT_LOAD segment at its relative offset ---
    for (UINT16 i = 0; i < ehdr.e_phnum; ++i) {
        Elf64_Phdr* ph = (Elf64_Phdr*)((UINT8*)phdrs + i * ehdr.e_phentsize);

        if (ph->p_type != PT_LOAD || ph->p_memsz == 0) {
            continue;
        }

        UINT64 relativeOffset = ph->p_vaddr - minLoadVaddr;
        UINT8* segDest = basePtr + relativeOffset;

        Print((CONST CHAR16*)L"ELF: Loading seg %u: vaddr=0x%lx -> phys=0x%lx (filesz=0x%lx)\n",
              (UINT32)i, ph->p_vaddr, (UINT64)(UINTN)segDest, ph->p_filesz);

        if (ph->p_filesz > 0) {
            CopyMem(segDest, Image + ph->p_offset, (UINTN)ph->p_filesz);
        }
    }

    // --- 6. Compute entry offset ---
    UINT64 entryOffset = ehdr.e_entry - minLoadVaddr;

    Print((CONST CHAR16*)L"ELF: Entry vaddr=0x%lx, offset=0x%lx, physEntry=0x%lx\n",
          ehdr.e_entry, entryOffset, physBase + entryOffset);

    *kernelBase        = (UINT64)physBase;
    *kernelEntryOffset = entryOffset;
    if (outKernelTotalSizeBytes) {
        *outKernelTotalSizeBytes = totalSize;
    }
    if (outMinLoadVaddr) {
        *outMinLoadVaddr = minLoadVaddr;
    }

    LocalFreePool(SystemTable, phdrs, phTableSize);
    return EFI_SUCCESS;
}

