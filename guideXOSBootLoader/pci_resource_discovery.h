#pragma once
#include "Uefi.h"
#include "pci_resource_wire.h"

// The protocol layout follows UEFI 2.11 section 14.4.1. Only read methods
// are callable through this adapter. UEFI x64 uses the Microsoft x64 ABI.
namespace gx_pci_discovery {
static inline UINT64 lookup_bar0(const UINT8* section,UINT8 bus,UINT8 dev,UINT8 fn,
                                 UINT16 vendor,UINT16 device,UINT64 base) {
    using namespace gx_pci_wire;
    if (!valid(section,Capacity)) return 0;
    for (UINT32 i=0;i<u32(section+20);++i) {
        const UINT8* r=section+HeaderBytes+i*RecordBytes;
        if (record_valid(r) && !r[0] && !r[1] && r[2]==bus && r[3]==dev &&
            r[4]==fn && !r[5] && (r[8]|r[9]<<8)==vendor &&
            (r[10]|r[11]<<8)==device && u64(r+16)==base) return u64(r+24);
    }
    return 0;
}
struct Io;
using ConfigRead=EFI_STATUS (EFIAPI *)(Io*,UINT32,UINT32,UINTN,VOID*);
using Location=EFI_STATUS (EFIAPI *)(Io*,UINTN*,UINTN*,UINTN*,UINTN*);
using Bar=EFI_STATUS (EFIAPI *)(Io*,UINT8,UINT64*,VOID**);
struct Access { VOID* read; VOID* write; };
struct Config { ConfigRead read; VOID* write; };
struct Io {
    VOID* pollMem; VOID* pollIo; Access mem; Access port; Config pci;
    VOID* copyMem; VOID* map; VOID* unmap; VOID* allocate; VOID* free;
    VOID* flush; Location location; VOID* attributes; Bar getBar; VOID* setBar;
    UINT64 romSize; VOID* rom;
};
using Locate=EFI_STATUS (EFIAPI *)(UINT32,EFI_GUID*,VOID*,UINTN*,EFI_HANDLE**);
struct Stats { UINT32 handles, queries, accepted, rejected, alignmentDescriptors; UINT64 firstMax, firstLength; };
static inline bool edk_vendor(const CHAR16* vendor) {
    static const CHAR16 name[]={'E','D','K',' ','I','I',0};
    if (!vendor) return false;
    for (unsigned i=0;i<7;++i) if (vendor[i]!=name[i]) return false;
    return true;
}
static inline bool readable_pool_span(EFI_BOOT_SERVICES* bs,VOID* scratch,UINTN capacity,
                                     const VOID* ptr,UINTN bytes) {
    UINTN size=capacity,key=0,stride=0; UINT32 version=0;
    if (EFI_ERROR(bs->GetMemoryMap(&size,(EFI_MEMORY_DESCRIPTOR*)scratch,&key,&stride,&version)) ||
        stride<sizeof(EFI_MEMORY_DESCRIPTOR) || size>capacity || size%stride) return false;
    UINT64 address=(UINT64)(UINTN)ptr;
    if (!address || address>UINT64_MAX-bytes) return false;
    for (UINTN off=0;off<size;off+=stride) {
        auto* d=(EFI_MEMORY_DESCRIPTOR*)((UINT8*)scratch+off);
        if (d->Type!=EfiBootServicesData && d->Type!=EfiLoaderData) continue;
        if (d->NumberOfPages>UINT64_MAX/4096) continue;
        UINT64 n=d->NumberOfPages*4096, b=d->PhysicalStart;
        if (b<=UINT64_MAX-n && address>=b && address+bytes<=b+n) return true;
    }
    return false;
}
// Called once before the final memory map. A firmware memory descriptor bounds
// readable pages, not the pool allocation itself. The fixed 48-byte shape also
// relies on the protocol's conforming pool-buffer contract.
static inline void collect(EFI_SYSTEM_TABLE* st,UINT8* out,Stats* stats=nullptr) {
    using namespace gx_pci_wire;
    for (UINT32 i=0;i<Capacity;++i) out[i]=0;
    UINT32 count=0; bool partial=false;
    bool edk=edk_vendor(st->FirmwareVendor);
    auto* bs=st->BootServices;
    EFI_GUID guid={0x4cf5b200,0x68b8,0x4ca5,{0x9e,0xec,0xb2,0x3e,0x3f,0x50,0x02,0x9a}};
    EFI_HANDLE* handles=nullptr; UINTN n=0;
    VOID* scratch=nullptr; const UINTN scratchBytes=256*1024;
    auto locate=(Locate)bs->LocateHandleBuffer;
    if (!locate || EFI_ERROR(bs->AllocatePool(EfiLoaderData,scratchBytes,&scratch))) {
        finish(out,0,Partial); return;
    }
    EFI_STATUS status=locate(2,&guid,nullptr,&n,&handles); // ByProtocol
    if (stats) stats->handles=(UINT32)(n<=1024?n:0);
    if (status!=EFI_NOT_FOUND && EFI_ERROR(status)) partial=true;
    if (!EFI_ERROR(status) && (n>1024 || !handles)) partial=true;
    if (!partial && !EFI_ERROR(status)) for (UINTN k=0;k<n;++k) {
        Io* io=nullptr;
        if (EFI_ERROR(bs->HandleProtocol(handles[k],&guid,(VOID**)&io)) || !io ||
            !io->location || !io->pci.read || !io->getBar) { partial=true; continue; }
        UINTN seg=0,bus=0,dev=0,fn=0;
        UINT32 id=0,cls=0,hdr=0,bars[6]={};
        if (EFI_ERROR(io->location(io,&seg,&bus,&dev,&fn)) || seg>65535 ||
            bus>255 || dev>31 || fn>7 ||
            EFI_ERROR(io->pci.read(io,2,0,1,&id)) || !id || id==UINT32_MAX ||
            EFI_ERROR(io->pci.read(io,2,8,1,&cls)) ||
            EFI_ERROR(io->pci.read(io,2,12,1,&hdr))) { partial=true; continue; }
        unsigned ht=(hdr>>16)&0x7f, barCount=ht==0?6:ht==1?2:0;
        if (!barCount || EFI_ERROR(io->pci.read(io,2,0x10,barCount,bars))) {
            partial=true; continue;
        }
        for (unsigned j=0;j<barCount;++j) {
            UINT32 lo=bars[j]; if (!lo || lo==UINT32_MAX || (lo&1)) continue;
            unsigned encoding=(lo>>1)&3;
            if (encoding!=0 && encoding!=2) { partial=true; continue; }
            UINT8 width=encoding==2?64:32;
            UINT64 base=lo&~UINT32(15);
            if (width==64) {
                if (j+1>=barCount) { partial=true; break; }
                base|=UINT64(bars[j+1])<<32;
            }
            unsigned index=j; if (width==64) ++j;
            if (!base) continue;
            VOID* resources=nullptr;
            if (stats) ++stats->queries;
            status=io->getBar(io,(UINT8)index,nullptr,&resources);
            UINT64 length=0; bool ok=false,alignment=false;
            if (!EFI_ERROR(status) && resources &&
                readable_pool_span(bs,scratch,scratchBytes,resources,48)) {
                ok=parse_bar((const UINT8*)resources,48,width,base,length,edk,&alignment);
                if (!ok && stats && !stats->rejected) {
                    stats->firstMax=u64((const UINT8*)resources+22);
                    stats->firstLength=u64((const UINT8*)resources+38);
                }
            }
            if (resources) bs->FreePool(resources);
            if (!ok || count>=MaxRecords) { if (stats) ++stats->rejected; partial=true; continue; }
            UINT8* r=out+HeaderBytes+count*RecordBytes;
            r[0]=(UINT8)seg; r[1]=(UINT8)(seg>>8); r[2]=(UINT8)bus;
            r[3]=(UINT8)dev; r[4]=(UINT8)fn; r[5]=(UINT8)index; r[6]=width;
            r[8]=(UINT8)id; r[9]=(UINT8)(id>>8); r[10]=(UINT8)(id>>16); r[11]=(UINT8)(id>>24);
            r[12]=(UINT8)(cls>>8); r[13]=(UINT8)(cls>>16); r[14]=(UINT8)(cls>>24);
            put64(r+16,base); put64(r+24,length); put32(r+32,FirmwarePciIo); put32(r+36,alignment?3:1);
            if (!record_valid(r)) { for (unsigned t=0;t<RecordBytes;++t) r[t]=0; partial=true; continue; }
            ++count;
            if (stats) ++stats->accepted;
            if (stats && alignment) ++stats->alignmentDescriptors;
        }
    }
    if (handles) bs->FreePool(handles);
    bs->FreePool(scratch);
    finish(out,count,partial?Partial:Complete);
}
}
