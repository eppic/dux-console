#pragma once

#include <QClipboard>
#include <QColor>
#include <QFont>
#include <QQuickPaintedItem>
#include <QTimer>
#include <QVariantList>
#include <deque>
#include <vector>
#include <vterm.h>

#include "pty.hpp"

// A terminal screen: libvterm for the emulation, a Pty for the shell,
// painted as a monospace grid.
class TerminalItem: public QQuickPaintedItem {
	Q_OBJECT
	Q_PROPERTY(QString fontFamily READ fontFamily WRITE setFontFamily NOTIFY fontChanged)
	Q_PROPERTY(qreal fontSize READ fontSize WRITE setFontSize NOTIFY fontChanged)
	Q_PROPERTY(QString cursorStyle READ cursorStyle WRITE setCursorStyle NOTIFY cursorStyleChanged)
	Q_PROPERTY(bool cursorBlink READ cursorBlink WRITE setCursorBlink NOTIFY cursorBlinkChanged)
	Q_PROPERTY(int scrollbackLines READ scrollbackLines WRITE setScrollbackLines NOTIFY scrollbackLinesChanged)
	Q_PROPERTY(int paddingX READ paddingX WRITE setPaddingX NOTIFY paddingChanged)
	Q_PROPERTY(int paddingY READ paddingY WRITE setPaddingY NOTIFY paddingChanged)
	Q_PROPERTY(QColor foreground READ foreground WRITE setForeground NOTIFY colorsChanged)
	Q_PROPERTY(QColor background READ background WRITE setBackground NOTIFY colorsChanged)
	Q_PROPERTY(QColor cursorColor READ cursorColor WRITE setCursorColor NOTIFY colorsChanged)
	Q_PROPERTY(QColor selectionColor READ selectionColor WRITE setSelectionColor NOTIFY colorsChanged)
	Q_PROPERTY(QColor selectionTextColor READ selectionTextColor WRITE setSelectionTextColor NOTIFY colorsChanged)
	Q_PROPERTY(QVariantList palette READ palette WRITE setPalette NOTIFY colorsChanged)
	Q_PROPERTY(QString command READ command WRITE setCommand NOTIFY commandChanged)
	Q_PROPERTY(QString workingDirectory READ workingDirectory WRITE setWorkingDirectory NOTIFY commandChanged)
	Q_PROPERTY(QString title READ title NOTIFY titleChanged)
	Q_PROPERTY(bool running READ running NOTIFY runningChanged)
	Q_PROPERTY(int columns READ columns NOTIFY gridChanged)
	Q_PROPERTY(int rows READ rows NOTIFY gridChanged)
	Q_PROPERTY(qreal cellWidth READ cellWidth NOTIFY gridChanged)
	Q_PROPERTY(qreal cellHeight READ cellHeight NOTIFY gridChanged)
	// Scrolling: lines of history, how many lines the view is scrolled up (0 = live), and whether
	// a full-screen app is showing (no history there).
	Q_PROPERTY(int scrollbackCount READ scrollbackCount NOTIFY scrollChanged)
	Q_PROPERTY(int scrollOffset READ scrollOffset WRITE setScrollOffset NOTIFY scrollChanged)
	Q_PROPERTY(bool altScreen READ altScreen NOTIFY scrollChanged)

public:
	explicit TerminalItem(QQuickItem* parent = nullptr);
	~TerminalItem() override;

	Q_DISABLE_COPY_MOVE(TerminalItem)

	void paint(QPainter* painter) override;

	[[nodiscard]] qreal cellWidth() const { return this->mCellW; }
	[[nodiscard]] qreal cellHeight() const { return this->mCellH; }
	[[nodiscard]] int scrollbackCount() const { return static_cast<int>(this->mScrollback.size()); }
	[[nodiscard]] int scrollOffset() const { return this->mScrollOffset; }
	[[nodiscard]] bool altScreen() const { return this->mAltScreen; }
	void setScrollOffset(int v);

	[[nodiscard]] QString fontFamily() const { return this->mFontFamily; }
	void setFontFamily(const QString& v);
	[[nodiscard]] qreal fontSize() const { return this->mFontSize; }
	void setFontSize(qreal v);
	[[nodiscard]] QString cursorStyle() const { return this->mCursorStyle; }
	void setCursorStyle(const QString& v);
	[[nodiscard]] bool cursorBlink() const { return this->mCursorBlink; }
	void setCursorBlink(bool v);
	[[nodiscard]] int scrollbackLines() const { return this->mScrollbackMax; }
	void setScrollbackLines(int v);
	[[nodiscard]] int paddingX() const { return this->mPaddingX; }
	void setPaddingX(int v);
	[[nodiscard]] int paddingY() const { return this->mPaddingY; }
	void setPaddingY(int v);
	[[nodiscard]] QColor foreground() const { return this->mForeground; }
	void setForeground(const QColor& v);
	[[nodiscard]] QColor background() const { return this->mBackground; }
	void setBackground(const QColor& v);
	[[nodiscard]] QColor cursorColor() const { return this->mCursorColor; }
	void setCursorColor(const QColor& v);
	[[nodiscard]] QColor selectionColor() const { return this->mSelectionColor; }
	void setSelectionColor(const QColor& v);
	[[nodiscard]] QColor selectionTextColor() const { return this->mSelectionText; }
	void setSelectionTextColor(const QColor& v);
	[[nodiscard]] QVariantList palette() const { return this->mPaletteVar; }
	void setPalette(const QVariantList& v);
	[[nodiscard]] QString command() const { return this->mCommand; }
	void setCommand(const QString& v);
	[[nodiscard]] QString workingDirectory() const { return this->mWorkingDirectory; }
	void setWorkingDirectory(const QString& v);
	[[nodiscard]] QString title() const { return this->mTitle; }
	[[nodiscard]] bool running() const { return this->mPty.running(); }
	[[nodiscard]] int columns() const { return this->mCols; }
	[[nodiscard]] int rows() const { return this->mRows; }

	// The visible screen as plain text, one line per row. For tests and tooling.
	Q_INVOKABLE QString screenText() const;
	Q_INVOKABLE QString selectedText() const;
	// Working directory of the shell, empty if it is not running.
	Q_INVOKABLE QString currentDirectory() const;
	Q_INVOKABLE void copySelection();
	Q_INVOKABLE void pasteClipboard();
	Q_INVOKABLE void sendText(const QString& text);
	Q_INVOKABLE bool hasSelection() const { return this->mHasSelection; }
	Q_INVOKABLE void selectAll();
	// History and screen to the clipboard and the middle-click selection, without marking anything.
	Q_INVOKABLE void copyAll();
	// Empties the history and the screen, keeping the prompt (see the definition).
	Q_INVOKABLE void clearScreen();
	// Start the shell now instead of when the item first gets a usable size.
	Q_INVOKABLE void start();

signals:
	void fontChanged();
	void cursorStyleChanged();
	void cursorBlinkChanged();
	void scrollbackLinesChanged();
	void paddingChanged();
	void colorsChanged();
	void commandChanged();
	void titleChanged();
	void runningChanged();
	void gridChanged();
	void scrollChanged();
	// The user scrolled with the wheel or the keyboard (not new output).
	void scrolledByUser();
	// Right click (Shift+right click while an app takes the mouse), in item coordinates.
	void contextMenuRequested(qreal x, qreal y);
	void exited(int exitCode);
	void bell();

protected:
	void componentComplete() override;
	void geometryChange(const QRectF& newGeometry, const QRectF& oldGeometry) override;
	void keyPressEvent(QKeyEvent* event) override;
	void focusInEvent(QFocusEvent* event) override;
	void focusOutEvent(QFocusEvent* event) override;
	void mousePressEvent(QMouseEvent* event) override;
	void mouseMoveEvent(QMouseEvent* event) override;
	void mouseReleaseEvent(QMouseEvent* event) override;
	void mouseDoubleClickEvent(QMouseEvent* event) override;
	void hoverMoveEvent(QHoverEvent* event) override;
	void wheelEvent(QWheelEvent* event) override;

private:
	struct Line {
		std::vector<VTermScreenCell> cells;
	};
	struct AbsPos {
		qint64 line = 0;
		int col = 0;
		bool operator<(const AbsPos& o) const { return line != o.line ? line < o.line : col < o.col; }
		bool operator==(const AbsPos& o) const { return line == o.line && col == o.col; }
	};

	// libvterm callbacks
	static int cbDamage(VTermRect rect, void* user);
	static int cbMoveRect(VTermRect dest, VTermRect src, void* user);
	static int cbMoveCursor(VTermPos pos, VTermPos oldPos, int visible, void* user);
	static int cbSetTermProp(VTermProp prop, VTermValue* val, void* user);
	static int cbBell(void* user);
	static int cbResize(int rows, int cols, void* user);
	static int cbPushLine(int cols, const VTermScreenCell* cells, void* user);
	static int cbPopLine(int cols, VTermScreenCell* cells, void* user);
	static int cbSbClear(void* user);
	static void cbOutput(const char* s, size_t len, void* user);

	void onPtyData(const QByteArray& bytes);
	void onPtyFinished(int code);
	void updateFont();
	void applyColors();
	void recalcGrid();
	void ensureStarted();
	void scheduleScrollChanged();
	void clearSelection();

	[[nodiscard]] QColor resolveColor(const VTermColor& c, bool isForeground) const;
	[[nodiscard]] VTermScreenCell cellAt(int displayRow, int col) const;
	[[nodiscard]] VTermScreenCell cellAtAbs(qint64 absLine, int col) const;
	[[nodiscard]] qint64 absLineOf(int displayRow) const;
	[[nodiscard]] AbsPos posFromPoint(const QPointF& p) const;
	[[nodiscard]] bool isSelected(qint64 absLine, int col) const;
	[[nodiscard]] AbsPos lastTextPos() const;
	[[nodiscard]] AbsPos firstHistoryPos() const;
	[[nodiscard]] static QString cellText(const VTermScreenCell& cell);
	[[nodiscard]] QString lineText(qint64 absLine, int fromCol, int toCol) const;
	[[nodiscard]] static int vtermMods(Qt::KeyboardModifiers m);
	[[nodiscard]] bool forwardMouse(QMouseEvent* event, bool pressed, bool isMove);

	Pty mPty;
	VTerm* mVt = nullptr;
	VTermScreen* mScreen = nullptr;
	VTermState* mState = nullptr;

	QString mFontFamily;
	qreal mFontSize = 12;
	QFont mFont;
	qreal mCellW = 8;
	qreal mCellH = 16;
	qreal mAscent = 12;

	QString mCursorStyle = QStringLiteral("block");
	bool mCursorBlink = true;
	bool mAppCursorShape = false;
	int mAppCursorShapeValue = VTERM_PROP_CURSORSHAPE_BLOCK;
	bool mAppCursorBlinkSet = false;
	bool mAppCursorBlink = true;
	bool mCursorVisible = true;
	bool mBlinkOn = true;
	QTimer mBlinkTimer;
	VTermPos mCursor {0, 0};

	int mPaddingX = 2;
	int mPaddingY = 2;
	QColor mForeground {0xeb, 0xee, 0xf0};
	QColor mBackground {0x0a, 0x0f, 0x10};
	QColor mCursorColor {0x7a, 0xd6, 0xee};
	QColor mSelectionColor {0x4e, 0xad, 0xc3};
	QColor mSelectionText {0xeb, 0xee, 0xf0};
	QVariantList mPaletteVar;

	QString mCommand;
	QString mWorkingDirectory;
	QString mTitle;
	QByteArray mTitleBuffer;

	int mCols = 80;
	int mRows = 24;
	bool mStarted = false;
	bool mComplete = false;
	bool mAltScreen = false;
	int mMouseMode = 0;

	std::deque<Line> mScrollback;
	int mScrollbackMax = 10000;
	qint64 mSbTotal = 0; // lines ever pushed (minus popped); anchors absolute line ids
	int mScrollOffset = 0;
	bool mScrollSignalPending = false;

	bool mSelecting = false;
	bool mHasSelection = false;
	AbsPos mSelAnchor;
	AbsPos mSelHead;
	int mWheelAccum = 0;
	int mMouseButtonsDown = 0;
};
