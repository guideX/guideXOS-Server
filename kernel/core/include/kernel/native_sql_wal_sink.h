#ifndef KERNEL_NATIVE_SQL_WAL_SINK_H
#define KERNEL_NATIVE_SQL_WAL_SINK_H

#include "kernel/native_database_file.h"
#include "portable/gx_allocator.h"
#include "portable/gx_wal_scan.h"

struct GxArray;

namespace kernel {

// Scan only the record stream of a caller-validated SQL3 WAL header.
// The caller owns the handle, allocator and visitor context and must serialize
// all handle access. Visitor payloads are borrowed until the callback returns.
// This does not validate transaction semantics or apply recovered pages.
struct NativeSqlWalScanResult {
    GxWalScanResult scan;
    GxDbFileStatus fileStatus;
};

NativeSqlWalScanResult scanNativeSqlWalRecords(
    GxDbFileHandle handle, const GxAllocator& allocator,
    GxWalRecordVisitor visitor, void* visitorContext);

// Append-only transport for SQL3 records. The SQL engine owns the WAL header,
// recovery, checkpointing and publication of database pages. The caller must
// validate the header and recover the log before attaching. The handle and
// allocator context are borrowed and must remain live until detach. Calls and
// all other access to the handle must be serialized by the caller.
class NativeSqlWalSink {
public:
    enum class Status { Ok, InvalidArgument, InvalidState, Limit, Encode, Io };
    struct Result {
        Status status;
        GxDbFileStatus fileStatus;
        GxStatus encodeStatus;
        bool ok() const { return status == Status::Ok; }
    };

    NativeSqlWalSink();
    NativeSqlWalSink(const NativeSqlWalSink&) = delete;
    NativeSqlWalSink& operator=(const NativeSqlWalSink&) = delete;

    // offset must equal the current file size. No file is opened or closed.
    Result attach(GxDbFileHandle handle, uint64_t offset, uint32_t pageSize,
                  const GxAllocator& allocator);
    Result begin(uint64_t transactionId);
    Result page(uint64_t pageId, const uint8_t* image, size_t length);
    Result header(const uint8_t* image, size_t length);
    Result commit();
    // Only a successful sync permits the engine to publish staged pages.
    Result sync();
    // A failed write or sync requires recovery before another attachment.
    bool needsRecovery() const { return _state == State::Failed; }
    void detach();

private:
    enum class State { Detached, Ready, Writing, HeaderWritten, Committed, Failed };
    Result record(uint8_t type, const uint8_t* payload, uint32_t length);
    Result writeRecord(GxArray& record);
    Result result(Status status, GxDbFileStatus file = GX_DB_FILE_OK,
                  GxStatus encode = GxStatus::Ok) const;
    GxDbFileHandle _handle;
    uint64_t _offset;
    uint64_t _transaction;
    uint32_t _pageSize;
    uint32_t _pages;
    GxAllocator _allocator;
    State _state;
};

} // namespace kernel
#endif
