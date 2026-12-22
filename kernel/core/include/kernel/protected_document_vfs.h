#pragma once
#include "protected_document_replace.h"
#include "vfs.h"
#include "block_device.h"
#include "user_data_volume.h"

namespace kernel { namespace protected_document {
// Diagnostic backend. Only the direct, writable Documents mount is accepted.
// Never resolve through /AppData or any other alias.
class VfsFiles {
public:
    bool trusted() const {
        const auto* m=vfs::get_mount("/Documents/NOTE.TXT");
        if ((user_data_volume::last_mount_status()!=user_data_volume::MOUNT_OK &&
             user_data_volume::last_mount_status()!=user_data_volume::MOUNT_ALREADY_READY) ||
            !m || !m->active || m->alias || m->readOnly ||
            m->fsType!=vfs::FS_TYPE_FAT32 ||
            m->blockDeviceGeneration!=block::device_generation(m->blockDevIndex)) return false;
        static const char root[]="/Documents";
        for (size_t i=0;i<sizeof(root);++i) if (m->path[i]!=root[i]) return false;
        return true;
    }
    bool exists(const char* p) { return vfs::exists(p); }
    int create_exclusive(const char* p) {
        uint8_t h=vfs::open(p,vfs::OPEN_WRITE|vfs::OPEN_CREATE|vfs::OPEN_EXCL);
        return h==0xff ? -1 : h;
    }
    int open_read(const char* p) {
        uint8_t h=vfs::open(p,vfs::OPEN_READ); return h==0xff ? -1 : h;
    }
    int64_t read(int h,uint8_t* p,uint32_t n) { return vfs::read(h,p,n); }
    int64_t write(int h,const uint8_t* p,uint32_t n) { return vfs::write(h,p,n); }
    bool sync(int h) { return vfs::flush(h)==vfs::VFS_OK; }
    bool close(int h) { return vfs::close(h)==vfs::VFS_OK; }
    bool rename(const char* a,const char* b) { return vfs::rename(a,b)==vfs::VFS_OK; }
    bool remove(const char* p) { return vfs::unlink(p)==vfs::VFS_OK; }
};
class VfsDocuments {
    VfsFiles files_;
    Replacement<VfsFiles> replacement_{files_};
public:
    int64_t read(const char* path,uint32_t offset,uint8_t* data,uint32_t n) {
        Path canonical{}; size_t npath=0;
        if (!path) return Io;
        while (npath<sizeof(canonical.value) && path[npath]) ++npath;
        if (!canonical_path(path,npath,&canonical) || !files_.trusted()) return Io;
        int h=files_.open_read(path);
        if (h<0) return Io;
        int64_t r=Io;
        int64_t size=vfs::file_size(h);
        if (size>=0 && size<=MaxBytes && offset<=static_cast<uint64_t>(size) &&
            vfs::seek(h,offset,vfs::SEEK_SET)==vfs::VFS_OK)
            r=files_.read(h,data,n);
        if (!files_.close(h)) return Io;
        return r;
    }
    bool replace(const char* path,const uint8_t* data,uint32_t n) {
        return replacement_.replace(path,data,n);
    }
};
} }
