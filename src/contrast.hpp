#pragma once

#include <QColor>
#include <QString>

// Keeps text readable whose colors are too close to each other.
namespace contrast {

// The contrast ratio of the WCAG, 1 (same color) to 21 (black on white).
[[nodiscard]] double ratio(const QColor& a, const QColor& b);

// `text` if it stands out from `background` by at least `minimum`, else the closest shade towards black
// or white that does. It moves away from the background's brightness, or to the other side if there is
// not enough room. Ratios above 4.5 cannot be reached on every background; the best one is used then.
[[nodiscard]] QColor readable(const QColor& text, const QColor& background, double minimum);

// Whether a cell's text is a part of a picture (box drawing, blocks, Powerline shapes). These join with
// the backgrounds next to them, so their colors have to stay.
[[nodiscard]] bool isGraphic(const QString& text);

} // namespace contrast
