#pragma once

#include <QColor>
#include <QFont>
#include <QList>
#include <QPointF>
#include <QRect>
#include <array>
#include <cstdint>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

class QPainter;

// Collects what the cells of a frame show and draws it with few calls: with OpenGL every call is slow,
// however little it draws.
namespace cellpainter {

// Plain rectangles in device pixels. Overlapping ones are drawn in the order they came.
class Rects {
public:
	void add(const QRect& rect, const QColor& color);
	// `scale` is device pixels per painter unit.
	void flush(QPainter* p, qreal scale);

private:
	struct Item {
		QRect rect;
		QRgb color = 0;
	};
	std::vector<Item> mItems; // kept to save allocations
};

// Text of single characters that the font itself has, each in its own cell.
class Glyphs {
public:
	enum Style : uint8_t { Regular = 0, Bold = 1, Italic = 2, BoldItalic = 3 };

	void setFont(const QFont& font);
	[[nodiscard]] const QFont& font(Style style) const { return this->mFonts.at(style); }
	// False if the character needs more than this: another font, shaping or a colored glyph.
	bool add(char32_t character, Style style, const QColor& color, const QPointF& position);
	// Whether add() takes the character.
	[[nodiscard]] bool has(char32_t character, Style style) { return this->glyphOf(character, style) != 0; }
	// Neighboring cells, `step` apart, in the shapes the font has for them together (ligatures). Only for
	// characters that has() knows.
	void addJoined(std::u32string_view text, Style style, const QColor& color, const QPointF& position, qreal step);
	// `origin` is added to all positions.
	void flush(QPainter* p, const QPointF& origin);

private:
	struct Batch {
		QList<quint32> glyphs;
		QList<QPointF> positions;
		QRgb color = 0;
		Style style = Regular;
	};
	struct Joined {
		uint32_t glyph = 0;
		int cell = 0;
		QPointF offset; // from where the cell starts
	};
	struct Hash {
		using is_transparent = void;
		size_t operator()(std::u32string_view text) const { return std::hash<std::u32string_view>()(text); }
	};
	uint32_t glyphOf(char32_t character, Style style);
	[[nodiscard]] std::vector<Joined> join(std::u32string_view text, Style style);
	void put(uint32_t glyph, Style style, const QColor& color, const QPointF& position);

	std::array<QFont, 4> mFonts;
	// Glyph numbers by character, 0 if the font has none. No QRawFont is kept: those belong to a thread.
	std::array<std::unordered_map<char32_t, uint32_t>, 4> mKnown;
	// What joining words gave, empty if nothing changes.
	std::array<std::unordered_map<std::u32string, std::vector<Joined>, Hash, std::equal_to<>>, 4> mWords;
	size_t mWordsSize = 0; // characters in mWords
	std::unordered_map<uint64_t, Batch> mBatches; // by color and style, kept to save allocations
	uint64_t mLastKey = 0;
	Batch* mLast = nullptr; // neighbors mostly look the same
};

} // namespace cellpainter
