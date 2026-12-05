#pragma once

namespace guideXOS { struct BootInfo; }

namespace kernel {
namespace memory {

// CPU7D1 opt-in diagnostic (PAGE_EDITOR_DIAGNOSTIC=1, AMD64 only). Exercises
// the transactional kernel page editor on a page the diagnostic owns, reports
// the stack-block alias inventory, and restores every leaf it touched. The
// stock kernel neither compiles nor calls it.
bool run_page_editor_diagnostic(const guideXOS::BootInfo* bootInfo);

} // namespace memory
} // namespace kernel
