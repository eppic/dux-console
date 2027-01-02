#include "minimap.hpp"

#include <algorithm>
#include <cmath>

#include <QElapsedTimer>
#include <QPainter>
#include <QQuickWindow>
#include <QSGImageNode>

namespace {

// While a program prints, the rows are read again this often at most, and rarely enough to take no
// more than a twentieth of the time.
constexpr int PauseMs = 100;
constexpr int PauseFactor = 20;

QColor withAlpha(QColor color, float alpha) {
	color.setAlphaF(alpha);
	return color;
}

} // namespace

TerminalMinimap::TerminalMinimap(QQuickItem* parent): QQuickItem(parent) {
	this->setFlag(QQuickItem::ItemHasContents);
	this->setClip(true);
	this->mPause.setSingleShot(true);
	QObject::connect(&this->mPause, &QTimer::timeout, this, &TerminalMinimap::refresh);
}

void TerminalMinimap::setTerminal(TerminalItem* v) {
	if (v == this->mTerminal) return;
	if (this->mTerminal) QObject::disconnect(this->mTerminal, nullptr, this, nullptr);
	this->mTerminal = v;
	this->clear();
	if (v) {
		QObject::connect(v, &TerminalItem::contentChanged, this, &TerminalMinimap::refresh);
		QObject::connect(v, &TerminalItem::scrollChanged, this, &TerminalMinimap::refresh);
		QObject::connect(v, &TerminalItem::searchChanged, this, &TerminalMinimap::refresh);
		QObject::connect(v, &TerminalItem::gridChanged, this, &TerminalMinimap::refresh);
		const auto recolor = [this] {
			this->clear();
			this->refresh();
		};
		QObject::connect(v, &TerminalItem::colorsChanged, this, recolor);
		QObject::connect(v, &TerminalItem::minimumContrastChanged, this, recolor);
	}
	emit this->terminalChanged();
	this->refresh();
}

// ---- geometry ---------------------------------------------------------------

qreal TerminalMinimap::scale() const {
	return this->window() ? this->window()->effectiveDevicePixelRatio() : 1;
}

int TerminalMinimap::Layout::top() const {
	const int hidden = this->total() - this->height;
	if (hidden <= 0 || this->history <= 0) return 0;
	return static_cast<int>(static_cast<int64_t>(hidden) * this->viewTop / this->history);
}

TerminalMinimap::Layout TerminalMinimap::currentLayout() const {
	const qreal scale = this->scale();
	Layout layout;
	layout.line = std::max(1, qRound(LineHeight * scale));
	layout.column = std::max(1, qRound(CharWidth * scale));
	layout.height = static_cast<int>(std::ceil(this->height() * scale));
	if (!this->mTerminal) return layout;
	layout.history = this->mTerminal->scrollbackCount();
	layout.rows = this->mTerminal->rows();
	layout.viewTop = std::max(0, layout.history - this->mTerminal->scrollOffset());
	return layout;
}

void TerminalMinimap::updateSlider() {
	const auto layout = this->currentLayout();
	const qreal scale = this->scale();
	const qreal y = (layout.viewTop * layout.line - layout.top()) / scale;
	const qreal height = layout.rows * layout.line / scale;
	if (y == this->mSliderY && height == this->mSliderHeight) return;
	this->mSliderY = y;
	this->mSliderHeight = height;
	emit this->sliderChanged();
}

int TerminalMinimap::offsetAt(qreal y) const {
	const auto layout = this->currentLayout();
	const int row = static_cast<int>(std::floor((y * this->scale() + layout.top()) / layout.line)) - layout.rows / 2;
	return layout.history - std::clamp(row, 0, layout.history);
}

int TerminalMinimap::offsetForSlider(qreal y) const {
	const auto layout = this->currentLayout();
	const int travel = std::min(layout.total(), layout.height) - layout.rows * layout.line;
	if (travel <= 0) return 0;
	const int row = qRound(y * this->scale() / travel * layout.history);
	return layout.history - std::clamp(row, 0, layout.history);
}

// ---- drawing ----------------------------------------------------------------

void TerminalMinimap::refresh() {
	if (!this->isVisible()) return;
	this->updateSlider();
	this->polish();
}

void TerminalMinimap::clear() {
	this->mCells.clear();
	this->mGeneration = UINT64_MAX;
}

void TerminalMinimap::updatePolish() {
	if (!this->mTerminal || this->width() < 1 || this->height() < 1) return;

	const auto generation = this->mTerminal->contentGeneration();
	if (generation != this->mGeneration) {
		// The picture stays as it is until the pause is over, only the slider moves.
		if (this->mPause.isActive() && !this->mCells.empty()) return;
		this->clear();
	}

	const auto layout = this->currentLayout();
	const QSize size(static_cast<int>(std::ceil(this->width() * this->scale())), layout.height);
	if (this->mImage.size() != size) this->mImage = QImage(size, QImage::Format_ARGB32_Premultiplied);
	if (this->mImage.isNull()) return;

	const int first = layout.top() / layout.line;
	const int end = std::min(layout.history + layout.rows, (layout.top() + layout.height + layout.line - 1) / layout.line);
	QElapsedTimer clock;
	clock.start();
	this->readRows(first, std::max(0, end - first), (size.width() + layout.column - 1) / layout.column);
	if (generation != this->mGeneration) {
		this->mGeneration = generation;
		this->mPause.start(std::max(PauseMs, static_cast<int>(clock.elapsed()) * PauseFactor));
	}
	this->draw(layout);
	this->mImageChanged = true;
	this->update();
}

// Makes mCells hold these rows. The ones it has already are moved, not read.
void TerminalMinimap::readRows(int first, int rows, int columns) {
	if (columns != this->mColumns) this->mCells.clear();
	const int had = columns > 0 ? static_cast<int>(this->mCells.size()) / columns : 0;
	const int keepFrom = std::max(first, this->mFirst);
	const int keepTo = std::min(first + rows, this->mFirst + had);

	std::vector<TerminalItem::OverviewCell> cells(static_cast<size_t>(rows) * static_cast<size_t>(columns));
	const auto at = [&](int row) { return static_cast<size_t>(row - first) * static_cast<size_t>(columns); };
	const auto read = [&](int from, int to) {
		if (from < to) this->mTerminal->readOverview(from, columns, std::span(cells).subspan(at(from), at(to) - at(from)));
	};
	if (keepFrom < keepTo) {
		const auto old = this->mCells.begin() + static_cast<ptrdiff_t>(keepFrom - this->mFirst) * columns;
		std::copy(old, old + static_cast<ptrdiff_t>(keepTo - keepFrom) * columns, cells.begin() + static_cast<ptrdiff_t>(at(keepFrom)));
		read(first, keepFrom);
		read(keepTo, first + rows);
	} else {
		read(first, first + rows);
	}
	this->mCells = std::move(cells);
	this->mFirst = first;
	this->mColumns = columns;
}

// A box with an X stands for an image. One that is too low for the X is filled.
void TerminalMinimap::drawImages(QPainter* p, const Layout& layout, int rows) const {
	constexpr int MinSide = 4; // in cells
	const QColor line = QColor::fromRgb(this->mTerminal->overviewGray(0.6));
	const int thick = layout.column;
	// What the terminal cuts off at the right is cut off here too.
	const QRect visible(0, 0, std::min(this->mImage.width(), this->mTerminal->columns() * layout.column), this->mImage.height());
	p->save();
	p->setRenderHint(QPainter::Antialiasing);
	p->setPen(QPen(line, thick * 1.5)); // smoothing makes slanted lines paler
	for (const auto& cells: this->mTerminal->overviewImages(this->mFirst, rows)) {
		const QRect box(cells.x() * layout.column, cells.y() * layout.line - layout.top(), cells.width() * layout.column, cells.height() * layout.line);
		p->setClipRect(box & visible);
		if (std::min(cells.width(), cells.height()) < MinSide) {
			p->fillRect(box, QColor::fromRgb(this->mTerminal->overviewGray(0.35)));
			continue;
		}
		p->drawLine(QLineF(box.x(), box.y(), box.x() + box.width(), box.y() + box.height()));
		p->drawLine(QLineF(box.x(), box.y() + box.height(), box.x() + box.width(), box.y()));
		p->fillRect(box.x(), box.y(), box.width(), thick, line);
		p->fillRect(box.x(), box.y() + box.height() - thick, box.width(), thick, line);
		p->fillRect(box.x(), box.y(), thick, box.height(), line);
		p->fillRect(box.x() + box.width() - thick, box.y(), thick, box.height(), line);
	}
	p->restore();
}

void TerminalMinimap::draw(const Layout& layout) {
	this->mImage.fill(Qt::transparent);
	const auto columns = static_cast<size_t>(this->mColumns);
	const int rows = columns > 0 ? static_cast<int>(this->mCells.size() / columns) : 0;
	const auto yOf = [&](int row) { return row * layout.line - layout.top(); };
	// A gap below the characters keeps the lines apart.
	const int ink = layout.line > 1 ? layout.line - std::max(1, layout.line / 3) : 1;

	// A match is only a few pixels wide, so its whole line is marked as well. In the color of the marks
	// along the scrollbar: the one of the other matches in the text is too faint for lines this thin.
	auto cells = this->mCells;
	const QColor color = this->mTerminal->currentMatchColor();
	const QRgb text = this->mTerminal->currentMatchTextColor().rgb();
	QPainter p(&this->mImage);
	this->drawImages(&p, layout, rows);
	for (const auto& match: this->mTerminal->overviewMatches(this->mFirst, rows)) {
		p.fillRect(0, yOf(match.row), this->mImage.width(), layout.line, match.current ? color : withAlpha(color, 0.4F));
		const auto line = std::span(cells).subspan(static_cast<size_t>(match.row - this->mFirst) * columns, columns);
		for (size_t x = static_cast<size_t>(match.startX); x < std::min(columns, static_cast<size_t>(match.endX) + 1); x++) {
			line[x].background = color.rgb();
			if (line[x].text != 0) line[x].text = text;
		}
	}
	p.end();

	const auto fill = [&](size_t x, int y, int height, QRgb color) {
		const int left = static_cast<int>(x) * layout.column;
		const int right = std::min(left + layout.column, this->mImage.width());
		for (int line = std::max(0, y); line < std::min(y + height, this->mImage.height()); line++) {
			auto* pixels = reinterpret_cast<QRgb*>(this->mImage.scanLine(line));
			std::fill(pixels + left, pixels + right, color);
		}
	};
	for (int row = 0; row < rows; row++) {
		const int y = yOf(this->mFirst + row);
		for (size_t x = 0; x < columns; x++) {
			const auto& cell = cells[static_cast<size_t>(row) * columns + x];
			if (cell.background != 0) fill(x, y, layout.line, cell.background);
			if (cell.text != 0) fill(x, y, ink, cell.text);
		}
	}
}

QSGNode* TerminalMinimap::updatePaintNode(QSGNode* old, UpdatePaintNodeData* /*data*/) {
	auto* node = static_cast<QSGImageNode*>(old);
	if (this->mImage.isNull()) {
		delete node;
		return nullptr;
	}
	if (!node || this->mImageChanged) {
		auto* texture = this->window()->createTextureFromImage(this->mImage);
		if (!texture) {
			delete node;
			return nullptr;
		}
		if (!node) {
			node = this->window()->createImageNode();
			node->setOwnsTexture(true);
			node->setFiltering(QSGTexture::Nearest);
		}
		node->setTexture(texture);
		this->mImageChanged = false;
	}
	node->setRect(QRectF(QPointF(0, 0), QSizeF(this->mImage.size()) / this->scale()));
	return node;
}

void TerminalMinimap::geometryChange(const QRectF& newGeometry, const QRectF& oldGeometry) {
	QQuickItem::geometryChange(newGeometry, oldGeometry);
	if (newGeometry.size() != oldGeometry.size()) this->refresh();
}

void TerminalMinimap::itemChange(ItemChange change, const ItemChangeData& value) {
	QQuickItem::itemChange(change, value);
	if (change == ItemDevicePixelRatioHasChanged || (change == ItemVisibleHasChanged && value.boolValue)
	    || (change == ItemSceneChange && value.window)) {
		this->refresh();
	}
}
