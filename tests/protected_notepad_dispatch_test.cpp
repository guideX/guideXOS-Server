#include "../kernel/core/include/kernel/protected_document_abi.h"
#include "../kernel/core/include/kernel/protected_notepad_model.h"
#include <cassert>
#include <cstring>
using namespace kernel::protected_document;
struct Storage {
    uint8_t bytes[MaxBytes]{};
    uint32_t size=0;
    bool fail=false;
    int64_t read(const char*,uint32_t off,uint8_t* out,uint32_t n) {
        if(off>size) return Io;
        if(n>size-off) n=size-off;
        memcpy(out,bytes+off,n); return n;
    }
    bool replace(const char*,const uint8_t* p,uint32_t n) {
        if(fail) return false;
        memcpy(bytes,p,n); size=n; return true;
    }
};
struct Copy {
    uint8_t data[1024]{};
    bool from_user(uint64_t a,void* p,uint32_t n) {
        if(!a || a>sizeof(data) || n>sizeof(data)-a) return false;
        memcpy(p,data+a,n); return true;
    }
    bool to_user(uint64_t a,const void* p,uint32_t n) {
        if(!a || a>sizeof(data) || n>sizeof(data)-a) return false;
        memcpy(data+a,p,n); return true;
    }
};
int main() {
    kernel::protected_notepad::Document a,b;
    for(unsigned i=0;i<a.capacity;++i) assert(a.insert_byte('x'));
    assert(!a.insert_byte('y') && b.size()==0);
    a.move(1); a.move(4,true); assert(a.insert_byte('\n'));
    assert(a.size()==4094 && a.data()[1]=='\n');
    a.erase(true); assert(a.size()==4093);
    a.move(0); a.erase(true); assert(a.size()==4093);
    a.move(a.size()); a.erase(false); assert(a.size()==4093);
    a.mark_saved(); assert(!a.modified());
    Storage io; Service<Storage> svc(io); Copy cp;
    Owner one{1,1,Read|Write}, two{2,1,Read|Write};
    memcpy(cp.data+1,"/Documents/NOTE.TXT",19);
    auto h=dispatch(svc,cp,one,OpenOp,Version,Read|Write,1,19,0);
    assert(h>0);
    assert(dispatch(svc,cp,two,ReadOp,Version,h,40,1,0)==BadHandle);
    assert(dispatch(svc,cp,one,ReadOp,Version,h,0,1,0)==Invalid);
    assert(dispatch(svc,cp,one,OpenOp,Version,Read,1023,19,0)==BadAddress);
    assert(dispatch(svc,cp,one,BeginOp,Version,h,0,0,0)==0);
    memcpy(cp.data+40,"a\nb",3);
    assert(dispatch(svc,cp,one,AppendOp,Version,h,40,3,0)==3);
    io.fail=true;
    assert(dispatch(svc,cp,one,CommitOp,Version,h,0,0,0)==Io);
    assert(io.size==0);
    io.fail=false;
    assert(dispatch(svc,cp,one,BeginOp,Version,h,0,0,0)==0);
    assert(dispatch(svc,cp,one,AppendOp,Version,h,40,3,0)==3);
    assert(dispatch(svc,cp,one,CommitOp,Version,h,0,0,0)==0);
    assert(dispatch(svc,cp,one,ReadOp,Version,h,60,3,0)==3);
    assert(!memcmp(cp.data+60,"a\nb",3));
    svc.close_owner(one);
    assert(svc.count()==0 && svc.close(one,h)==BadHandle);
    assert(dispatch(svc,cp,one,OpenOp,Version,Read,1,UINT64_MAX,0)==Invalid);
    assert(dispatch(svc,cp,one,ReadOp,Version,h,40,1,UINT64_MAX)==Invalid);
    assert(dispatch(svc,cp,one,CloseOp,Version,h^0x1000,0,0,0)==BadHandle);
    auto reopened=dispatch(svc,cp,one,OpenOp,Version,Read,1,19,0);
    assert(reopened>0 && reopened!=h);
    assert(dispatch(svc,cp,one,ReadOp,Version,reopened,1023,2,0)==BadAddress);
    assert(svc.close(one,reopened)==0);
}
