#pragma once

namespace kernel { namespace protected_appmanager_launch_policy {

static const char kProtectedNotepadEntry[] = "Protected Notepad (QA)";
static const char kProtectedNotepadIdentity[] = "com.guidexos.notepad";

inline bool exact_text(const char* actual, const char* expected) {
    if (!actual || !expected) return false;
    while (*actual && *expected && *actual == *expected) {
        ++actual;
        ++expected;
    }
    return *actual == '\0' && *expected == '\0';
}

inline bool authorize_notepad_entry(const char* entry, const char* identity) {
    return exact_text(entry, kProtectedNotepadEntry) &&
           exact_text(identity, kProtectedNotepadIdentity);
}

} }
