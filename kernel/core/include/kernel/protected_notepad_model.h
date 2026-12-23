#pragma once

#include <stddef.h>
#include <stdint.h>

namespace kernel {
namespace protected_notepad {

// Bounded ASCII text. LF is the only line separator. Each instance owns its text.
class Document {
public:
    static constexpr size_t capacity = 4096;

    size_t size() const { return size_; }
    size_t cursor() const { return cursor_; }
    size_t anchor() const { return anchor_; }
    bool modified() const { return modified_; }
    const char* data() const { return text_; }
    void mark_saved() { modified_ = false; }
    void reset() { size_ = cursor_ = anchor_ = 0; modified_ = false; }

    static bool valid_byte(uint8_t c) { return c == '\n' || (c >= 32 && c <= 126); }

    bool load(const char* bytes, size_t length) {
        if (length > capacity || (length && !bytes)) return false;
        for (size_t i = 0; i < length; ++i)
            if (!valid_byte(static_cast<uint8_t>(bytes[i]))) return false;
        for (size_t i = 0; i < length; ++i) text_[i] = bytes[i];
        size_ = length;
        cursor_ = anchor_ = 0;
        modified_ = false;
        return true;
    }

    bool insert(const char* bytes, size_t length) {
        if (length && !bytes) return false;
        const size_t first = cursor_ < anchor_ ? cursor_ : anchor_;
        const size_t last = cursor_ > anchor_ ? cursor_ : anchor_;
        const size_t remaining = size_ - (last - first);
        if (length > capacity - remaining) return false;
        for (size_t i = 0; i < length; ++i)
            if (!valid_byte(static_cast<uint8_t>(bytes[i]))) return false;
        if (!length && first == last) return true;
        // Stage input so callers may insert a slice of this document.
        char staged[capacity];
        for (size_t i = 0; i < length; ++i) staged[i] = bytes[i];
        if (length > last - first) {
            const size_t shift = length - (last - first);
            for (size_t i = size_; i > last; --i) text_[i - 1 + shift] = text_[i - 1];
        } else {
            const size_t shift = (last - first) - length;
            for (size_t i = last; i < size_; ++i) text_[i - shift] = text_[i];
        }
        for (size_t i = 0; i < length; ++i) text_[first + i] = staged[i];
        size_ = remaining + length;
        cursor_ = anchor_ = first + length;
        modified_ = true;
        return true;
    }

    void move(size_t position, bool extend = false) {
        cursor_ = position < size_ ? position : size_;
        if (!extend) anchor_ = cursor_;
    }
    void left(bool extend = false) { move(cursor_ ? cursor_ - 1 : 0, extend); }
    void right(bool extend = false) { move(cursor_ < size_ ? cursor_ + 1 : size_, extend); }
    bool insert_byte(char c) {
        if (!valid_byte(static_cast<uint8_t>(c))) return false;
        size_t first=cursor_<anchor_?cursor_:anchor_;
        size_t last=cursor_>anchor_?cursor_:anchor_;
        if (first==last && size_==capacity) return false;
        if (first==last) {
            for (size_t i=size_;i>first;--i) text_[i]=text_[i-1];
            ++size_;
        } else {
            for (size_t i=last;i<size_;++i) text_[first+1+i-last]=text_[i];
            size_=size_-(last-first)+1;
        }
        text_[first]=c; cursor_=anchor_=first+1; modified_=true;
        return true;
    }
    void erase(bool backward) {
        size_t first=cursor_<anchor_?cursor_:anchor_;
        size_t last=cursor_>anchor_?cursor_:anchor_;
        if (first==last) {
            if (backward && first) --first;
            else if (!backward && last<size_) ++last;
            else return;
        }
        for (size_t i=last;i<size_;++i) text_[first+i-last]=text_[i];
        size_-=last-first; cursor_=anchor_=first; modified_=true;
    }
    size_t line_start(size_t p) const {
        if (p > size_) p = size_;
        while (p && text_[p - 1] != '\n') --p;
        return p;
    }
    size_t line_end(size_t p) const {
        if (p > size_) p = size_;
        while (p < size_ && text_[p] != '\n') ++p;
        return p;
    }
    void vertical(bool down, bool extend = false) {
        const size_t start = line_start(cursor_);
        const size_t column = cursor_ - start;
        size_t target = start;
        if (down) {
            const size_t end = line_end(cursor_);
            if (end == size_) return;
            target = end + 1;
        } else {
            if (!start) return;
            target = line_start(start - 1);
        }
        const size_t end = line_end(target);
        move(target + (column < end - target ? column : end - target), extend);
    }

private:
    char text_[capacity]{};
    size_t size_ = 0, cursor_ = 0, anchor_ = 0;
    bool modified_ = false;
};

} // namespace protected_notepad
} // namespace kernel
