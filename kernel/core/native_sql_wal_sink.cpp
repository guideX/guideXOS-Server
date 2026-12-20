#if defined(GX_NATIVE_SQL_WAL_BOUNDARY)
#include "kernel/native_sql_wal_sink.h"
#include "database_format.h"
#include "database_endian.h"
#include "portable/gx_array.h"
#include "portable/gx_wal_record.h"
#include "portable/gx_wal_page_image.h"
#include "portable/gx_wal_scan.h"

namespace kernel {
namespace {
const uint64_t kWalHeaderBytes = 64;
const uint64_t kWalLimit = 64ull * 1024 * 1024;
const uint32_t kPayloadLimit = gxos::db::kMaxPageSize + 64;
// SQL3 limits match the transaction and recovery contracts.
const uint32_t kMaxTransactionPages = 4096;
}

namespace {
struct NativeWalReadContext {
    GxDbFileHandle handle;
    GxDbFileStatus status;
};

bool readNativeWal(void* opaque, uint64_t offset, uint8_t* buffer, size_t length) {
    NativeWalReadContext& context = *static_cast<NativeWalReadContext*>(opaque);
    context.status = gx_db_file_read_at(context.handle, offset, buffer, length);
    return context.status == GX_DB_FILE_OK;
}
} // namespace

NativeSqlWalScanResult scanNativeSqlWalRecords(
    GxDbFileHandle handle, const GxAllocator& allocator,
    GxWalRecordVisitor visitor, void* visitorContext) {
    NativeSqlWalScanResult result = {};
    result.scan.status = GxWalScanStatus_InvalidArgument;
    result.scan.errorOffset = kWalHeaderBytes;
    uint64_t size = 0;
    result.fileStatus = gx_db_file_get_size(handle, &size);
    if (result.fileStatus != GX_DB_FILE_OK) {
        result.scan.status = GxWalScanStatus_IoError;
        return result;
    }
    NativeWalReadContext context = {handle, GX_DB_FILE_OK};
    gxWalScanRecords(kWalHeaderBytes, size, kWalLimit, kPayloadLimit,
                     readNativeWal, &context, &allocator, visitor, visitorContext,
                     &result.scan);
    result.fileStatus = context.status;
    return result;
}

NativeSqlWalSink::NativeSqlWalSink()
    : _handle(GX_DB_FILE_INVALID_HANDLE), _offset(0), _transaction(0),
      _pageSize(0), _pages(0), _allocator(), _state(State::Detached) {}

NativeSqlWalSink::Result NativeSqlWalSink::result(
    Status status, GxDbFileStatus file, GxStatus encode) const {
    return {status, file, encode};
}

NativeSqlWalSink::Result NativeSqlWalSink::attach(
    GxDbFileHandle handle, uint64_t offset, uint32_t pageSize,
    const GxAllocator& allocator) {
    if (_state != State::Detached) return result(Status::InvalidState);
    if (handle == GX_DB_FILE_INVALID_HANDLE || offset < kWalHeaderBytes ||
        offset > kWalLimit || !gxos::db::isSupportedPageSize(pageSize) ||
        !allocator.allocate || !allocator.deallocate) return result(Status::InvalidArgument);
    uint64_t size = 0;
    const GxDbFileStatus io = gx_db_file_get_size(handle, &size);
    if (io != GX_DB_FILE_OK) return result(Status::Io, io);
    if (size != offset) return result(Status::InvalidArgument);
    _handle = handle;
    _offset = offset;
    _pageSize = pageSize;
    _allocator = allocator;
    _state = State::Ready;
    return result(Status::Ok);
}

NativeSqlWalSink::Result NativeSqlWalSink::writeRecord(GxArray& record) {
    const size_t bytes = gxArraySize(&record);
    if (_offset > kWalLimit || bytes > kWalLimit - _offset) return result(Status::Limit);
    const GxDbFileStatus io = gx_db_file_write_at(_handle, _offset, record.data, bytes);
    if (io != GX_DB_FILE_OK) {
        _state = State::Failed;
        return result(Status::Io, io);
    }
    _offset += bytes;
    return result(Status::Ok);
}

NativeSqlWalSink::Result NativeSqlWalSink::record(
    uint8_t type, const uint8_t* payload, uint32_t length) {
    GxArray bytes = {};
    GxStatus encoded = gxArrayInit(&bytes, &_allocator, 1,
                                  GX_WAL_RECORD_PREFIX_SIZE + static_cast<size_t>(length));
    if (encoded == GxStatus::Ok)
        encoded = gxWalRecordEncode(&bytes, type, _transaction, payload, length, kPayloadLimit);
    Result r = encoded == GxStatus::Ok ? writeRecord(bytes)
                                      : result(Status::Encode, GX_DB_FILE_OK, encoded);
    gxArrayDestroy(&bytes);
    return r;
}

NativeSqlWalSink::Result NativeSqlWalSink::begin(uint64_t transactionId) {
    if (_state != State::Ready) return result(Status::InvalidState);
    if (!transactionId) return result(Status::InvalidArgument);
    _transaction = transactionId;
    _pages = 0;
    Result r = record(GX_WAL_SCAN_RECORD_BEGIN, nullptr, 0);
    if (r.ok()) _state = State::Writing;
    return r;
}

NativeSqlWalSink::Result NativeSqlWalSink::page(
    uint64_t pageId, const uint8_t* image, size_t length) {
    if (_state != State::Writing) return result(Status::InvalidState);
    if (_pages >= kMaxTransactionPages) return result(Status::Limit);
    GxArray bytes = {};
    GxStatus encoded = gxArrayInit(&bytes, &_allocator, 1,
        GX_WAL_RECORD_PREFIX_SIZE + GX_WAL_PAGE_IMAGE_HEADER_SIZE + static_cast<size_t>(_pageSize));
    if (encoded == GxStatus::Ok)
        encoded = gxWalPageImageRecordEncodeImage(&bytes, _transaction, pageId,
                                                  image, length, _pageSize, kPayloadLimit);
    Result r = encoded == GxStatus::Ok ? writeRecord(bytes)
                                      : result(Status::Encode, GX_DB_FILE_OK, encoded);
    gxArrayDestroy(&bytes);
    if (r.ok()) ++_pages;
    return r;
}

NativeSqlWalSink::Result NativeSqlWalSink::header(const uint8_t* image, size_t length) {
    if (_state != State::Writing) return result(Status::InvalidState);
    if (!image || length != gxos::db::kHeaderSize) return result(Status::InvalidArgument);
    Result r = record(GX_WAL_SCAN_RECORD_DB_HEADER, image, static_cast<uint32_t>(length));
    if (r.ok()) _state = State::HeaderWritten;
    return r;
}

NativeSqlWalSink::Result NativeSqlWalSink::commit() {
    if (_state != State::Writing && _state != State::HeaderWritten)
        return result(Status::InvalidState);
    Result r = record(GX_WAL_SCAN_RECORD_COMMIT, nullptr, 0);
    if (r.ok()) _state = State::Committed;
    return r;
}

NativeSqlWalSink::Result NativeSqlWalSink::sync() {
    if (_state != State::Committed) return result(Status::InvalidState);
    const GxDbFileStatus io = gx_db_file_flush(_handle);
    if (io != GX_DB_FILE_OK) {
        _state = State::Failed;
        return result(Status::Io, io);
    }
    _transaction = 0;
    _state = State::Ready;
    return result(Status::Ok);
}

void NativeSqlWalSink::detach() {
    _handle = GX_DB_FILE_INVALID_HANDLE;
    _offset = _transaction = 0;
    _pageSize = _pages = 0;
    _allocator = {};
    _state = State::Detached;
}
} // namespace kernel
#endif
