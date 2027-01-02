#pragma once

#include <QImage>
#include <QPointer>
#include <QQuickItem>
#include <QTimer>
#include <vector>

#include "terminalitem.hpp"

// A terminal's history and screen in small: every character is a dot in its color, two pixels per
// line. Images are boxes with an X. What does not fit moves along while scrolling. Matches of a search stand out.
class TerminalMinimap: public QQuickItem {
	Q_OBJECT
	Q_PROPERTY(TerminalItem* terminal READ terminal WRITE setTerminal NOTIFY terminalChanged)
	// The part of the item that stands for what the terminal shows.
	Q_PROPERTY(qreal sliderY READ sliderY NOTIFY sliderChanged)
	Q_PROPERTY(qreal sliderHeight READ sliderHeight NOTIFY sliderChanged)

public:
	static constexpr qreal LineHeight = 2;
	static constexpr qreal CharWidth = 1;

	explicit TerminalMinimap(QQuickItem* parent = nullptr);

	[[nodiscard]] TerminalItem* terminal() const { return this->mTerminal; }
	void setTerminal(TerminalItem* v);
	[[nodiscard]] qreal sliderY() const { return this->mSliderY; }
	[[nodiscard]] qreal sliderHeight() const { return this->mSliderHeight; }
	[[nodiscard]] const QImage& image() const { return this->mImage; }

	// The terminal's scrollOffset that centers the view on a place in the item.
	Q_INVOKABLE [[nodiscard]] int offsetAt(qreal y) const;
	// The scrollOffset that puts the top of the slider there.
	Q_INVOKABLE [[nodiscard]] int offsetForSlider(qreal y) const;

signals:
	void terminalChanged();
	void sliderChanged();

protected:
	void updatePolish() override;
	QSGNode* updatePaintNode(QSGNode* node, UpdatePaintNodeData* data) override;
	void geometryChange(const QRectF& newGeometry, const QRectF& oldGeometry) override;
	void itemChange(ItemChange change, const ItemChangeData& value) override;

private:
	// Sizes in device pixels, so that all lines are equally high.
	struct Layout {
		int line = 1;
		int column = 1;
		int height = 0;
		int history = 0;
		int rows = 0;
		int viewTop = 0; // the row at the top of the terminal's view, 0 is the oldest

		[[nodiscard]] int total() const { return (this->history + this->rows) * this->line; }
		// What is scrolled out at the top of the item.
		[[nodiscard]] int top() const;
	};
	[[nodiscard]] qreal scale() const;
	[[nodiscard]] Layout currentLayout() const;
	void refresh();
	void updateSlider();
	void clear();
	void readRows(int first, int rows, int columns);
	void draw(const Layout& layout);
	void drawImages(QPainter* p, const Layout& layout, int rows) const;

	QPointer<TerminalItem> mTerminal;
	qreal mSliderY = 0;
	qreal mSliderHeight = 0;
	QImage mImage;
	bool mImageChanged = false;

	// The rows in the image, kept so that scrolling only reads the new ones.
	std::vector<TerminalItem::OverviewCell> mCells;
	int mFirst = 0;
	int mColumns = 0;
	uint64_t mGeneration = UINT64_MAX;
	QTimer mPause; // after reading, before changed rows are read again
};
