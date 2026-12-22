#include "../kernel/core/include/kernel/protected_notepad_model.h"
#include <assert.h>
#include <string.h>

using kernel::protected_notepad::Document;

int main() {
    Document first, second;
    assert(first.insert("abc\ndef", 7));
    assert(first.modified() && second.size() == 0);
    first.move(2);
    first.vertical(true);
    assert(first.cursor() == 6);
    first.left(true);
    first.erase(false);
    assert(first.size() == 6 && memcmp(first.data(), "abc\ndf", 6) == 0);
    first.move(0);
    first.erase(true);
    assert(first.size() == 6);
    first.move(first.size());
    first.erase(true);
    assert(first.size() == 5);
    first.mark_saved();
    assert(!first.modified());
    assert(!first.load("bad\r", 4));
    assert(first.size() == 5 && !first.modified());
    char full[Document::capacity];
    memset(full, 'x', sizeof full);
    assert(second.load(full, sizeof full));
    assert(!second.insert("y", 1));
    second.move(0);
    second.move(second.size(), true);
    assert(second.insert("z", 1));
    assert(second.size() == 1 && second.data()[0] == 'z');
    assert(!second.load(nullptr, 1));
    assert(!second.insert("\x80", 1));
    second.reset();
    assert(second.size() == 0 && !second.modified());
}
