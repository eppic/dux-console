#include "cellpainter.hpp"

#include <QFontMetricsF>
#include <QGlyphRun>
#include <QImage>
#include <QPaintEngine>
#include <QPainter>
#include <QPixmap>
#include <QRawFont>
#include <QTextLayout>
#include <QTextOption>
#include <algorithm>
#include <cmath>

namespace cellpainter {

// ---- rectangles -------------------------------------------------------------

void Rects::add(const QRect& rect, const QColor& color) {
	if (rect.isEmpty()) return;
	const QRgb rgba = color.rgba();
	if (!this->mItems.empty()) { // lines and bars mostly continue in the next cell
		auto& last = this->mItems.back();
		if (last.color == rgba && last.rect.top() == rect.top() && last.rect.bottom() == rect.bottom() && last.rect.right() + 1 == rect.left()) {
			last.rect.setRight(rect.right());
			return;
		}
	}
	this->mItems.push_back({rect, rgba});
}

void Rects::flush(QPainter* p, qreal scale) {
	if (this->mItems.empty()) return;
	const auto hints = p->renderHints();
	p->setRenderHint(QPainter::Antialiasing, false);
	p->setRenderHint(QPainter::SmoothPixmapTransform, false);

	if (p->paintEngine()->type() != QPaintEngine::OpenGL2) {
		for (const auto& item: this->mItems) {
			p->fillRect(QRectF(item.rect.x() / scale, item.rect.y() / scale, item.rect.width() / scale, item.rect.height() / scale), QColor::fromRgba(item.color));
		}
	} else {
		// All in one call: an image with a pixel per color, of which each rectangle is a stretched part.
		constexpr int Side = 256;
		std::unordered_map<QRgb, int> known;
		std::vector<QRgb> colors;
		std::vector<QPainter::PixmapFragment> fragments;
		fragments.reserve(this->mItems.size());
		const auto draw = [&] {
			const int rows = (static_cast<int>(colors.size()) + Side - 1) / Side;
			QImage image(Side, rows, QImage::Format_ARGB32_Premultiplied);
			image.fill(0);
			for (size_t i = 0; i < colors.size(); i++) {
				const int at = static_cast<int>(i);
				reinterpret_cast<QRgb*>(image.scanLine(at / Side))[at % Side] = qPremultiply(colors[i]);
			}
			const auto pixmap = QPixmap::fromImage(std::move(image));
			p->drawPixmapFragments(fragments.data(), static_cast<int>(fragments.size()), pixmap);
			fragments.clear();
			known.clear();
			colors.clear();
		};
		QRgb lastColor = 0;
		int index = -1;
		for (const auto& item: this->mItems) {
			if (index < 0 || item.color != lastColor) {
				const auto [it, isNew] = known.try_emplace(item.color, static_cast<int>(colors.size()));
				if (isNew) colors.push_back(item.color);
				lastColor = item.color;
				index = it->second;
			}
			constexpr qreal Part = 0.5; // the middle of the pixel, far from the neighbors
			const QRectF source(index % Side + 0.25, index / Side + 0.25, Part, Part);
			const QPointF center((item.rect.x() + item.rect.width() / 2.0) / scale, (item.rect.y() + item.rect.height() / 2.0) / scale);
			fragments.push_back(QPainter::PixmapFragment::create(center, source, item.rect.width() / scale / Part, item.rect.height() / scale / Part));
			if (colors.size() == static_cast<size_t>(Side) * Side) {
				draw();
				index = -1;
			}
		}
		if (!fragments.empty()) draw();
	}

	p->setRenderHints(hints, true);
	this->mItems.clear();
}

// ---- text -------------------------------------------------------------------

namespace {

// Whether Qt draws this character as the plain glyph of the main font, if that has one. The others go
// through its text layout, which picks fonts for scripts and emojis and joins letters.
bool isPlain(char32_t c) {
	if (c < 0x20 || (c >= 0x7f && c < 0xa0) || c == 0xad) return false;
	if (c < 0x300) return true; // Latin
	switch (QChar::category(c)) {
	case QChar::Mark_NonSpacing:
	case QChar::Mark_SpacingCombining:
	case QChar::Mark_Enclosing:
	case QChar::Other_Format:
	case QChar::Other_Surrogate:
	case QChar::Other_NotAssigned: return false;
	default: break;
	}
	if (c < 0x530) return true;                     // Greek, Cyrillic
	if (c >= 0x1e00 && c < 0x2000) return true;     // more Latin and Greek
	if (c >= 0x2010 && c < 0x2300) return true;     // punctuation, currency, arrows, math
	if (c >= 0x2500 && c < 0x25fb) return true;     // boxes, blocks, shapes
	if (c >= 0x2800 && c < 0x2900) return true;     // Braille
	return (c >= 0xe000 && c < 0xf900) || c >= 0xf0000; // symbols of Nerd Fonts
}

} // namespace

void Glyphs::setFont(const QFont& font) {
	for (const auto style: {Regular, Bold, Italic, BoldItalic}) {
		auto& variant = this->mFonts.at(style);
		variant = font;
		if (style & Bold) variant.setBold(true);
		if (style & Italic) variant.setItalic(true);
		this->mKnown.at(style).clear();
		this->mWords.at(style).clear();
	}
	this->mWordsSize = 0;
}

uint32_t Glyphs::glyphOf(char32_t character, Style style) {
	auto& known = this->mKnown.at(style);
	const auto it = known.find(character);
	if (it != known.end()) return it->second;
	uint32_t glyph = 0;
	if (isPlain(character)) {
		const auto glyphs = QRawFont::fromFont(this->mFonts.at(style)).glyphIndexesForString(QString::fromUcs4(&character, 1));
		if (glyphs.size() == 1) glyph = glyphs[0];
	}
	known.emplace(character, glyph);
	return glyph;
}

bool Glyphs::add(char32_t character, Style style, const QColor& color, const QPointF& position) {
	const auto glyph = this->glyphOf(character, style);
	if (glyph == 0) return false;
	this->put(glyph, style, color, position);
	return true;
}

void Glyphs::put(uint32_t glyph, Style style, const QColor& color, const QPointF& position) {
	const uint64_t key = static_cast<uint64_t>(color.rgba()) << 2 | style;
	if (!this->mLast || key != this->mLastKey) {
		this->mLast = &this->mBatches[key];
		this->mLast->color = color.rgba();
		this->mLast->style = style;
		this->mLastKey = key;
	}
	this->mLast->glyphs.push_back(glyph);
	this->mLast->positions.push_back(position);
}

void Glyphs::addJoined(std::u32string_view text, Style style, const QColor& color, const QPointF& position, qreal step) {
	auto& words = this->mWords.at(style);
	auto it = words.find(text);
	if (it == words.end()) {
		constexpr size_t Most = 200000; // many screens full
		if (this->mWordsSize + text.size() > Most) {
			for (auto& all: this->mWords) all.clear();
			this->mWordsSize = 0;
		}
		this->mWordsSize += text.size();
		it = words.emplace(std::u32string(text), this->join(text, style)).first;
	}
	if (it->second.empty()) {
		for (size_t i = 0; i < text.size(); i++) this->add(text[i], style, color, position + QPointF(static_cast<qreal>(i) * step, 0));
		return;
	}
	for (const auto& part: it->second) this->put(part.glyph, style, color, position + QPointF(part.cell * step, 0) + part.offset);
}

std::vector<Glyphs::Joined> Glyphs::join(std::u32string_view text, Style style) {
	const auto& font = this->mFonts.at(style);
	const auto string = QString::fromUcs4(text.data(), static_cast<qsizetype>(text.size()));
	std::vector<int> cells; // by UTF-16 unit
	cells.reserve(static_cast<size_t>(string.size()));
	for (size_t i = 0; i < text.size(); i++) cells.insert(cells.end(), QChar::requiresSurrogates(text[i]) ? 2 : 1, static_cast<int>(i));

	QTextLayout layout(string, font);
	QTextOption option;
	option.setTextDirection(Qt::LeftToRight);
	option.setWrapMode(QTextOption::NoWrap);
	layout.setTextOption(option);
	layout.beginLayout();
	auto line = layout.createLine();
	line.setLineWidth(1e6);
	layout.endLayout();

	const auto raw = QRawFont::fromFont(font);
	const qreal advance = QFontMetricsF(font).horizontalAdvance(QLatin1Char('M'));
	const auto exact = [](qreal v) { return std::abs(v) < 0.01 ? 0.0 : v; };
	std::vector<Joined> out;
	bool changed = false;
	const auto runs = layout.glyphRuns(-1, -1, QTextLayout::RetrieveGlyphIndexes | QTextLayout::RetrieveGlyphPositions | QTextLayout::RetrieveStringIndexes);
	for (const auto& run: runs) {
		const auto glyphs = run.glyphIndexes();
		const auto positions = run.positions();
		const auto indexes = run.stringIndexes();
		if (run.rawFont() != raw || indexes.size() != glyphs.size() || positions.size() != glyphs.size()) return {};
		for (qsizetype i = 0; i < glyphs.size(); i++) {
			if (glyphs[i] == 0 || indexes[i] < 0 || indexes[i] >= static_cast<qsizetype>(cells.size())) return {};
			const int cell = cells[static_cast<size_t>(indexes[i])];
			const QPointF offset(exact(positions[i].x() - cell * advance), exact(positions[i].y() - line.y() - line.ascent()));
			changed = changed || !offset.isNull() || glyphs[i] != this->glyphOf(text[static_cast<size_t>(cell)], style);
			out.push_back({glyphs[i], cell, offset});
		}
	}
	if (!changed && out.size() == text.size()) out.clear();
	return out;
}

void Glyphs::flush(QPainter* p, const QPointF& origin) {
	this->mLast = nullptr;
	std::array<QRawFont, 4> fonts;
	for (auto it = this->mBatches.begin(); it != this->mBatches.end();) {
		auto& batch = it->second;
		if (batch.glyphs.isEmpty()) { // a color that is gone from the screen
			it = this->mBatches.erase(it);
			continue;
		}
		auto& font = fonts.at(batch.style);
		if (!font.isValid()) font = QRawFont::fromFont(this->mFonts.at(batch.style));
		p->setPen(QColor::fromRgba(batch.color));
		constexpr qsizetype Most = 2000; // the OpenGL engine has a limit per call
		for (qsizetype at = 0; at < batch.glyphs.size(); at += Most) {
			QGlyphRun run;
			run.setRawFont(font);
			run.setRawData(batch.glyphs.constData() + at, batch.positions.constData() + at, static_cast<int>(std::min(Most, batch.glyphs.size() - at)));
			p->drawGlyphRun(origin, run);
		}
		batch.glyphs.clear();
		batch.positions.clear();
		++it;
	}
}

} // namespace cellpainter
