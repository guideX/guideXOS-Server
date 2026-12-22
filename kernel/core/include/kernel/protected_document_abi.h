#pragma once
#include "protected_document_service.h"

namespace kernel { namespace protected_document {
static constexpr uint64_t OpenOp=0x1201, ReadOp=0x1202, BeginOp=0x1203,
    AppendOp=0x1204, CommitOp=0x1205, CloseOp=0x1206;
static constexpr uint64_t Version=1;
// RDI=version, RSI=mode for open or token for other operations,
// RDX=user buffer, RCX=length, R8=read offset. All other fields must be zero.
// Copy supplies from_user(address,buffer,length) and to_user(address,buffer,length).
template<class Backend,class Copy>
int64_t dispatch(Service<Backend>& service, Copy& copy, Owner owner,
                 uint64_t op,uint64_t version,uint64_t object,uint64_t address,
                 uint64_t length,uint64_t offset) {
    if (version!=Version) return Invalid;
    if (op==OpenOp || op==ReadOp || op==AppendOp) {
        if (!address || !length || length>Transfer) return Invalid;
    } else if (address || length || offset) return Invalid;
    if (op!=ReadOp && offset) return Invalid;
    uint8_t buf[Transfer];
    switch (op) {
    case OpenOp:
        if (length>=sizeof(Path::value) || object>UINT32_MAX) return Invalid;
        if (!copy.from_user(address,buf,static_cast<uint32_t>(length))) return BadAddress;
        return service.open(owner,reinterpret_cast<const char*>(buf),length,
                            static_cast<uint32_t>(object));
    case ReadOp: {
        if (offset>MaxBytes || length>MaxBytes-offset) return Invalid;
        int64_t r=service.read(owner,object,static_cast<uint32_t>(offset),buf,
                               static_cast<uint32_t>(length));
        if (r>0 && !copy.to_user(address,buf,static_cast<uint32_t>(r))) return BadAddress;
        return r;
    }
    case AppendOp:
        if (!copy.from_user(address,buf,static_cast<uint32_t>(length))) return BadAddress;
        return service.append(owner,object,buf,static_cast<uint32_t>(length));
    case BeginOp: return service.begin(owner,object);
    case CommitOp: return service.commit(owner,object);
    case CloseOp: return service.close(owner,object);
    default: return Invalid;
    }
}
} }
