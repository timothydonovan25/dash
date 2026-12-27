// Fonts made by tools/fonts/make_fonts.py. All y values count from the top of a capital letter.
#pragma once
#include <cstdint>

namespace dash {
struct Glyph {
    uint32_t offset;          // into Font::data: columns of ceil(h / 2) bytes, low nibble = upper pixel
    uint8_t w, h;
    int8_t dx;
    int16_t dy;
    uint8_t advance;
};
struct Font {
    const uint8_t* data;
    const Glyph* glyphs;
    uint8_t first, last;
    uint8_t cap;              // height of capitals and digits
    int8_t top;               // highest ink, <= 0
    uint8_t bottom;           // lowest ink, >= cap
    const Glyph* find(char c) const {
        const uint8_t u = uint8_t(c);
        return u < first || u > last ? nullptr : &glyphs[u - first];
    }
};
inline constexpr int FONT_OVERHANG = 3;   // ink may leave its advance width by this much
#define DEG "\x7f"

extern const Font FONT_HUGE;  // 160 px: digits and '-'
extern const Font FONT_BIG;   // 58 px: digits and "+-.:N"
extern const Font FONT_MID;   // 25 px: ASCII and DEG
extern const Font FONT_SMALL; // 13 px: ASCII and DEG
int text_width(const Font& f, const char* s);
}  // namespace dash
