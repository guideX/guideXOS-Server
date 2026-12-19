#pragma once

// Hosted SQL facade adapter. The SQL header currently requires the C++
// standard library; this adapter is not linked into the freestanding kernel.
// The underlying file bridge remains the production Server implementation.
#include "kernel/native_database_file.h"
#include "database_native_io.h"

namespace kernel {
namespace native_sql_file_adapter {

using gxos::db::NativeDatabaseFileApi;
using gxos::db::NativeFileHandle;
using gxos::db::NativeFileStatus;

#define GX_CHECK_FILE_STATUS(name, native) \
    static_assert(static_cast<int32_t>(NativeFileStatus::name) == native, \
                  "SQL and Server file status differ")
GX_CHECK_FILE_STATUS(Ok, GX_DB_FILE_OK);
GX_CHECK_FILE_STATUS(NotFound, GX_DB_FILE_NOT_FOUND);
GX_CHECK_FILE_STATUS(AlreadyExists, GX_DB_FILE_ALREADY_EXISTS);
GX_CHECK_FILE_STATUS(InvalidArgument, GX_DB_FILE_INVALID_ARGUMENT);
GX_CHECK_FILE_STATUS(InvalidName, GX_DB_FILE_INVALID_NAME);
GX_CHECK_FILE_STATUS(StaleHandle, GX_DB_FILE_STALE_HANDLE);
GX_CHECK_FILE_STATUS(IsDirectory, GX_DB_FILE_IS_DIRECTORY);
GX_CHECK_FILE_STATUS(ReadOnly, GX_DB_FILE_READ_ONLY);
GX_CHECK_FILE_STATUS(NoSpace, GX_DB_FILE_NO_SPACE);
GX_CHECK_FILE_STATUS(NotSupported, GX_DB_FILE_NOT_SUPPORTED);
GX_CHECK_FILE_STATUS(ResourceLimit, GX_DB_FILE_RESOURCE_LIMIT);
GX_CHECK_FILE_STATUS(Busy, GX_DB_FILE_BUSY);
GX_CHECK_FILE_STATUS(Corrupt, GX_DB_FILE_CORRUPT);
GX_CHECK_FILE_STATUS(ShortRead, GX_DB_FILE_SHORT_READ);
GX_CHECK_FILE_STATUS(ShortWrite, GX_DB_FILE_SHORT_WRITE);
GX_CHECK_FILE_STATUS(IoTimeout, GX_DB_FILE_IO_TIMEOUT);
GX_CHECK_FILE_STATUS(Io, GX_DB_FILE_IO);
#undef GX_CHECK_FILE_STATUS

static_assert(static_cast<int32_t>(gxos::db::NativeFileOpenMode::ReadOnly) ==
              GX_DB_OPEN_READ_ONLY, "open mode mismatch");
static_assert(static_cast<int32_t>(gxos::db::NativeFileOpenMode::ReadWrite) ==
              GX_DB_OPEN_READ_WRITE, "open mode mismatch");
static_assert(static_cast<int32_t>(gxos::db::NativeFileOpenMode::Create) ==
              GX_DB_OPEN_CREATE, "open mode mismatch");
static_assert(gxos::db::kInvalidNativeFileHandle == GX_DB_FILE_INVALID_HANDLE,
              "invalid handle mismatch");

inline int32_t open(const char* path, int32_t mode, uint8_t truncate,
                    NativeFileHandle* handle) {
    if (!handle) return GX_DB_FILE_INVALID_ARGUMENT;
    *handle = GX_DB_FILE_INVALID_HANDLE;
    if (mode < GX_DB_OPEN_READ_ONLY || mode > GX_DB_OPEN_CREATE ||
        truncate > 1 || (truncate && mode != GX_DB_OPEN_CREATE)) {
        return GX_DB_FILE_INVALID_ARGUMENT;
    }
    return gx_db_file_open(path, static_cast<GxDbFileOpenMode>(mode), truncate, handle);
}

inline int32_t size(NativeFileHandle h, uint64_t* out) { return gx_db_file_get_size(h, out); }
inline int32_t read(NativeFileHandle h, uint64_t o, void* b, size_t n) {
    return gx_db_file_read_at(h, o, b, n);
}
inline int32_t write(NativeFileHandle h, uint64_t o, const void* b, size_t n) {
    return gx_db_file_write_at(h, o, b, n);
}
inline int32_t resize(NativeFileHandle h, uint64_t n) { return gx_db_file_truncate_to(h, n); }
inline int32_t sync(NativeFileHandle h) { return gx_db_file_flush(h); }
inline int32_t close(NativeFileHandle h) { return gx_db_file_close(h); }
inline int32_t exists(const char* p, uint8_t* out) { return gx_db_file_exists(p, out); }
inline int32_t remove(const char* p) { return gx_db_file_remove(p); }

// The SQL filesystem copies this table. No provider or handle is owned by it.
inline NativeDatabaseFileApi fileApi() {
    return {open, size, read, write, resize, sync, close, exists, remove};
}

} // namespace native_sql_file_adapter
} // namespace kernel
