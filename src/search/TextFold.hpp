#pragma once

// THE SEARCH'S TEXT FOLD (X18), one copy: AppSearch's strict match and the
// search tags (SearchPrefsModel.hpp) compare text through it. Pure, so the
// host tests build it alone.

#include <cctype>
#include <string>
#include <string_view>

namespace Hyprdrive::TextFold {
    // X18: what the host's strictMatch() gets from
    // `normalize('NFD').replace(/[̀-ͯ]/g, '').toLowerCase()` --
    // the accented Latin letters lose their marks, everything else is left
    // alone. Only the codepoints with a canonical decomposition are folded,
    // so AE/O-slash/L-stroke keep their identity here exactly as they do on
    // the host. ' ' marks "no fold".
    //
    // ponytail: outside the two-byte Latin range nothing is folded OR
    // lowercased, so a Cyrillic query must be typed in the title's own case.
    // Needs a case map, not a bigger fold table, and only if it ever bites.
    inline constexpr std::string_view FOLD_LATIN1 = "aaaaaa c"
                                             "eeeeiiii"
                                             " nooooo "
                                             " uuuuy  "
                                             "aaaaaa c"
                                             "eeeeiiii"
                                             " nooooo "
                                             " uuuuy y"; // U+00C0..U+00FF

    inline constexpr std::string_view FOLD_LATINA = "aaaaaacc"
                                             "ccccccdd"
                                             "  eeeeee"
                                             "eeeegggg"
                                             "gggghh  "
                                             "iiiiiiii"
                                             "i   jjkk"
                                             " llllll "
                                             "   nnnnn"
                                             "n   oooo"
                                             "oo  rrrr"
                                             "rrssssss"
                                             "sstttt  "
                                             "uuuuuuuu"
                                             "uuuuwwyy"
                                             "yzzzzzz "; // U+0100..U+017F

    inline std::string fold(const std::string& s) {
        std::string out;
        out.reserve(s.size());

        for (size_t i = 0; i < s.size();) {
            const auto C = static_cast<unsigned char>(s[i]);

            if (C < 0x80) {
                out += static_cast<char>(std::tolower(C));
                ++i;
                continue;
            }

            // Only the two-byte range can hold a foldable letter; anything
            // longer is copied through a byte at a time.
            if ((C & 0xE0) == 0xC0 && i + 1 < s.size()) {
                const auto CP = ((C & 0x1Fu) << 6) | (static_cast<unsigned char>(s[i + 1]) & 0x3Fu);
                if (CP >= 0xC0 && CP <= 0x17F) {
                    const char F = CP <= 0xFF ? FOLD_LATIN1[CP - 0xC0] : FOLD_LATINA[CP - 0x100];
                    if (F != ' ') {
                        out += F;
                        i += 2;
                        continue;
                    }

                    // No decomposition, so it stays itself -- but the host
                    // still lowercases it, and there are only eight of these
                    // outside Latin-1's own +0x20 run.
                    unsigned LOWER = CP;
                    switch (CP) {
                        case 0x110:
                        case 0x126:
                        case 0x132:
                        case 0x13F:
                        case 0x141:
                        case 0x14A:
                        case 0x152:
                        case 0x166: LOWER = CP + 1; break;
                        default:
                            if (CP >= 0xC0 && CP <= 0xDE && CP != 0xD7)
                                LOWER = CP + 0x20;
                            break;
                    }

                    out += static_cast<char>(0xC0 | (LOWER >> 6));
                    out += static_cast<char>(0x80 | (LOWER & 0x3F));
                    i += 2;
                    continue;
                }
            }

            out += s[i];
            ++i;
        }

        return out;
    }

}
