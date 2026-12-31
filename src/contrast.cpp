#include "contrast.hpp"

#include <algorithm>
#include <array>
#include <cmath>

namespace {

double luminance(const QColor& c) {
	static const auto linear = [] {
		std::array<double, 256> table {};
		for (size_t i = 0; i < table.size(); i++) {
			const double v = static_cast<double>(i) / 255;
			table[i] = v <= 0.04045 ? v / 12.92 : std::pow((v + 0.055) / 1.055, 2.4);
		}
		return table;
	}();
	const auto at = [](int v) { return linear[static_cast<size_t>(v)]; };
	return 0.2126 * at(c.red()) + 0.7152 * at(c.green()) + 0.0722 * at(c.blue());
}

double ratioOf(double a, double b) {
	return (std::max(a, b) + 0.05) / (std::min(a, b) + 0.05);
}

} // namespace

namespace contrast {

double ratio(const QColor& a, const QColor& b) {
	return ratioOf(luminance(a), luminance(b));
}

QColor readable(const QColor& text, const QColor& background, double minimum) {
	const double from = luminance(text);
	const double behind = luminance(background);
	if (ratioOf(from, behind) >= minimum) return text;

	const double toBlack = ratioOf(0, behind);
	const double toWhite = ratioOf(1, behind);
	bool white = from == behind ? toWhite > toBlack : from > behind;
	if ((white ? toWhite : toBlack) < minimum) white = toWhite > toBlack;
	const int end = white ? 255 : 0;

	// The smallest step, in 1/256 of the way to black or white.
	const auto shade = [&text, end](int step) {
		const auto channel = [step, end](int v) { return v + (end - v) * step / 256; };
		return QColor(channel(text.red()), channel(text.green()), channel(text.blue()));
	};
	int low = 0;
	int high = 256;
	while (high - low > 1) {
		const int middle = (low + high) / 2;
		const double reached = luminance(shade(middle));
		const bool enough = (white ? reached > behind : reached < behind) && ratioOf(reached, behind) >= minimum;
		(enough ? high : low) = middle;
	}
	return shade(high);
}

bool isGraphic(const QString& text) {
	if (text.isEmpty()) return false;
	char32_t c = text[0].unicode();
	if (text[0].isHighSurrogate() && text.size() > 1) c = QChar::surrogateToUcs4(text[0], text[1]);
	return (c >= 0x2500 && c <= 0x259f)       // box drawing, block elements
	    || (c >= 0xe0b0 && c <= 0xe0d7)       // Powerline
	    || (c >= 0x1cc00 && c <= 0x1cebf)     // legacy computing supplement
	    || (c >= 0x1fb00 && c <= 0x1fbff);    // legacy computing
}

} // namespace contrast
