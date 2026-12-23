#include "../kernel/core/include/kernel/protected_document_replace.h"
#include <cassert>
#include <map>
#include <string>
#include <vector>
#include <cstring>
using namespace kernel::protected_document;
struct Files {
    std::map<std::string,std::vector<uint8_t>> files;
    std::string path;
    size_t pos=0;
    int failWrite=0, failSync=0, failRename=0, syncs=0, renames=0;
    bool trusted() const { return true; }
    bool exists(const char* p) { return files.count(p)!=0; }
    int create_exclusive(const char* p) {
        if (exists(p)) return -1;
        files[p]={}; path=p; pos=0; return 1;
    }
    int open_read(const char* p) {
        if (!exists(p)) return -1;
        path=p; pos=0; return 1;
    }
    int64_t write(int,const uint8_t* p,uint32_t n) {
        if (failWrite==1) return n-1;
        if (failWrite==2) return -28; // storage full
        auto& v=files[path]; v.insert(v.end(),p,p+n); return n;
    }
    int64_t read(int,uint8_t* p,uint32_t n) {
        auto& v=files[path]; size_t k=v.size()-pos;
        if (k>n) k=n;
        if (k) memcpy(p,v.data()+pos,k);
        pos+=k; return k;
    }
    bool sync(int) { return ++syncs!=failSync; }
    bool close(int) { return true; }
    bool rename(const char* a,const char* b) {
        if (++renames==failRename || !exists(a) || exists(b)) return false;
        files[b]=files[a]; files.erase(a); return true;
    }
    bool remove(const char* p) { return files.erase(p)!=0; }
};
struct Backend {
    Files files;
    Replacement<Files> replacement{files};
    int64_t read(const char* p,uint32_t off,uint8_t* dst,uint32_t n) {
        auto it=files.files.find(p);
        if (it==files.files.end() || off>it->second.size()) return Io;
        size_t k=it->second.size()-off; if (k>n) k=n;
        if (k) memcpy(dst,it->second.data()+off,k);
        return k;
    }
    bool replace(const char* p,const uint8_t* b,uint32_t n) {
        return replacement.replace(p,b,n);
    }
};
int main() {
    const char path[]="/Documents/NOTE.TXT";
    Owner a{1,1,Read|Write}, b{2,1,Read|Write}, revoked{1,1,0};
    Backend io; Service<Backend> svc(io);
    assert(svc.open(revoked,path,strlen(path),Read)==Denied);
    for (const char* p:{"/Documents/../NOTE.TXT","/AppData/NOTE.TXT",
                        "/Documents/NOTE~1.TXT","/System/NOTE.TXT",
                        "/Documents//NOTE.TXT","/Documents/NOTE.TXT/"})
        assert(svc.open(a,p,strlen(p),Read)==Denied);
    int64_t h=svc.open(a,path,strlen(path),Read|Write);
    int64_t other=svc.open(b,path,strlen(path),Read|Write);
    assert(h>0 && other>0 && h!=other);
    uint8_t data[MaxBytes]; memset(data,'x',sizeof data);
    assert(svc.begin(b,h)==BadHandle && svc.begin(revoked,h)==BadHandle);
    assert(svc.begin(a,h)==0 && svc.begin(b,other)==Busy);
    for (unsigned i=0;i<MaxBytes;i+=Transfer)
        assert(svc.append(a,h,data,Transfer)==Transfer);
    assert(svc.append(a,h,data,1)==Full);
    assert(svc.commit(a,h)==0);
    uint8_t out[Transfer]{};
    assert(svc.read(a,h,0,out,Transfer)==Transfer && !memcmp(data,out,Transfer));
    assert(svc.read(a,h,0,nullptr,1)==Invalid);
    assert(svc.read(a,h,UINT32_MAX,out,2)==Invalid);
    assert(svc.close(a,h)==0 && svc.close(a,h)==BadHandle);
    assert(svc.read(a,h,0,out,1)==BadHandle);
    svc.close_owner(b); assert(svc.count()==0);
    for (int failure=0;failure<5;++failure) {
        Backend f; f.files.files[path]={'o','l','d'};
        if (failure==0) f.files.failWrite=1;
        if (failure==1) f.files.failSync=1;
        if (failure==2) f.files.failRename=2;
        if (failure==3) f.files.failSync=2;
        if (failure==4) f.files.failWrite=2;
        assert(!f.replace(path,data,12));
        assert((f.files.files[path]==std::vector<uint8_t>{'o','l','d'}));
        assert(f.files.files.size()==1);
    }
}
