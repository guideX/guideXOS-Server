#include "../kernel/core/include/kernel/protected_appmanager_launch_policy.h"
#include <cassert>
#include <cstdio>

using namespace kernel::protected_appmanager_launch_policy;

int main() {
    assert(authorize_notepad_entry(kProtectedNotepadEntry, kProtectedNotepadIdentity));
    assert(!authorize_notepad_entry("Notepad", kProtectedNotepadIdentity));
    assert(!authorize_notepad_entry("Protected Notepad (QA)", "com.guidexos.notepad "));
    assert(!authorize_notepad_entry("Protected Notepad (QA)", "com.guidexos.other"));
    assert(!authorize_notepad_entry(nullptr, kProtectedNotepadIdentity));
    assert(!authorize_notepad_entry(kProtectedNotepadEntry, nullptr));
    std::puts("S22R54 AppManager protected Notepad identity contract PASS");
}
