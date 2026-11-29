// Bounded C ABI adapter from the recovered REXX loader to Mainline VFS.

#include "kernel/vfs.h"
#include "kernel/shell.h"

#include "../../rexx_os_io.h"

extern "C" int32_t guidexos_rexx_vfs_open(const char* path,
                                            uint8_t* out_handle) {
    if (path == nullptr || out_handle == nullptr) return -2;
    *out_handle = 0xFFu;

    // The shell resolver and the VFS share this bound. Keep the C bridge
    // defensive because the interpreter entry point is also link-visible.
    size_t path_length = 0u;
    while (path_length < kernel::vfs::VFS_MAX_PATH && path[path_length] != '\0')
        ++path_length;
    if (path_length == 0u || path_length >= kernel::vfs::VFS_MAX_PATH)
        return -2;

    char resolved_path[kernel::vfs::VFS_MAX_PATH];
    if (!kernel::shell::resolve_rexx_script_path(
            path, resolved_path, sizeof(resolved_path))) {
        return -2;
    }

    const uint8_t handle = kernel::vfs::open(resolved_path,
                                              kernel::vfs::OPEN_READ);
    if (handle == 0xFFu) {
        const kernel::vfs::Status status = kernel::vfs::last_open_status();
        return status == kernel::vfs::VFS_ERR_NOT_FOUND ? -1 : -2;
    }

    *out_handle = handle;
    return 0;
}

extern "C" int64_t guidexos_rexx_vfs_size(uint8_t handle) {
    return kernel::vfs::file_size(handle);
}

extern "C" int32_t guidexos_rexx_vfs_read(uint8_t handle,
                                            void* buffer,
                                            uint32_t requested) {
    if ((buffer == nullptr && requested != 0u) || requested == 0u) return -1;
    const int32_t count = kernel::vfs::read(handle, buffer, requested);
    if (count < 0 || static_cast<uint32_t>(count) > requested) return -1;
    return count;
}

extern "C" int32_t guidexos_rexx_vfs_close(uint8_t handle) {
    return kernel::vfs::close(handle) == kernel::vfs::VFS_OK ? 0 : -1;
}
