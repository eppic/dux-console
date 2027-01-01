#pragma once

#include "cellpainter.hpp"

#include <QColor>
#include <QRect>

// Lines, blocks and Braille patterns drawn to fill their cell exactly, so that they join without gaps
// in every font and at every scale.
namespace boxdrawing {

// U+2500-259F (box drawing, block elements) and U+2800-28FF (Braille).
[[nodiscard]] constexpr bool covers(char32_t c) {
	return (c >= 0x2500 && c <= 0x259f) || (c >= 0x2800 && c <= 0x28ff);
}

// Adds what a character consists of to `rects`. The cell is in device pixels.
void draw(char32_t c, const QRect& cell, const QColor& color, cellpainter::Rects& rects);

} // namespace boxdrawing
