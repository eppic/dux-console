#include "terminalitem.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>

#include <QCursor>
#include <QDir>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QFontMetricsF>
#include <QGuiApplication>
#include <QKeyEvent>
#include <QPainter>
#include <QProcess>
#include <QStyleHints>

namespace {

constexpr uint32_t WideTail = static_cast<uint32_t>(-1);
constexpr int BlinkMs = 530;
constexpr int WheelLines = 3;

QElapsedTimer gLastDoubleClick; // NOLINT: UI-thread only

VTermColor toVTerm(const QColor& c) {
	VTermColor out;
	vterm_color_rgb(&out, static_cast<uint8_t>(c.red()), static_cast<uint8_t>(c.green()), static_cast<uint8_t>(c.blue()));
	return out;
}

bool isBlank(const VTermScreenCell& c) {
	return c.chars[0] == 0 && VTERM_COLOR_IS_DEFAULT_BG(&c.bg) && !c.attrs.reverse;
}

bool isWordChar(const QString& s) {
	if (s.isEmpty()) return false;
	const auto ch = s.at(0);
	if (ch.isSpace()) return false;
	static const QString stop = QStringLiteral("'\"`|()[]{}<>,;");
	return !stop.contains(ch);
}

} // namespace

TerminalItem::TerminalItem(QQuickItem* parent): QQuickPaintedItem(parent) {
	this->setAcceptedMouseButtons(Qt::AllButtons);
	this->setAcceptHoverEvents(true);
	this->setActiveFocusOnTab(true);
	this->setFlag(ItemIsFocusScope, false);
	this->setFlag(ItemAcceptsInputMethod, false);
	this->setRenderTarget(QQuickPaintedItem::FramebufferObject);
	this->setCursor(QCursor(Qt::IBeamCursor));

	this->mVt = vterm_new(this->mRows, this->mCols);
	vterm_set_utf8(this->mVt, 1);
	vterm_output_set_callback(this->mVt, &TerminalItem::cbOutput, this);

	this->mScreen = vterm_obtain_screen(this->mVt);
	this->mState = vterm_obtain_state(this->mVt);
	vterm_screen_enable_altscreen(this->mScreen, 1);
	// Resizing re-wraps long lines instead of cutting them off (the alt screen is left alone).
	vterm_screen_enable_reflow(this->mScreen, true);
	vterm_screen_set_damage_merge(this->mScreen, VTERM_DAMAGE_SCROLL);
	vterm_screen_reset(this->mScreen, 1);

	static const VTermScreenCallbacks callbacks = {
	    .damage = &TerminalItem::cbDamage,
	    .moverect = &TerminalItem::cbMoveRect,
	    .movecursor = &TerminalItem::cbMoveCursor,
	    .settermprop = &TerminalItem::cbSetTermProp,
	    .bell = &TerminalItem::cbBell,
	    .resize = &TerminalItem::cbResize,
	    .sb_pushline = &TerminalItem::cbPushLine,
	    .sb_popline = &TerminalItem::cbPopLine,
	    .sb_clear = &TerminalItem::cbSbClear,
	};
	vterm_screen_set_callbacks(this->mScreen, &callbacks, this);

	this->applyColors();
	this->updateFont();

	QObject::connect(&this->mPty, &Pty::data, this, &TerminalItem::onPtyData);
	QObject::connect(&this->mPty, &Pty::finished, this, &TerminalItem::onPtyFinished);

	this->mBlinkTimer.setInterval(BlinkMs);
	QObject::connect(&this->mBlinkTimer, &QTimer::timeout, this, [this] {
		const bool blink = this->mAppCursorBlinkSet ? this->mAppCursorBlink : this->mCursorBlink;
		if (blink && this->hasActiveFocus()) {
			this->mBlinkOn = !this->mBlinkOn;
			this->update();
		} else if (!this->mBlinkOn) {
			this->mBlinkOn = true;
			this->update();
		}
	});
	this->mBlinkTimer.start();
}

TerminalItem::~TerminalItem() {
	this->mPty.disconnect(this);
	this->mPty.hangup();
	vterm_free(this->mVt);
}

// ---- properties -----------------------------------------------------------

void TerminalItem::setFontFamily(const QString& v) {
	if (v == this->mFontFamily) return;
	this->mFontFamily = v;
	this->updateFont();
}

void TerminalItem::setFontSize(qreal v) {
	if (qFuzzyCompare(v, this->mFontSize) || v <= 0) return;
	this->mFontSize = v;
	this->updateFont();
}

void TerminalItem::setCursorStyle(const QString& v) {
	if (v == this->mCursorStyle) return;
	this->mCursorStyle = v;
	emit this->cursorStyleChanged();
	this->update();
}

void TerminalItem::setCursorBlink(bool v) {
	if (v == this->mCursorBlink) return;
	this->mCursorBlink = v;
	emit this->cursorBlinkChanged();
}

void TerminalItem::setScrollbackLines(int v) {
	v = std::max(0, v);
	if (v == this->mScrollbackMax) return;
	this->mScrollbackMax = v;
	while (static_cast<int>(this->mScrollback.size()) > v) this->mScrollback.pop_front();
	this->setScrollOffset(this->mScrollOffset);
	emit this->scrollbackLinesChanged();
}

void TerminalItem::setPaddingX(int v) {
	if (v == this->mPaddingX) return;
	this->mPaddingX = v;
	emit this->paddingChanged();
	this->recalcGrid();
	this->update();
}

void TerminalItem::setPaddingY(int v) {
	if (v == this->mPaddingY) return;
	this->mPaddingY = v;
	emit this->paddingChanged();
	this->recalcGrid();
	this->update();
}

void TerminalItem::setForeground(const QColor& v) {
	if (v == this->mForeground) return;
	this->mForeground = v;
	this->applyColors();
}

void TerminalItem::setBackground(const QColor& v) {
	if (v == this->mBackground) return;
	this->mBackground = v;
	this->applyColors();
}

void TerminalItem::setCursorColor(const QColor& v) {
	if (v == this->mCursorColor) return;
	this->mCursorColor = v;
	this->applyColors();
}

void TerminalItem::setSelectionColor(const QColor& v) {
	if (v == this->mSelectionColor) return;
	this->mSelectionColor = v;
	this->applyColors();
}

void TerminalItem::setSelectionTextColor(const QColor& v) {
	if (v == this->mSelectionText) return;
	this->mSelectionText = v;
	this->applyColors();
}

void TerminalItem::setPalette(const QVariantList& v) {
	this->mPaletteVar = v;
	this->applyColors();
}

void TerminalItem::setCommand(const QString& v) {
	if (v == this->mCommand) return;
	this->mCommand = v;
	emit this->commandChanged();
}

void TerminalItem::setWorkingDirectory(const QString& v) {
	if (v == this->mWorkingDirectory) return;
	this->mWorkingDirectory = v;
	emit this->commandChanged();
}

void TerminalItem::applyColors() {
	auto fg = toVTerm(this->mForeground);
	auto bg = toVTerm(this->mBackground);
	vterm_state_set_default_colors(this->mState, &fg, &bg);
	for (int i = 0; i < 16 && i < this->mPaletteVar.size(); i++) {
		const auto c = this->mPaletteVar.at(i).value<QColor>();
		if (!c.isValid()) continue;
		auto vc = toVTerm(c);
		vterm_state_set_palette_color(this->mState, i, &vc);
	}
	emit this->colorsChanged();
	this->update();
}

void TerminalItem::updateFont() {
	this->mFont = QFont(this->mFontFamily.isEmpty() ? QStringLiteral("monospace") : this->mFontFamily);
	this->mFont.setStyleHint(QFont::Monospace);
	this->mFont.setFixedPitch(true);
	this->mFont.setKerning(false);
	this->mFont.setPointSizeF(this->mFontSize);

	const QFontMetricsF fm(this->mFont);
	this->mCellW = std::max(1.0, std::round(fm.horizontalAdvance(QLatin1Char('M'))));
	this->mCellH = std::max(1.0, std::ceil(fm.height()));
	this->mAscent = fm.ascent();

	emit this->fontChanged();
	this->recalcGrid();
	this->update();
}

// ---- grid & process ---------------------------------------------------------

void TerminalItem::componentComplete() {
	QQuickPaintedItem::componentComplete();
	this->mComplete = true;
	this->recalcGrid();
	this->ensureStarted();
}

void TerminalItem::geometryChange(const QRectF& newGeometry, const QRectF& oldGeometry) {
	QQuickPaintedItem::geometryChange(newGeometry, oldGeometry);
	this->recalcGrid();
	this->ensureStarted();
}

void TerminalItem::recalcGrid() {
	if (this->width() <= 0 || this->height() <= 0) return;
	const int cols = std::max(2, static_cast<int>((this->width() - 2.0 * this->mPaddingX) / this->mCellW));
	const int rows = std::max(1, static_cast<int>((this->height() - 2.0 * this->mPaddingY) / this->mCellH));
	if (cols == this->mCols && rows == this->mRows) return;

	this->mCols = cols;
	this->mRows = rows;
	vterm_set_size(this->mVt, rows, cols);
	vterm_screen_flush_damage(this->mScreen);
	this->mPty.resize(cols, rows, static_cast<int>(this->width()), static_cast<int>(this->height()));
	this->setScrollOffset(this->mScrollOffset);
	emit this->gridChanged();
	this->update();
}

void TerminalItem::start() {
	this->ensureStarted();
}

void TerminalItem::ensureStarted() {
	if (this->mStarted || !this->mComplete || this->width() <= 0 || this->height() <= 0) return;
	this->mStarted = true;

	QString program;
	QStringList args;
	if (!this->mCommand.isEmpty()) {
		auto parts = QProcess::splitCommand(this->mCommand);
		if (!parts.isEmpty()) {
			program = parts.takeFirst();
			args = parts;
		}
	}
	if (program.isEmpty()) {
		program = qEnvironmentVariable("SHELL");
		if (program.isEmpty()) program = QStringLiteral("/bin/sh");
	}

	QString cwd = this->mWorkingDirectory;
	if (cwd.isEmpty() || cwd == QLatin1String("home")) cwd = QDir::homePath();
	else if (cwd == QLatin1String("inherit")) cwd.clear();
	else if (cwd.startsWith(QLatin1String("~/"))) cwd = QDir::homePath() + cwd.mid(1);

	const QStringList env = {
	    QStringLiteral("TERM=xterm-256color"),
	    QStringLiteral("COLORTERM=truecolor"),
	    QStringLiteral("TERM_PROGRAM=starch-console"),
	};

	if (this->mPty.start(program, args, cwd, env, this->mCols, this->mRows)) {
		this->mPty.resize(this->mCols, this->mRows, static_cast<int>(this->width()), static_cast<int>(this->height()));
		emit this->runningChanged();
	}
}

void TerminalItem::onPtyData(const QByteArray& bytes) {
	vterm_input_write(this->mVt, bytes.constData(), static_cast<size_t>(bytes.size()));
	vterm_screen_flush_damage(this->mScreen);
	this->mBlinkOn = true;
	this->update();
}

void TerminalItem::onPtyFinished(int code) {
	emit this->runningChanged();
	emit this->exited(code);
}

// ---- libvterm callbacks -----------------------------------------------------

int TerminalItem::cbDamage(VTermRect /*rect*/, void* user) {
	static_cast<TerminalItem*>(user)->update();
	return 1;
}

int TerminalItem::cbMoveRect(VTermRect /*dest*/, VTermRect /*src*/, void* user) {
	static_cast<TerminalItem*>(user)->update();
	return 1;
}

int TerminalItem::cbMoveCursor(VTermPos pos, VTermPos /*oldPos*/, int visible, void* user) {
	auto* self = static_cast<TerminalItem*>(user);
	self->mCursor = pos;
	self->mCursorVisible = visible != 0;
	self->mBlinkOn = true;
	self->update();
	return 1;
}

int TerminalItem::cbSetTermProp(VTermProp prop, VTermValue* val, void* user) {
	auto* self = static_cast<TerminalItem*>(user);
	switch (prop) {
	case VTERM_PROP_CURSORVISIBLE: self->mCursorVisible = val->boolean != 0; break;
	case VTERM_PROP_CURSORBLINK:
		self->mAppCursorBlinkSet = true;
		self->mAppCursorBlink = val->boolean != 0;
		break;
	case VTERM_PROP_CURSORSHAPE:
		self->mAppCursorShape = true;
		self->mAppCursorShapeValue = val->number;
		break;
	case VTERM_PROP_ALTSCREEN:
		self->mAltScreen = val->boolean != 0;
		self->mScrollOffset = 0;
		self->clearSelection();
		self->scheduleScrollChanged();
		break;
	case VTERM_PROP_MOUSE: self->mMouseMode = val->number; break;
	case VTERM_PROP_TITLE: {
		if (val->string.initial) self->mTitleBuffer.clear();
		self->mTitleBuffer.append(val->string.str, static_cast<qsizetype>(val->string.len));
		if (val->string.final) {
			const auto title = QString::fromUtf8(self->mTitleBuffer);
			if (title != self->mTitle) {
				self->mTitle = title;
				emit self->titleChanged();
			}
		}
		break;
	}
	default: break;
	}
	self->update();
	return 1;
}

int TerminalItem::cbBell(void* user) {
	emit static_cast<TerminalItem*>(user)->bell();
	return 1;
}

int TerminalItem::cbResize(int /*rows*/, int /*cols*/, void* /*user*/) {
	return 1;
}

int TerminalItem::cbPushLine(int cols, const VTermScreenCell* cells, void* user) {
	auto* self = static_cast<TerminalItem*>(user);
	if (self->mScrollbackMax <= 0) return 1;

	Line line;
	line.cells.assign(cells, cells + cols);
	while (!line.cells.empty() && isBlank(line.cells.back())) line.cells.pop_back();

	self->mScrollback.push_back(std::move(line));
	self->mSbTotal++;
	if (static_cast<int>(self->mScrollback.size()) > self->mScrollbackMax) self->mScrollback.pop_front();
	self->scheduleScrollChanged();

	// Keep the view anchored while the user reads history.
	if (self->mScrollOffset > 0) {
		self->mScrollOffset = std::min(self->mScrollOffset + 1, static_cast<int>(self->mScrollback.size()));
	}
	return 1;
}

int TerminalItem::cbPopLine(int cols, VTermScreenCell* cells, void* user) {
	auto* self = static_cast<TerminalItem*>(user);
	if (self->mScrollback.empty()) return 0;

	const Line line = std::move(self->mScrollback.back());
	self->mScrollback.pop_back();
	self->mSbTotal--;
	self->scheduleScrollChanged();

	VTermColor fg;
	VTermColor bg;
	vterm_state_get_default_colors(self->mState, &fg, &bg);

	for (int i = 0; i < cols; i++) {
		if (i < static_cast<int>(line.cells.size())) {
			cells[i] = line.cells[static_cast<size_t>(i)];
		} else {
			std::memset(&cells[i], 0, sizeof(VTermScreenCell));
			cells[i].width = 1;
			cells[i].fg = fg;
			cells[i].bg = bg;
		}
	}
	return 1;
}

int TerminalItem::cbSbClear(void* user) {
	auto* self = static_cast<TerminalItem*>(user);
	self->mScrollback.clear();
	self->mScrollOffset = 0;
	self->clearSelection();
	self->scheduleScrollChanged();
	return 1;
}

void TerminalItem::cbOutput(const char* s, size_t len, void* user) {
	static_cast<TerminalItem*>(user)->mPty.write(QByteArray(s, static_cast<qsizetype>(len)));
}

// ---- cell access ------------------------------------------------------------

QColor TerminalItem::resolveColor(const VTermColor& c, bool isForeground) const {
	if (VTERM_COLOR_IS_DEFAULT_FG(&c) && isForeground) return this->mForeground;
	if (VTERM_COLOR_IS_DEFAULT_BG(&c) && !isForeground) return this->mBackground;
	VTermColor rgb = c;
	if (VTERM_COLOR_IS_DEFAULT_FG(&c)) return this->mForeground;
	if (VTERM_COLOR_IS_DEFAULT_BG(&c)) return this->mBackground;
	vterm_screen_convert_color_to_rgb(this->mScreen, &rgb);
	return {rgb.rgb.red, rgb.rgb.green, rgb.rgb.blue};
}

qint64 TerminalItem::absLineOf(int displayRow) const {
	return this->mSbTotal + (displayRow - this->mScrollOffset);
}

VTermScreenCell TerminalItem::cellAtAbs(qint64 absLine, int col) const {
	const qint64 index = absLine - this->mSbTotal;
	VTermScreenCell cell;
	std::memset(&cell, 0, sizeof(cell));
	cell.width = 1;
	vterm_state_get_default_colors(this->mState, &cell.fg, &cell.bg);

	if (index >= 0) {
		if (index < this->mRows && col >= 0 && col < this->mCols) {
			vterm_screen_get_cell(this->mScreen, VTermPos {static_cast<int>(index), col}, &cell);
		}
		return cell;
	}

	const qint64 sbIndex = static_cast<qint64>(this->mScrollback.size()) + index;
	if (sbIndex < 0) return cell;
	const auto& line = this->mScrollback[static_cast<size_t>(sbIndex)];
	if (col >= 0 && col < static_cast<int>(line.cells.size())) return line.cells[static_cast<size_t>(col)];
	return cell;
}

VTermScreenCell TerminalItem::cellAt(int displayRow, int col) const {
	return this->cellAtAbs(this->absLineOf(displayRow), col);
}

QString TerminalItem::cellText(const VTermScreenCell& cell) {
	if (cell.chars[0] == 0 || cell.chars[0] == WideTail) return {};
	std::vector<char32_t> cps;
	for (int i = 0; i < VTERM_MAX_CHARS_PER_CELL && cell.chars[i] != 0; i++) {
		cps.push_back(static_cast<char32_t>(cell.chars[i]));
	}
	return QString::fromUcs4(cps.data(), static_cast<qsizetype>(cps.size()));
}

QString TerminalItem::lineText(qint64 absLine, int fromCol, int toCol) const {
	QString out;
	for (int c = std::max(0, fromCol); c <= toCol && c < this->mCols; c++) {
		const auto cell = this->cellAtAbs(absLine, c);
		if (cell.chars[0] == WideTail) continue;
		const auto t = cellText(cell);
		out += t.isEmpty() ? QStringLiteral(" ") : t;
	}
	while (out.endsWith(' ')) out.chop(1);
	return out;
}

QString TerminalItem::screenText() const {
	QStringList rows;
	for (int r = 0; r < this->mRows; r++) rows << this->lineText(this->mSbTotal + r, 0, this->mCols - 1);
	return rows.join('\n');
}

// ---- painting ---------------------------------------------------------------

void TerminalItem::paint(QPainter* p) {
	p->setRenderHint(QPainter::TextAntialiasing, true);
	p->fillRect(QRectF(0, 0, this->width(), this->height()), this->mBackground);

	QFont bold = this->mFont;
	bold.setBold(true);
	QFont italic = this->mFont;
	italic.setItalic(true);
	QFont boldItalic = bold;
	boldItalic.setItalic(true);

	struct Colors {
		QColor fg;
		QColor bg;
	};
	std::vector<VTermScreenCell> row(static_cast<size_t>(this->mCols));
	std::vector<Colors> colors(static_cast<size_t>(this->mCols));

	for (int r = 0; r < this->mRows; r++) {
		const qreal y = this->mPaddingY + r * this->mCellH;
		const qint64 abs = this->absLineOf(r);

		for (int c = 0; c < this->mCols; c++) {
			auto& cell = row[static_cast<size_t>(c)];
			cell = this->cellAt(r, c);
			QColor fg = this->resolveColor(cell.fg, true);
			QColor bg = this->resolveColor(cell.bg, false);
			if (cell.attrs.reverse) std::swap(fg, bg);
			if (this->isSelected(abs, c)) {
				bg = this->mSelectionColor;
				fg = this->mSelectionText;
			}
			colors[static_cast<size_t>(c)] = {fg, bg};
		}

		// backgrounds, merged into runs
		for (int c = 0; c < this->mCols;) {
			const auto bg = colors[static_cast<size_t>(c)].bg;
			int end = c + 1;
			while (end < this->mCols && colors[static_cast<size_t>(end)].bg == bg) end++;
			if (bg != this->mBackground) {
				p->fillRect(QRectF(this->mPaddingX + c * this->mCellW, y, (end - c) * this->mCellW, this->mCellH), bg);
			}
			c = end;
		}

		// glyphs and decorations
		for (int c = 0; c < this->mCols; c++) {
			const auto& cell = row[static_cast<size_t>(c)];
			const auto fg = colors[static_cast<size_t>(c)].fg;
			const qreal x = this->mPaddingX + c * this->mCellW;
			const qreal w = std::max<int>(1, cell.width) * this->mCellW;

			const auto text = cellText(cell);
			if (!text.isEmpty() && text != QLatin1String(" ")) {
				p->setFont(cell.attrs.bold ? (cell.attrs.italic ? boldItalic : bold) : (cell.attrs.italic ? italic : this->mFont));
				p->setPen(fg);
				p->drawText(QPointF(x, y + this->mAscent), text);
			}
			if (cell.attrs.underline != 0) {
				p->setPen(fg);
				const qreal uy = y + this->mAscent + 1.5;
				p->drawLine(QPointF(x, uy), QPointF(x + w, uy));
				if (cell.attrs.underline == VTERM_UNDERLINE_DOUBLE) p->drawLine(QPointF(x, uy + 2), QPointF(x + w, uy + 2));
			}
			if (cell.attrs.strike) {
				p->setPen(fg);
				const qreal sy = y + this->mCellH / 2;
				p->drawLine(QPointF(x, sy), QPointF(x + w, sy));
			}
		}
	}

	// cursor
	const bool blinks = this->mAppCursorBlinkSet ? this->mAppCursorBlink : this->mCursorBlink;
	const bool focused = this->hasActiveFocus();
	if (this->mCursorVisible && this->mScrollOffset == 0 && this->mCursor.row < this->mRows && this->mCursor.col < this->mCols
	    && (!blinks || !focused || this->mBlinkOn)) {
		const auto cell = this->cellAt(this->mCursor.row, this->mCursor.col);
		const qreal x = this->mPaddingX + this->mCursor.col * this->mCellW;
		const qreal y = this->mPaddingY + this->mCursor.row * this->mCellH;
		const qreal w = std::max<int>(1, cell.width) * this->mCellW;

		QString shape = this->mCursorStyle;
		if (this->mAppCursorShape) {
			shape = this->mAppCursorShapeValue == VTERM_PROP_CURSORSHAPE_UNDERLINE ? QStringLiteral("underline")
			      : this->mAppCursorShapeValue == VTERM_PROP_CURSORSHAPE_BAR_LEFT  ? QStringLiteral("bar")
			                                                                       : QStringLiteral("block");
		}

		if (shape == QLatin1String("bar")) {
			p->fillRect(QRectF(x, y, 2, this->mCellH), this->mCursorColor);
		} else if (shape == QLatin1String("underline")) {
			p->fillRect(QRectF(x, y + this->mCellH - 2, w, 2), this->mCursorColor);
		} else if (!focused) {
			p->setPen(QPen(this->mCursorColor, 1));
			p->setBrush(Qt::NoBrush);
			p->drawRect(QRectF(x + 0.5, y + 0.5, w - 1, this->mCellH - 1));
		} else {
			p->fillRect(QRectF(x, y, w, this->mCellH), this->mCursorColor);
			const auto text = cellText(cell);
			if (!text.isEmpty() && text != QLatin1String(" ")) {
				p->setFont(cell.attrs.bold ? bold : this->mFont);
				p->setPen(this->mBackground);
				p->drawText(QPointF(x, y + this->mAscent), text);
			}
		}
	}
}

// ---- keyboard ---------------------------------------------------------------

int TerminalItem::vtermMods(Qt::KeyboardModifiers m) {
	int mod = VTERM_MOD_NONE;
	if (m & Qt::ShiftModifier) mod |= VTERM_MOD_SHIFT;
	if (m & Qt::AltModifier) mod |= VTERM_MOD_ALT;
	if (m & Qt::ControlModifier) mod |= VTERM_MOD_CTRL;
	return mod;
}

void TerminalItem::sendText(const QString& text) {
	this->mPty.write(text.toUtf8());
}

void TerminalItem::keyPressEvent(QKeyEvent* e) {
	const auto m = e->modifiers();
	const int key = e->key();
	const bool ctrl = m & Qt::ControlModifier;
	const bool shift = m & Qt::ShiftModifier;

	switch (key) {
	case Qt::Key_Shift:
	case Qt::Key_Control:
	case Qt::Key_Alt:
	case Qt::Key_AltGr:
	case Qt::Key_Meta:
	case Qt::Key_Super_L:
	case Qt::Key_Super_R:
	case Qt::Key_CapsLock:
	case Qt::Key_NumLock:
	case Qt::Key_ScrollLock: e->ignore(); return;
	default: break;
	}

	// app shortcuts
	if (shift && !ctrl && key == Qt::Key_Insert) { this->pasteClipboard(); e->accept(); return; }
	if (ctrl && !shift && key == Qt::Key_Insert) { this->copySelection(); e->accept(); return; }
	if (shift && !ctrl && key == Qt::Key_PageUp) { this->setScrollOffset(this->mScrollOffset + this->mRows - 1); emit this->scrolledByUser(); e->accept(); return; }
	if (shift && !ctrl && key == Qt::Key_PageDown) { this->setScrollOffset(this->mScrollOffset - (this->mRows - 1)); emit this->scrolledByUser(); e->accept(); return; }

	this->clearSelection();
	this->setScrollOffset(0);
	this->mBlinkOn = true;

	const int mod = vtermMods(m);
	VTermKey vkey = VTERM_KEY_NONE;
	int vmod = mod;
	switch (key) {
	case Qt::Key_Return:
	case Qt::Key_Enter: vkey = VTERM_KEY_ENTER; break;
	case Qt::Key_Tab: vkey = VTERM_KEY_TAB; break;
	case Qt::Key_Backtab:
		vkey = VTERM_KEY_TAB;
		vmod |= VTERM_MOD_SHIFT;
		break;
	case Qt::Key_Backspace: vkey = VTERM_KEY_BACKSPACE; break;
	case Qt::Key_Escape: vkey = VTERM_KEY_ESCAPE; break;
	case Qt::Key_Up: vkey = VTERM_KEY_UP; break;
	case Qt::Key_Down: vkey = VTERM_KEY_DOWN; break;
	case Qt::Key_Left: vkey = VTERM_KEY_LEFT; break;
	case Qt::Key_Right: vkey = VTERM_KEY_RIGHT; break;
	case Qt::Key_Insert: vkey = VTERM_KEY_INS; break;
	case Qt::Key_Delete: vkey = VTERM_KEY_DEL; break;
	case Qt::Key_Home: vkey = VTERM_KEY_HOME; break;
	case Qt::Key_End: vkey = VTERM_KEY_END; break;
	case Qt::Key_PageUp: vkey = VTERM_KEY_PAGEUP; break;
	case Qt::Key_PageDown: vkey = VTERM_KEY_PAGEDOWN; break;
	default:
		if (key >= Qt::Key_F1 && key <= Qt::Key_F35) vkey = static_cast<VTermKey>(VTERM_KEY_FUNCTION(key - Qt::Key_F1 + 1));
		break;
	}

	if (vkey != VTERM_KEY_NONE) {
		vterm_keyboard_key(this->mVt, vkey, static_cast<VTermModifier>(vmod));
		e->accept();
		return;
	}

	if (ctrl && key == Qt::Key_Space) {
		this->mPty.write(QByteArray(1, '\0'));
		e->accept();
		return;
	}

	if (ctrl && key >= 0x20 && key <= 0x7e) {
		uint32_t c = static_cast<uint32_t>(key);
		if (c >= 'A' && c <= 'Z' && !shift) c += 32;
		vterm_keyboard_unichar(this->mVt, c, static_cast<VTermModifier>(mod));
		e->accept();
		return;
	}

	const auto text = e->text();
	if (!text.isEmpty() && text.at(0).unicode() >= 0x20 && text.at(0).unicode() != 0x7f) {
		for (const auto cp: text.toUcs4()) {
			vterm_keyboard_unichar(this->mVt, cp, static_cast<VTermModifier>(mod & ~VTERM_MOD_SHIFT));
		}
		e->accept();
		return;
	}

	e->ignore();
}

void TerminalItem::focusInEvent(QFocusEvent* /*event*/) {
	this->mBlinkOn = true;
	this->update();
}

void TerminalItem::focusOutEvent(QFocusEvent* /*event*/) {
	this->update();
}

// ---- mouse & selection ---------------------------------------------------------

TerminalItem::AbsPos TerminalItem::posFromPoint(const QPointF& p) const {
	const int col = std::clamp(static_cast<int>(std::floor((p.x() - this->mPaddingX) / this->mCellW)), 0, this->mCols - 1);
	const int row = std::clamp(static_cast<int>(std::floor((p.y() - this->mPaddingY) / this->mCellH)), 0, this->mRows - 1);
	return {this->absLineOf(row), col};
}

bool TerminalItem::isSelected(qint64 absLine, int col) const {
	if (!this->mHasSelection) return false;
	auto a = this->mSelAnchor;
	auto b = this->mSelHead;
	if (b < a) std::swap(a, b);
	const AbsPos here {absLine, col};
	return !(here < a) && !(b < here);
}

void TerminalItem::clearSelection() {
	if (!this->mHasSelection && !this->mSelecting) return;
	this->mHasSelection = false;
	this->mSelecting = false;
	this->update();
}

void TerminalItem::setScrollOffset(int v) {
	v = std::clamp(v, 0, static_cast<int>(this->mScrollback.size()));
	if (v == this->mScrollOffset) return;
	this->mScrollOffset = v;
	this->update();
	emit this->scrollChanged();
}

// Output can push thousands of lines a second; QML hears about it once per event-loop turn.
void TerminalItem::scheduleScrollChanged() {
	if (this->mScrollSignalPending) return;
	this->mScrollSignalPending = true;
	QMetaObject::invokeMethod(this, [this] {
		this->mScrollSignalPending = false;
		emit this->scrollChanged();
	}, Qt::QueuedConnection);
}

QString TerminalItem::selectedText() const {
	if (!this->mHasSelection) return {};
	auto a = this->mSelAnchor;
	auto b = this->mSelHead;
	if (b < a) std::swap(a, b);
	QStringList lines;
	for (qint64 l = a.line; l <= b.line; l++) {
		const int from = l == a.line ? a.col : 0;
		const int to = l == b.line ? b.col : this->mCols - 1;
		lines << this->lineText(l, from, to);
	}
	return lines.join('\n');
}

QString TerminalItem::currentDirectory() const {
	if (!this->mPty.running()) return {};
	return QFileInfo(QStringLiteral("/proc/%1/cwd").arg(this->mPty.pid())).symLinkTarget();
}

// "All" runs from the oldest history line to the last line with text, so no trailing blank rows come along.
TerminalItem::AbsPos TerminalItem::firstHistoryPos() const {
	return {this->mSbTotal - static_cast<qint64>(this->mScrollback.size()), 0};
}

TerminalItem::AbsPos TerminalItem::lastTextPos() const {
	qint64 last = this->mSbTotal + this->mRows - 1;
	while (last > this->mSbTotal && this->lineText(last, 0, this->mCols - 1).isEmpty()) last--;
	return {last, this->mCols - 1};
}

void TerminalItem::copyAll() {
	const auto a = this->firstHistoryPos();
	const auto b = this->lastTextPos();
	QStringList lines;
	for (qint64 l = a.line; l <= b.line; l++) lines << this->lineText(l, 0, this->mCols - 1);
	const auto text = lines.join('\n');
	QGuiApplication::clipboard()->setText(text);
	QGuiApplication::clipboard()->setText(text, QClipboard::Selection);
}

void TerminalItem::selectAll() {
	this->mSelAnchor = this->firstHistoryPos();
	this->mSelHead = this->lastTextPos();
	this->mHasSelection = true;
	this->mSelecting = false;
	QGuiApplication::clipboard()->setText(this->selectedText(), QClipboard::Selection);
	this->update();
}

// Like Ghostty's clear: history and screen go, the prompt stays. A shell waiting at its
// prompt gets Ctrl+L and redraws the whole prompt itself; anything else keeps the
// cursor's line, moved to the top. Full-screen apps own their screen, so nothing happens there.
void TerminalItem::clearScreen() {
	if (this->mAltScreen || !this->mVt) return;
	this->setScrollOffset(0);
	this->clearSelection();

	static const QStringList shells = {"bash", "zsh", "fish", "nu", "elvish", "xonsh", "ksh", "mksh", "tcsh"};
	const auto exe = QFileInfo(QFileInfo(QStringLiteral("/proc/%1/exe").arg(this->mPty.pid())).symLinkTarget()).fileName();
	const bool atPrompt = shells.contains(exe) && this->mPty.idleInForeground();

	if (!atPrompt) {
		const int row = this->mCursor.row;
		const int col = this->mCursor.col;
		QByteArray seq;
		if (row > 0) seq += "\x1b[" + QByteArray::number(row) + "S"; // cursor line to the top
		seq += "\x1b[2;1H\x1b[J";                                       // everything below it
		seq += "\x1b[1;" + QByteArray::number(col + 1) + "H";
		vterm_input_write(this->mVt, seq.constData(), static_cast<size_t>(seq.size()));
	}

	this->mScrollback.clear();
	this->scheduleScrollChanged();
	this->update();

	if (atPrompt) this->mPty.write(QByteArrayLiteral("\x0c"));
}

void TerminalItem::copySelection() {
	const auto text = this->selectedText();
	if (text.isEmpty()) return;
	QGuiApplication::clipboard()->setText(text);
}

void TerminalItem::pasteClipboard() {
	auto text = QGuiApplication::clipboard()->text();
	if (text.isEmpty()) return;
	text.replace(QStringLiteral("\r\n"), QStringLiteral("\n"));
	text.replace('\n', '\r');
	this->setScrollOffset(0);
	vterm_keyboard_start_paste(this->mVt); // writes the bracket only if the app asked for it
	this->mPty.write(text.toUtf8());
	vterm_keyboard_end_paste(this->mVt);
}

bool TerminalItem::forwardMouse(QMouseEvent* e, bool pressed, bool isMove) {
	if (this->mMouseMode == VTERM_PROP_MOUSE_NONE || (e->modifiers() & Qt::ShiftModifier)) return false;

	const auto p = this->posFromPoint(e->position());
	const int row = static_cast<int>(p.line - this->mSbTotal);
	const auto mods = static_cast<VTermModifier>(vtermMods(e->modifiers()));
	vterm_mouse_move(this->mVt, row, p.col, mods);
	if (!isMove) {
		int button = 0;
		switch (e->button()) {
		case Qt::LeftButton: button = 1; break;
		case Qt::MiddleButton: button = 2; break;
		case Qt::RightButton: button = 3; break;
		default: break;
		}
		if (button) vterm_mouse_button(this->mVt, button, pressed, mods);
	}
	return true;
}

void TerminalItem::mousePressEvent(QMouseEvent* e) {
	this->forceActiveFocus(Qt::MouseFocusReason);
	if (this->forwardMouse(e, true, false)) { e->accept(); return; }

	if (e->button() == Qt::MiddleButton) {
		const auto text = QGuiApplication::clipboard()->text(QClipboard::Selection);
		if (!text.isEmpty()) {
			vterm_keyboard_start_paste(this->mVt);
			this->mPty.write(QString(text).replace('\n', '\r').toUtf8());
			vterm_keyboard_end_paste(this->mVt);
		}
		e->accept();
		return;
	}

	if (e->button() == Qt::RightButton) {
		emit this->contextMenuRequested(e->position().x(), e->position().y());
		e->accept();
		return;
	}

	if (e->button() != Qt::LeftButton) { e->ignore(); return; }

	const auto p = this->posFromPoint(e->position());

	// A press right after a double click is the third click: select the line.
	if (gLastDoubleClick.isValid()
	    && gLastDoubleClick.elapsed() < QGuiApplication::styleHints()->mouseDoubleClickInterval()) {
		this->mSelAnchor = {p.line, 0};
		this->mSelHead = {p.line, this->mCols - 1};
		this->mHasSelection = true;
		this->mSelecting = false;
		gLastDoubleClick.invalidate();
		QGuiApplication::clipboard()->setText(this->selectedText(), QClipboard::Selection);
		this->update();
		e->accept();
		return;
	}

	this->mSelAnchor = p;
	this->mSelHead = p;
	this->mHasSelection = false;
	this->mSelecting = true;
	this->update();
	e->accept();
}

void TerminalItem::mouseMoveEvent(QMouseEvent* e) {
	if (this->forwardMouse(e, false, true)) { e->accept(); return; }
	if (!this->mSelecting) return;
	this->mSelHead = this->posFromPoint(e->position());
	this->mHasSelection = !(this->mSelHead == this->mSelAnchor);
	this->update();
	e->accept();
}

void TerminalItem::mouseReleaseEvent(QMouseEvent* e) {
	if (this->forwardMouse(e, false, false)) { e->accept(); return; }
	if (e->button() != Qt::LeftButton) return;
	this->mSelecting = false;
	if (this->mHasSelection) QGuiApplication::clipboard()->setText(this->selectedText(), QClipboard::Selection);
	e->accept();
}

void TerminalItem::mouseDoubleClickEvent(QMouseEvent* e) {
	if (this->forwardMouse(e, true, false)) { e->accept(); return; }
	if (e->button() != Qt::LeftButton) return;

	const auto p = this->posFromPoint(e->position());
	auto wordAt = [&](int col) {
		const auto cell = this->cellAtAbs(p.line, col);
		auto t = cellText(cell);
		if (cell.chars[0] == WideTail) t = QStringLiteral("x");
		return isWordChar(t);
	};

	int start = p.col;
	int end = p.col;
	if (wordAt(p.col)) {
		while (start > 0 && wordAt(start - 1)) start--;
		while (end < this->mCols - 1 && wordAt(end + 1)) end++;
	}
	this->mSelAnchor = {p.line, start};
	this->mSelHead = {p.line, end};
	this->mHasSelection = true;
	this->mSelecting = false;
	gLastDoubleClick.start();
	QGuiApplication::clipboard()->setText(this->selectedText(), QClipboard::Selection);
	this->update();
	e->accept();
}

void TerminalItem::hoverMoveEvent(QHoverEvent* e) {
	if (this->mMouseMode < VTERM_PROP_MOUSE_MOVE) { e->ignore(); return; }
	const auto p = this->posFromPoint(e->position());
	vterm_mouse_move(this->mVt, static_cast<int>(p.line - this->mSbTotal), p.col, static_cast<VTermModifier>(vtermMods(e->modifiers())));
}

void TerminalItem::wheelEvent(QWheelEvent* e) {
	this->mWheelAccum += e->angleDelta().y();
	const int steps = this->mWheelAccum / 120;
	if (steps == 0) { e->accept(); return; }
	this->mWheelAccum -= steps * 120;

	const bool force = e->modifiers() & Qt::ShiftModifier;
	if (this->mMouseMode != VTERM_PROP_MOUSE_NONE && !force) {
		const auto p = this->posFromPoint(e->position());
		const auto mods = static_cast<VTermModifier>(vtermMods(e->modifiers()));
		vterm_mouse_move(this->mVt, static_cast<int>(p.line - this->mSbTotal), p.col, mods);
		for (int i = 0; i < std::abs(steps); i++) vterm_mouse_button(this->mVt, steps > 0 ? 4 : 5, true, mods);
	} else if (this->mAltScreen && !force) {
		// Full-screen apps without mouse support: wheel acts like the arrow keys.
		for (int i = 0; i < std::abs(steps) * WheelLines; i++) {
			vterm_keyboard_key(this->mVt, steps > 0 ? VTERM_KEY_UP : VTERM_KEY_DOWN, VTERM_MOD_NONE);
		}
	} else {
		this->setScrollOffset(this->mScrollOffset + steps * WheelLines);
		emit this->scrolledByUser();
	}
	e->accept();
}
