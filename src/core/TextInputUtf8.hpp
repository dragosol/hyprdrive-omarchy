#pragma once

#include <string>

namespace Hyprdrive::TextInput {
    // The text is UTF-8, so Backspace removes a CODEPOINT: pop_back() would
    // leave a severed lead byte.
    inline void popCodepoint(std::string& s) {
        size_t n = s.size();
        while (n > 0 && (static_cast<unsigned char>(s[n - 1]) & 0xC0) == 0x80)
            --n;
        s.resize(n > 0 ? n - 1 : 0);
    }

    // An input method's delete_surrounding_text: `bytes` before the end, widened
    // to whole codepoints so the rest stays valid UTF-8.
    inline void eraseBytesBefore(std::string& s, size_t bytes) {
        size_t n = bytes >= s.size() ? 0 : s.size() - bytes;
        while (n > 0 && (static_cast<unsigned char>(s[n]) & 0xC0) == 0x80)
            --n;
        s.resize(n);
    }

    inline size_t codepointCount(const std::string& s) {
        size_t n = 0;
        for (const unsigned char C : s)
            n += (C & 0xC0) != 0x80;
        return n;
    }
}
