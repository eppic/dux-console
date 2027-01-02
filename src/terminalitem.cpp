#include "terminalitem.hpp"

#include <algorithm>
#include <cmath>
#include <climits>
#include <csignal>
#include <cstring>
#include <span>
#include <utility>

#include <QCursor>
#include <QDebug>
#include <QDesktopServices>
#include <QDir>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QFontMetricsF>
#include <QGuiApplication>
#include <QKeyEvent>
#include <QMimeData>
#include <QOpenGLContext>
#include <QOpenGLFunctions>
#include <QPainter>
#include <QPainterPath>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QStyleHints>
#include <QThread>

#include "boxdrawing.hpp"
#include "clipboardcache.hpp"
#include "contrast.hpp"
#include "images.hpp"
#include "places.hpp"
#include "programs.hpp"
#include "commandline.hpp"
#include "links.hpp"
#include "localfile.hpp"

namespace {

constexpr int BlinkMs = 530;
constexpr int WheelLines = 3;
constexpr int SearchRefreshMs = 150;
// Full-screen programs draw over what was found, and a screen is read quickly.
constexpr int ScreenSearchRefreshMs = 30;
constexpr int MaxMatches = 100000;
constexpr int MarkResolution = 1024; // marks closer than this part of the bar are one
constexpr int MaxLinkRows = 20;       // how far up and down a link is followed across wrapped rows

constexpr int StartFallbackMs = 1000;
constexpr int HoldTimeoutMs = 1000; // a program that holds the screen longer than this lost track of it
constexpr int BellIntervalMs = 100;
// A shell that fails within this time never came up (Ghostty: 250 ms; the end is noticed up to 200 ms late).
constexpr int ShellFailureMs = 450;
constexpr int FileNamesMs = 1000;     // how long a name in the text counts as a file, or not, without looking
constexpr int AttentionDelayMs = 500;
constexpr int ProgressTimeoutMs = 15000; // without a new report the program is taken for gone, like Ghostty does
constexpr int ProgramDelayMs = 400; // on top of the check after output: commands that end at once show no icon
constexpr int DirectoryCheckMs = 300; // after output, before the working directory is read again
// Set on a window once it was shown: terminals added to it later start right away.
constexpr const char* WindowShownProperty = "duxConsoleShown";
constexpr const char* TermName = "xterm-256color"; // $TERM, and the answer to XTGETTCAP "TN"
constexpr int MiddleScrollMs = 16;
constexpr int AnimationMinMs = 10; // between two frames of an animated image
constexpr qreal MiddleScrollStill = 15; // px around the start where the view stands still
constexpr int AutoscrollMs = 50;      // one row per tick near the edge, faster further out

// Event times for the selection gesture, which counts double and triple clicks by them.
uint64_t monotonicNs() {
	static QElapsedTimer clock; // NOLINT: UI-thread only
	if (!clock.isValid()) clock.start();
	return static_cast<uint64_t>(clock.nsecsElapsed());
}

// Double click stops a word at these (and at empty cells).
constexpr uint32_t WordBoundaries[] = {0, ' ', '\t', 0xa0, '\'', '"', '`', '|', '(', ')', '[', ']', '{', '}', '<', '>', ',', ';'};

GhosttyColorRgb toRgb(const QColor& c) {
	return {static_cast<uint8_t>(c.red()), static_cast<uint8_t>(c.green()), static_cast<uint8_t>(c.blue())};
}

QColor fromRgb(GhosttyColorRgb c) {
	return {c.r, c.g, c.b};
}

QColor mix(const QColor& a, const QColor& b, qreal t) {
	return QColor::fromRgbF(
	    static_cast<float>(a.redF() + (b.redF() - a.redF()) * t),
	    static_cast<float>(a.greenF() + (b.greenF() - a.greenF()) * t),
	    static_cast<float>(a.blueF() + (b.blueF() - a.blueF()) * t));
}

GhosttyColorScheme schemeOf(const QColor& background) {
	const auto luminance = 0.299 * background.redF() + 0.587 * background.greenF() + 0.114 * background.blueF();
	return luminance > 0.5 ? GHOSTTY_COLOR_SCHEME_LIGHT : GHOSTTY_COLOR_SCHEME_DARK;
}

GhosttyMods modsOf(Qt::KeyboardModifiers m) {
	GhosttyMods mods = 0;
	if (m & Qt::ShiftModifier) mods |= GHOSTTY_MODS_SHIFT;
	if (m & Qt::ControlModifier) mods |= GHOSTTY_MODS_CTRL;
	if (m & Qt::AltModifier) mods |= GHOSTTY_MODS_ALT;
	if (m & Qt::MetaModifier) mods |= GHOSTTY_MODS_SUPER;
	return mods;
}

// Qt key to the W3C key code the encoder works with, and the character the key types without Shift.
struct KeyInfo {
	GhosttyKey key = GHOSTTY_KEY_UNIDENTIFIED;
	uint32_t unshifted = 0;
};

KeyInfo keyInfo(int key, bool keypad) {
	if (key >= Qt::Key_A && key <= Qt::Key_Z) {
		return {static_cast<GhosttyKey>(GHOSTTY_KEY_A + (key - Qt::Key_A)), static_cast<uint32_t>('a' + (key - Qt::Key_A))};
	}
	if (key >= Qt::Key_0 && key <= Qt::Key_9) {
		const auto base = keypad ? GHOSTTY_KEY_NUMPAD_0 : GHOSTTY_KEY_DIGIT_0;
		return {static_cast<GhosttyKey>(base + (key - Qt::Key_0)), static_cast<uint32_t>('0' + (key - Qt::Key_0))};
	}
	if (key >= Qt::Key_F1 && key <= Qt::Key_F25) {
		return {static_cast<GhosttyKey>(GHOSTTY_KEY_F1 + (key - Qt::Key_F1)), 0};
	}
	switch (key) {
	case Qt::Key_Return: return {GHOSTTY_KEY_ENTER, '\r'};
	case Qt::Key_Enter: return {keypad ? GHOSTTY_KEY_NUMPAD_ENTER : GHOSTTY_KEY_ENTER, '\r'};
	case Qt::Key_Tab:
	case Qt::Key_Backtab: return {GHOSTTY_KEY_TAB, '\t'};
	case Qt::Key_Backspace: return {GHOSTTY_KEY_BACKSPACE, 0x7f};
	case Qt::Key_Escape: return {GHOSTTY_KEY_ESCAPE, 0x1b};
	case Qt::Key_Space: return {GHOSTTY_KEY_SPACE, ' '};
	case Qt::Key_Up: return {GHOSTTY_KEY_ARROW_UP, 0};
	case Qt::Key_Down: return {GHOSTTY_KEY_ARROW_DOWN, 0};
	case Qt::Key_Left: return {GHOSTTY_KEY_ARROW_LEFT, 0};
	case Qt::Key_Right: return {GHOSTTY_KEY_ARROW_RIGHT, 0};
	case Qt::Key_Insert: return {GHOSTTY_KEY_INSERT, 0};
	case Qt::Key_Delete: return {GHOSTTY_KEY_DELETE, 0};
	case Qt::Key_Home: return {GHOSTTY_KEY_HOME, 0};
	case Qt::Key_End: return {GHOSTTY_KEY_END, 0};
	case Qt::Key_PageUp: return {GHOSTTY_KEY_PAGE_UP, 0};
	case Qt::Key_PageDown: return {GHOSTTY_KEY_PAGE_DOWN, 0};
	case Qt::Key_Minus: return {keypad ? GHOSTTY_KEY_NUMPAD_SUBTRACT : GHOSTTY_KEY_MINUS, '-'};
	case Qt::Key_Plus: return {keypad ? GHOSTTY_KEY_NUMPAD_ADD : GHOSTTY_KEY_UNIDENTIFIED, '+'};
	case Qt::Key_Asterisk: return {keypad ? GHOSTTY_KEY_NUMPAD_MULTIPLY : GHOSTTY_KEY_UNIDENTIFIED, '*'};
	case Qt::Key_Slash: return {keypad ? GHOSTTY_KEY_NUMPAD_DIVIDE : GHOSTTY_KEY_SLASH, '/'};
	case Qt::Key_Period: return {keypad ? GHOSTTY_KEY_NUMPAD_DECIMAL : GHOSTTY_KEY_PERIOD, '.'};
	case Qt::Key_Equal: return {GHOSTTY_KEY_EQUAL, '='};
	case Qt::Key_BracketLeft: return {GHOSTTY_KEY_BRACKET_LEFT, '['};
	case Qt::Key_BracketRight: return {GHOSTTY_KEY_BRACKET_RIGHT, ']'};
	case Qt::Key_Backslash: return {GHOSTTY_KEY_BACKSLASH, '\\'};
	case Qt::Key_Semicolon: return {GHOSTTY_KEY_SEMICOLON, ';'};
	case Qt::Key_Apostrophe: return {GHOSTTY_KEY_QUOTE, '\''};
	case Qt::Key_Comma: return {GHOSTTY_KEY_COMMA, ','};
	case Qt::Key_QuoteLeft: return {GHOSTTY_KEY_BACKQUOTE, '`'};
	default: return {};
	}
}

// The pointer shapes of OSC 22 (the CSS names); the nearest one where Qt has none.
Qt::CursorShape cursorShape(GhosttyMouseShape shape) {
	switch (shape) {
	case GHOSTTY_MOUSE_SHAPE_DEFAULT:
	case GHOSTTY_MOUSE_SHAPE_CONTEXT_MENU: return Qt::ArrowCursor;
	case GHOSTTY_MOUSE_SHAPE_HELP: return Qt::WhatsThisCursor;
	case GHOSTTY_MOUSE_SHAPE_POINTER: return Qt::PointingHandCursor;
	case GHOSTTY_MOUSE_SHAPE_PROGRESS: return Qt::BusyCursor;
	case GHOSTTY_MOUSE_SHAPE_WAIT: return Qt::WaitCursor;
	case GHOSTTY_MOUSE_SHAPE_CELL:
	case GHOSTTY_MOUSE_SHAPE_CROSSHAIR:
	case GHOSTTY_MOUSE_SHAPE_ZOOM_IN:
	case GHOSTTY_MOUSE_SHAPE_ZOOM_OUT: return Qt::CrossCursor;
	case GHOSTTY_MOUSE_SHAPE_ALIAS: return Qt::DragLinkCursor;
	case GHOSTTY_MOUSE_SHAPE_COPY: return Qt::DragCopyCursor;
	case GHOSTTY_MOUSE_SHAPE_MOVE:
	case GHOSTTY_MOUSE_SHAPE_ALL_SCROLL: return Qt::SizeAllCursor;
	case GHOSTTY_MOUSE_SHAPE_NO_DROP:
	case GHOSTTY_MOUSE_SHAPE_NOT_ALLOWED: return Qt::ForbiddenCursor;
	case GHOSTTY_MOUSE_SHAPE_GRAB: return Qt::OpenHandCursor;
	case GHOSTTY_MOUSE_SHAPE_GRABBING: return Qt::ClosedHandCursor;
	case GHOSTTY_MOUSE_SHAPE_COL_RESIZE: return Qt::SplitHCursor;
	case GHOSTTY_MOUSE_SHAPE_ROW_RESIZE: return Qt::SplitVCursor;
	case GHOSTTY_MOUSE_SHAPE_N_RESIZE:
	case GHOSTTY_MOUSE_SHAPE_S_RESIZE:
	case GHOSTTY_MOUSE_SHAPE_NS_RESIZE: return Qt::SizeVerCursor;
	case GHOSTTY_MOUSE_SHAPE_E_RESIZE:
	case GHOSTTY_MOUSE_SHAPE_W_RESIZE:
	case GHOSTTY_MOUSE_SHAPE_EW_RESIZE: return Qt::SizeHorCursor;
	case GHOSTTY_MOUSE_SHAPE_NE_RESIZE:
	case GHOSTTY_MOUSE_SHAPE_SW_RESIZE:
	case GHOSTTY_MOUSE_SHAPE_NESW_RESIZE: return Qt::SizeBDiagCursor;
	case GHOSTTY_MOUSE_SHAPE_NW_RESIZE:
	case GHOSTTY_MOUSE_SHAPE_SE_RESIZE:
	case GHOSTTY_MOUSE_SHAPE_NWSE_RESIZE: return Qt::SizeFDiagCursor;
	default: return Qt::IBeamCursor; // text, vertical-text
	}
}

bool isModifierKey(int key) {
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
	case Qt::Key_ScrollLock: return true;
	default: return false;
	}
}

const QStringList& knownShells() {
	static const QStringList shells = {"bash", "zsh", "fish", "nu", "elvish", "xonsh", "ksh", "mksh", "tcsh", "dash", "sh"};
	return shells;
}

// A shell to type in, not one that runs a script or a -c command.
bool isInteractiveShell(const QString& program, const QStringList& args) {
	if (!knownShells().contains(program.section('/', -1))) return false;
	return std::all_of(args.begin(), args.end(), [](const QString& a) {
		return a.startsWith('-') && (a.startsWith(QLatin1String("--")) ? !a.startsWith(QLatin1String("--command")) : !a.contains('c'));
	});
}

// The same for a running process. Programs like nix-shell name a startup file or say -i.
bool isInteractiveShell(pid_t pid) {
	const auto proc = QStringLiteral("/proc/%1/").arg(pid);
	const auto program = QFileInfo(QFileInfo(proc + QStringLiteral("exe")).symLinkTarget()).fileName();
	if (!knownShells().contains(program)) return false;
	QFile file(proc + QStringLiteral("cmdline"));
	if (!file.open(QFile::ReadOnly)) return false;
	auto args = QString::fromLocal8Bit(file.readAll()).split(QChar('\0'));
	args.removeFirst();
	if (!args.isEmpty()) args.removeLast(); // it ends with a NUL
	if (!args.isEmpty() && QStringList {"-i", "--rcfile", "--init-file"}.contains(args.first())) return !args.contains(QLatin1String("-c"));
	return isInteractiveShell(program, args);
}

QString& shellIntegrationDir() {
	static QString dir;
	return dir;
}

QString fromGhostty(GhosttyString s) {
	return QString::fromUtf8(reinterpret_cast<const char*>(s.ptr), static_cast<qsizetype>(s.len));
}

GhosttyString toGhostty(const QByteArray& bytes) {
	return {reinterpret_cast<const uint8_t*>(bytes.constData()), static_cast<size_t>(bytes.size())};
}

// text/plain, with or without a charset.
bool isPlainText(GhosttyString mime) {
	return fromGhostty(mime).section(';', 0, 0).trimmed().compare(QLatin1String("text/plain"), Qt::CaseInsensitive) == 0;
}

QClipboard::Mode clipboardMode(GhosttyClipboardLocation location) {
	return location == GHOSTTY_CLIPBOARD_LOCATION_STANDARD ? QClipboard::Clipboard : QClipboard::Selection;
}

GhosttyPoint point(GhosttyPointTag tag, int x, int y) {
	GhosttyPoint p {};
	p.tag = tag;
	p.value.coordinate.x = static_cast<uint16_t>(std::max(0, x));
	p.value.coordinate.y = static_cast<uint32_t>(std::max(0, y));
	return p;
}

// Whether the current OpenGL context runs on the processor.
bool emulatedOpenGl() {
	auto* context = QOpenGLContext::currentContext();
	if (!context) return false;
	const QByteArray renderer(reinterpret_cast<const char*>(context->functions()->glGetString(GL_RENDERER)));
	return renderer.contains("llvmpipe") || renderer.contains("softpipe") || renderer.contains("swrast");
}

// The outlined lock of the Material icons, on their 24x24 grid.
constexpr QRectF LockBounds {4, 1, 16, 21};

QPainterPath lockShape() {
	QPainterPath path; // odd-even: the inner shapes are holes, the keyhole is filled again
	path.addRoundedRect(QRectF(4, 8, 16, 14), 2, 2);
	path.addRect(QRectF(6, 10, 12, 10));
	path.addEllipse(QPointF(12, 15), 2, 2);
	path.moveTo(7, 8);
	path.lineTo(7, 6);
	path.arcTo(QRectF(7, 1, 10, 10), 180, -180);
	path.lineTo(17, 8);
	path.lineTo(15, 8);
	path.lineTo(15, 6);
	path.arcTo(QRectF(9, 3, 6, 6), 0, 180);
	path.lineTo(9, 8);
	path.closeSubpath();
	return path;
}

template <typename Fn>
const void* callback(Fn fn) {
	return reinterpret_cast<const void*>(fn); // NOLINT: the C API takes callbacks as void pointers
}

} // namespace

TerminalItem::TerminalItem(QQuickItem* parent): QQuickPaintedItem(parent) {
	this->setAcceptedMouseButtons(Qt::AllButtons);
	this->setAcceptHoverEvents(true);
	this->setActiveFocusOnTab(true);
	this->setFlag(ItemIsFocusScope, false);
	this->setFlag(ItemAcceptsInputMethod, false);
	this->setFlag(ItemAcceptsDrops, true);
	this->setRenderTarget(QQuickPaintedItem::FramebufferObject);
	this->setCursor(QCursor(this->mPointerShape));
	QObject::connect(this, &TerminalItem::linkUnderlineAllChanged, this, &TerminalItem::updateHoveredLink);

	images::installPngDecoder();
	ghostty_terminal_new(nullptr, &this->mTerm, static_cast<uint16_t>(this->mCols), static_cast<uint16_t>(this->mRows));
	ghostty_terminal_set(this->mTerm, GHOSTTY_TERMINAL_OPT_USERDATA, this);
	ghostty_terminal_set(this->mTerm, GHOSTTY_TERMINAL_OPT_WRITE_PTY, callback(&TerminalItem::cbWritePty));
	ghostty_terminal_set(this->mTerm, GHOSTTY_TERMINAL_OPT_BELL, callback(&TerminalItem::cbBell));
	ghostty_terminal_set(this->mTerm, GHOSTTY_TERMINAL_OPT_SEMANTIC_PROMPT, callback(&TerminalItem::cbSemanticPrompt));
	ghostty_terminal_set(this->mTerm, GHOSTTY_TERMINAL_OPT_DESKTOP_NOTIFICATION, callback(&TerminalItem::cbNotification));
	ghostty_terminal_set(this->mTerm, GHOSTTY_TERMINAL_OPT_PROGRAM_STATUS, callback(&TerminalItem::cbProgramStatus));
	ghostty_terminal_set(this->mTerm, GHOSTTY_TERMINAL_OPT_PROGRESS_REPORT, callback(&TerminalItem::cbProgress));
	ghostty_terminal_set(this->mTerm, GHOSTTY_TERMINAL_OPT_TITLE_CHANGED, callback(&TerminalItem::cbTitleChanged));
	ghostty_terminal_set(this->mTerm, GHOSTTY_TERMINAL_OPT_SIZE, callback(&TerminalItem::cbSize));
	ghostty_terminal_set(this->mTerm, GHOSTTY_TERMINAL_OPT_RENDER_HOLD, callback(&TerminalItem::cbRenderHold));
	ghostty_terminal_set(this->mTerm, GHOSTTY_TERMINAL_OPT_COLOR_SCHEME, callback(&TerminalItem::cbColorScheme));
	const GhosttyString termName {reinterpret_cast<const uint8_t*>(TermName), std::strlen(TermName)};
	ghostty_terminal_set(this->mTerm, GHOSTTY_TERMINAL_OPT_TERMINFO_NAME, &termName);
	ghostty_terminal_get(this->mTerm, GHOSTTY_TERMINAL_DATA_COLOR_PALETTE_DEFAULT, this->mBasePalette);

	ghostty_render_state_new(nullptr, &this->mRender);
	ghostty_render_state_row_iterator_new(nullptr, &this->mRowIter);
	ghostty_render_state_row_cells_new(nullptr, &this->mRowCells);
	ghostty_key_encoder_new(nullptr, &this->mKeyEncoder);
	ghostty_key_event_new(nullptr, &this->mKeyEvent);
	ghostty_mouse_encoder_new(nullptr, &this->mMouseEncoder);
	ghostty_mouse_event_new(nullptr, &this->mMouseEvent);
	const bool trackLastCell = true; // motion reports only when the pointer enters another cell
	ghostty_mouse_encoder_set(this->mMouseEncoder, GHOSTTY_MOUSE_ENCODER_OPT_TRACK_LAST_CELL, &trackLastCell);
	ghostty_formatter_terminal_new(nullptr, &this->mFormatter, this->mTerm);
	const bool unwrap = true; // a long line the terminal wrapped is copied as one line
	ghostty_formatter_set(this->mFormatter, GHOSTTY_FORMATTER_OPT_UNWRAP, &unwrap);

	ghostty_selection_gesture_new(nullptr, &this->mGesture);
	ghostty_selection_gesture_event_new(nullptr, &this->mPressEvent, GHOSTTY_SELECTION_GESTURE_EVENT_TYPE_PRESS);
	ghostty_selection_gesture_event_new(nullptr, &this->mReleaseEvent, GHOSTTY_SELECTION_GESTURE_EVENT_TYPE_RELEASE);
	ghostty_selection_gesture_event_new(nullptr, &this->mDragEvent, GHOSTTY_SELECTION_GESTURE_EVENT_TYPE_DRAG);
	ghostty_selection_gesture_event_new(nullptr, &this->mTickEvent, GHOSTTY_SELECTION_GESTURE_EVENT_TYPE_AUTOSCROLL_TICK);
	const GhosttyCodepoints boundaries {WordBoundaries, std::size(WordBoundaries)};
	for (auto* event: {this->mPressEvent, this->mDragEvent, this->mTickEvent}) {
		ghostty_selection_gesture_event_set(event, GHOSTTY_SELECTION_GESTURE_EVENT_OPT_WORD_BOUNDARY_CODEPOINTS, &boundaries);
	}
	this->mStartFallback.setSingleShot(true);
	this->mStartFallback.setInterval(StartFallbackMs);
	QObject::connect(&this->mStartFallback, &QTimer::timeout, this, [this] { this->ensureStarted(true); });
	this->mCompress.setSingleShot(true);
	QObject::connect(&this->mCompress, &QTimer::timeout, this, &TerminalItem::compressStep);
	this->mHoldTimeout.setSingleShot(true);
	this->mHoldTimeout.setInterval(HoldTimeoutMs);
	QObject::connect(&this->mHoldTimeout, &QTimer::timeout, this, &TerminalItem::onHoldTimeout);
	this->mAttention.setSingleShot(true);
	this->mAttention.setInterval(AttentionDelayMs);
	QObject::connect(&this->mAttention, &QTimer::timeout, this, [this] {
		if (this->mStatus.attention.isEmpty() || this->mStatus.serial <= this->mStatusTold) return;
		this->mStatusTold = this->mStatus.serial;
		emit this->attentionRequested(this->mStatus.attention, this->mStatus.kind, this->mStatus.text);
	});
	this->mProgressTimeout.setSingleShot(true);
	this->mProgressTimeout.setInterval(ProgressTimeoutMs);
	QObject::connect(&this->mProgressTimeout, &QTimer::timeout, this, [this] { this->setProgress({GHOSTTY_TERMINAL_PROGRESS_STATE_REMOVE, -1}); });
	this->mDirectoryCheck.setSingleShot(true);
	this->mDirectoryCheck.setInterval(DirectoryCheckMs);
	QObject::connect(&this->mDirectoryCheck, &QTimer::timeout, this, &TerminalItem::checkDirectory);
	QObject::connect(&this->mDirectoryCheck, &QTimer::timeout, this, &TerminalItem::checkProgram);
	this->mProgramDelay.setSingleShot(true);
	this->mProgramDelay.setInterval(ProgramDelayMs);
	QObject::connect(&this->mProgramDelay, &QTimer::timeout, this, [this] {
		if (this->runningProgram() == this->mNextProgram) this->setProgram(this->mNextProgram);
		else this->checkProgram();
	});
	this->mAutoscroll.setInterval(AutoscrollMs);
	QObject::connect(&this->mAutoscroll, &QTimer::timeout, this, &TerminalItem::autoscrollTick);

	this->mMiddleScroll.setInterval(MiddleScrollMs);
	this->mMiddleScroll.setTimerType(Qt::PreciseTimer);
	QObject::connect(&this->mMiddleScroll, &QTimer::timeout, this, &TerminalItem::middleScrollTick);

	this->mAnimation.setSingleShot(true);
	this->mAnimation.setTimerType(Qt::PreciseTimer);
	QObject::connect(&this->mAnimation, &QTimer::timeout, this, [this] { this->update(); });

	this->applyScrollbackLimit();
	this->applyImageOptions();
	this->applyProgramClipboard();
	this->applyColors();
	this->applyCursorDefaults();
	this->updateFont();

	this->mPty.setSink([this](const char* data, size_t len) { this->onPtyOutput(data, len); });
	QObject::connect(&this->mPty, &Pty::finished, this, &TerminalItem::onPtyFinished);
	QObject::connect(&this->mPty, &Pty::passwordInputChanged, this, [this] {
		this->update();
		emit this->passwordInputChanged();
	});

	this->mBlinkTimer.setInterval(BlinkMs);
	QObject::connect(&this->mBlinkTimer, &QTimer::timeout, this, [this] {
		if (this->mCursorBlinking && this->hasActiveFocus()) {
			this->mBlinkOn = !this->mBlinkOn;
			this->update();
		} else if (!this->mBlinkOn) {
			this->mBlinkOn = true;
			this->update();
		}
	});
	this->mBlinkTimer.start();

	// New output while searching: the matches follow, a few times a second at most.
	this->mSearchRefresh.setSingleShot(true);
	QObject::connect(&this->mSearchRefresh, &QTimer::timeout, this, [this] { this->runSearch(true); });
}

TerminalItem::~TerminalItem() {
	this->mPty.disconnect(this);
	this->mPty.stopReading(); // nothing touches the terminal from the reader after this
	this->mPty.hangup();
	ghostty_tracked_grid_ref_free(this->mAnchor);
	ghostty_tracked_grid_ref_free(this->mSearchAnchor);
	ghostty_selection_gesture_event_free(this->mPressEvent);
	ghostty_selection_gesture_event_free(this->mReleaseEvent);
	ghostty_selection_gesture_event_free(this->mDragEvent);
	ghostty_selection_gesture_event_free(this->mTickEvent);
	ghostty_selection_gesture_free(this->mGesture, this->mTerm);
	ghostty_formatter_free(this->mFormatter);
	ghostty_mouse_event_free(this->mMouseEvent);
	ghostty_mouse_encoder_free(this->mMouseEncoder);
	ghostty_key_event_free(this->mKeyEvent);
	ghostty_key_encoder_free(this->mKeyEncoder);
	ghostty_render_state_row_cells_free(this->mRowCells);
	ghostty_render_state_row_iterator_free(this->mRowIter);
	ghostty_render_state_free(this->mRender);
	ghostty_terminal_free(this->mTerm);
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
	this->applyCursorDefaults();
	emit this->cursorStyleChanged();
}

void TerminalItem::setCursorBlink(bool v) {
	if (v == this->mCursorBlink) return;
	this->mCursorBlink = v;
	this->applyCursorDefaults();
	emit this->cursorBlinkChanged();
}

void TerminalItem::setScrollbackLines(int v) {
	v = std::max(0, v);
	if (v == this->mScrollbackMax) return;
	this->mScrollbackMax = v;
	this->applyScrollbackLimit();
	this->setScrollOffset(this->scrollOffset());
	this->refreshScrollState();
	emit this->scrollbackLinesChanged();
}

void TerminalItem::setScrollbackMemory(int v) {
	v = std::max(0, v);
	if (v == this->mScrollbackMemory) return;
	this->mScrollbackMemory = v;
	this->applyScrollbackLimit();
	this->setScrollOffset(this->scrollOffset());
	this->refreshScrollState();
	emit this->scrollbackMemoryChanged();
}

void TerminalItem::setImageMemory(int v) {
	v = std::max(0, v);
	if (v == this->mImageMemory) return;
	this->mImageMemory = v;
	this->applyImageOptions();
	this->update();
	emit this->imageMemoryChanged();
}

// Programs may also hand over images as a file or shared memory, which is much faster than through
// the terminal (as Ghostty). Temporary files are deleted after reading, so only in the one folder.
void TerminalItem::applyImageOptions() {
	const auto lock = this->lockTerminal();
	const uint64_t bytes = static_cast<uint64_t>(this->mImageMemory) * 1000 * 1000;
	ghostty_terminal_set(this->mTerm, GHOSTTY_TERMINAL_OPT_KITTY_IMAGE_STORAGE_LIMIT, &bytes);
	const bool on = true;
	ghostty_terminal_set(this->mTerm, GHOSTTY_TERMINAL_OPT_KITTY_IMAGE_MEDIUM_FILE, &on);
	ghostty_terminal_set(this->mTerm, GHOSTTY_TERMINAL_OPT_KITTY_IMAGE_MEDIUM_SHARED_MEM, &on);
	const auto folder = QFile::encodeName(QDir::tempPath());
	const auto path = toGhostty(folder);
	ghostty_terminal_set(this->mTerm, GHOSTTY_TERMINAL_OPT_KITTY_IMAGE_MEDIUM_TEMP_FILE, &path);
}

uint64_t TerminalItem::memoryUsage() const {
	const auto lock = this->lockTerminal();
	auto usage = GHOSTTY_INIT_SIZED(GhosttyTerminalMemoryUsage);
	ghostty_terminal_get(this->mTerm, GHOSTTY_TERMINAL_DATA_MEMORY_USAGE, &usage);
	return usage.primary_resident_bytes + usage.alternate_resident_bytes;
}

void TerminalItem::compressStep() {
	// Never waits for the reader: when it is busy there is output, and this is not the time.
	const std::unique_lock lock(this->mTermLock, std::try_to_lock);
	if (!lock.owns_lock()) {
		this->historyUsed();
		return;
	}
	auto result = GHOSTTY_TERMINAL_COMPRESSION_RESULT_COMPLETE;
	if (ghostty_terminal_compress(this->mTerm, GHOSTTY_TERMINAL_COMPRESSION_MODE_INCREMENTAL, &result) == GHOSTTY_SUCCESS
	    && result == GHOSTTY_TERMINAL_COMPRESSION_RESULT_PENDING) {
		this->mCompress.start(CompressStepMs);
	}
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

void TerminalItem::setReservedRight(qreal v) {
	if (v == this->mReservedRight) return;
	this->mReservedRight = v;
	emit this->reservedRightChanged();
	this->recalcGrid();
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

void TerminalItem::setDrawBoxCharacters(bool v) {
	if (v == this->mDrawBoxCharacters) return;
	this->mDrawBoxCharacters = v;
	emit this->drawBoxCharactersChanged();
	this->update();
}

void TerminalItem::setLigatures(bool v) {
	if (v == this->mLigatures) return;
	this->mLigatures = v;
	emit this->ligaturesChanged();
	this->update();
}

void TerminalItem::setPasswordLock(bool v) {
	if (v == this->mPasswordLock) return;
	this->mPasswordLock = v;
	emit this->passwordLockChanged();
	this->update();
}

void TerminalItem::setMinimumContrast(qreal v) {
	if (v == this->mMinimumContrast) return;
	this->mMinimumContrast = v;
	emit this->minimumContrastChanged();
	this->update();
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

void TerminalItem::setMatchColor(const QColor& v) {
	if (v == this->mMatchColor) return;
	this->mMatchColor = v;
	emit this->colorsChanged();
	this->update();
}

void TerminalItem::setMatchTextColor(const QColor& v) {
	if (v == this->mMatchText) return;
	this->mMatchText = v;
	emit this->colorsChanged();
	this->update();
}

void TerminalItem::setCurrentMatchColor(const QColor& v) {
	if (v == this->mCurrentMatchColor) return;
	this->mCurrentMatchColor = v;
	emit this->colorsChanged();
	this->update();
}

void TerminalItem::setCurrentMatchTextColor(const QColor& v) {
	if (v == this->mCurrentMatchText) return;
	this->mCurrentMatchText = v;
	emit this->colorsChanged();
	this->update();
}

void TerminalItem::setPalette(const QVariantList& v) {
	this->mPaletteVar = v;
	this->applyColors();
}

void TerminalItem::setLinkClick(const QString& v) {
	if (v == this->mLinkClick) return;
	this->mLinkClick = v;
	emit this->linkClickChanged();
	this->updateHoveredLink();
}

void TerminalItem::setShellIntegrationDir(const QString& dir) { shellIntegrationDir() = dir; }

void TerminalItem::setShellIntegration(bool v) {
	if (v == this->mShellIntegration) return;
	this->mShellIntegration = v;
	emit this->shellIntegrationChanged();
}

void TerminalItem::setMouseShiftCapture(const QString& v) {
	if (v == this->mMouseShiftCapture) return;
	this->mMouseShiftCapture = v;
	emit this->mouseShiftCaptureChanged();
	this->updateHoveredLink();
}

void TerminalItem::setKeepOpen(const QString& v) {
	if (v == this->mKeepOpen) return;
	this->mKeepOpen = v;
	emit this->keepOpenChanged();
}

void TerminalItem::setProgramClipboard(const QString& v) {
	if (v == this->mProgramClipboard) return;
	this->mProgramClipboard = v;
	this->applyProgramClipboard();
	emit this->programClipboardChanged();
}

// Without a callback the terminal refuses by itself.
void TerminalItem::applyProgramClipboard() {
	const bool read = this->mProgramClipboard == QLatin1String("readWrite");
	const bool write = read || this->mProgramClipboard == QLatin1String("write");
	if (read) ClipboardCache::instance(); // starts following the clipboard
	const auto lock = this->lockTerminal();
	ghostty_terminal_set(this->mTerm, GHOSTTY_TERMINAL_OPT_CLIPBOARD_WRITE, write ? callback(&TerminalItem::cbClipboardWrite) : nullptr);
	ghostty_terminal_set(this->mTerm, GHOSTTY_TERMINAL_OPT_CLIPBOARD_READ, read ? callback(&TerminalItem::cbClipboardRead) : nullptr);
	// Programs look for the clipboard among the device attributes.
	ghostty_terminal_set(this->mTerm, GHOSTTY_TERMINAL_OPT_DEVICE_ATTRIBUTES, write ? callback(&TerminalItem::cbDeviceAttributes) : nullptr);
}

void TerminalItem::setArguments(const QStringList& v) {
	if (v == this->mArguments) return;
	this->mArguments = v;
	emit this->commandChanged();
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

// The colors set here are the defaults; programs can still change them with OSC sequences.
void TerminalItem::applyColors() {
	const auto lock = this->lockTerminal();
	const auto fg = toRgb(this->mForeground);
	const auto bg = toRgb(this->mBackground);
	const auto cursor = toRgb(this->mCursorColor);
	ghostty_terminal_set(this->mTerm, GHOSTTY_TERMINAL_OPT_COLOR_FOREGROUND, &fg);
	ghostty_terminal_set(this->mTerm, GHOSTTY_TERMINAL_OPT_COLOR_BACKGROUND, &bg);
	ghostty_terminal_set(this->mTerm, GHOSTTY_TERMINAL_OPT_COLOR_CURSOR, &cursor);

	GhosttyColorRgb palette[256];
	std::memcpy(palette, this->mBasePalette, sizeof(palette));
	for (int i = 0; i < 16 && i < this->mPaletteVar.size(); i++) {
		const auto c = this->mPaletteVar.at(i).value<QColor>();
		if (c.isValid()) palette[i] = toRgb(c);
	}
	ghostty_terminal_set(this->mTerm, GHOSTTY_TERMINAL_OPT_COLOR_PALETTE, palette);

	this->mColorScheme = schemeOf(this->mBackground);
	// Colors change one after the other: programs hear of it when all of them are in place.
	if (this->mColorScheme != this->mReportedScheme) QMetaObject::invokeMethod(this, &TerminalItem::reportColorScheme, Qt::QueuedConnection);

	emit this->colorsChanged();
	this->update();
}

void TerminalItem::reportColorScheme() {
	const auto lock = this->lockTerminal();
	if (this->mColorScheme == this->mReportedScheme) return;
	this->mReportedScheme = this->mColorScheme;
	if (!this->modeEnabled(GHOSTTY_MODE_REPORT_COLOR_SCHEME)) return;
	uint8_t buf[16];
	size_t written = 0;
	if (ghostty_color_scheme_report_encode(this->mColorScheme, buf, sizeof(buf), &written) == GHOSTTY_SUCCESS) {
		this->mPty.write(QByteArray(reinterpret_cast<const char*>(buf), static_cast<qsizetype>(written)));
	}
}

void TerminalItem::applyCursorDefaults() {
	const auto lock = this->lockTerminal();
	GhosttyCursorStyle style = GHOSTTY_CURSOR_STYLE_BLOCK;
	if (this->mCursorStyle == QLatin1String("bar")) style = GHOSTTY_CURSOR_STYLE_BAR;
	else if (this->mCursorStyle == QLatin1String("underline")) style = GHOSTTY_CURSOR_STYLE_UNDERLINE;
	ghostty_terminal_set(this->mTerm, GHOSTTY_TERMINAL_OPT_DEFAULT_CURSOR_STYLE, &style);
	const bool blink = this->mCursorBlink;
	ghostty_terminal_set(this->mTerm, GHOSTTY_TERMINAL_OPT_DEFAULT_CURSOR_BLINK, &blink);
	this->update();
}

void TerminalItem::applyScrollbackLimit() {
	const auto lock = this->lockTerminal();
	const auto lines = static_cast<size_t>(this->mScrollbackMax);
	ghostty_terminal_set(this->mTerm, GHOSTTY_TERMINAL_OPT_SCROLLBACK_MAX_LINES, &lines);
	const size_t bytes = this->mScrollbackMemory == 0 ? SIZE_MAX : static_cast<size_t>(this->mScrollbackMemory) * 1000 * 1000;
	ghostty_terminal_set(this->mTerm, GHOSTTY_TERMINAL_OPT_SCROLLBACK_MAX_BYTES, &bytes);
	this->mGeneration++;
}

void TerminalItem::updateFont() {
	this->mFont = QFont(this->mFontFamily.isEmpty() ? QStringLiteral("monospace") : this->mFontFamily);
	this->mFont.setStyleHint(QFont::Monospace);
	this->mFont.setFixedPitch(true);
	this->mFont.setKerning(false);
	this->mFont.setPointSizeF(this->mFontSize);

	const QFontMetricsF fm(this->mFont);
	auto lock = this->lockTerminal();
	this->mCellW = std::max(1.0, std::round(fm.horizontalAdvance(QLatin1Char('M'))));
	this->mCellH = std::max(1.0, std::ceil(fm.height()));
	this->mAscent = fm.ascent();
	{
		const std::lock_guard frame(this->mFrameLock);
		this->mFrameGlyphs.setFont(this->mFont);
	}
	lock.unlock();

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
	const int cols = std::clamp(static_cast<int>((this->width() - this->mReservedRight - 2.0 * this->mPaddingX) / this->mCellW), 2, 0xffff);
	const int rows = std::clamp(static_cast<int>((this->height() - 2.0 * this->mPaddingY) / this->mCellH), 1, 0xffff);
	const bool sizeChanged = cols != this->mCols || rows != this->mRows;
	const qreal scale = this->window() ? this->window()->effectiveDevicePixelRatio() : 1;
	const QSize pixels(std::max(1, qRound(this->mCellW * scale)), std::max(1, qRound(this->mCellH * scale)));
	const bool pixelsChanged = pixels != this->mCellPixels;

	auto lock = this->lockTerminal();
	this->mCellPixels = pixels;
	this->mScale = scale;
	this->mCols = cols;
	this->mRows = rows;
	// Also tells the terminal a new cell size after a font change. The primary screen re-wraps long lines.
	this->mWriter.resize(this->mTerm, static_cast<uint16_t>(cols), static_cast<uint16_t>(rows),
	    static_cast<uint32_t>(pixels.width()), static_cast<uint32_t>(pixels.height()));
	lock.unlock();
	if (sizeChanged || pixelsChanged) this->resizePty();
	if (!sizeChanged) return;

	this->setScrollOffset(this->scrollOffset());
	this->refreshScrollState();
	// Long lines were wrapped anew: the matches are found again right away.
	this->mGeneration++;
	if (!this->mSearchQuery.isEmpty()) this->runSearch(true);
	if (this->mPointerInside) this->updateHoveredLink();
	emit this->gridChanged();
	this->update();
}

void TerminalItem::resizePty() {
	// The cells only, without the padding: programs divide this by columns and rows.
	this->mPty.resize(this->mCols, this->mRows, std::min(0xffff, this->mCols * this->mCellPixels.width()),
	    std::min(0xffff, this->mRows * this->mCellPixels.height()));
}

void TerminalItem::start() {
	this->ensureStarted(true);
}

bool TerminalItem::windowShown() const {
	const auto* window = this->window();
	return window && (window->isExposed() || window->property(WindowShownProperty).toBool());
}

void TerminalItem::itemChange(ItemChange change, const ItemChangeData& value) {
	QQuickPaintedItem::itemChange(change, value);
	if (change == ItemDevicePixelRatioHasChanged) this->recalcGrid(); // on another monitor, say
	if (change != ItemSceneChange) return;
	if (this->mWatchedWindow) this->mWatchedWindow->removeEventFilter(this);
	this->mWatchedWindow = value.window;
	if (this->mWatchedWindow) this->mWatchedWindow->installEventFilter(this);
	if (this->mWatchedWindow) this->recalcGrid();
	this->ensureStarted();
}

// The window's first expose: it has its real size now. Ctrl coming up anywhere in the window
// (the keyboard may be on its way to another tab's terminal) ends Ctrl+Tab through recent tabs.
bool TerminalItem::eventFilter(QObject* watched, QEvent* event) {
	if (event->type() == QEvent::KeyRelease && watched == this->mWatchedWindow
	    && static_cast<QKeyEvent*>(event)->key() == Qt::Key_Control) {
		emit this->controlReleased();
	}
	if (!this->mStarted && event->type() == QEvent::Expose && watched == this->mWatchedWindow && this->mWatchedWindow->isExposed()) {
		this->mWatchedWindow->setProperty(WindowShownProperty, true);
		QMetaObject::invokeMethod(this, [this] { this->ensureStarted(); }, Qt::QueuedConnection);
	}
	return QQuickPaintedItem::eventFilter(watched, event);
}

QString TerminalItem::startDirectory() const {
	const auto& cwd = this->mWorkingDirectory;
	if (cwd.isEmpty() || cwd == QLatin1String("home")) return QDir::homePath();
	if (cwd == QLatin1String("inherit")) return {};
	if (cwd.startsWith(QLatin1String("~/"))) return QDir::homePath() + cwd.mid(1);
	return cwd;
}

void TerminalItem::ensureStarted(bool force) {
	if (this->mStarted || !this->mComplete || this->width() <= 0 || this->height() <= 0) return;
	if (!force && !this->windowShown()) {
		if (!this->mStartFallback.isActive()) this->mStartFallback.start();
		return;
	}
	this->mStarted = true;
	this->mStartFallback.stop();

	QString program;
	QStringList args;
	if (!this->mArguments.isEmpty()) {
		program = this->mArguments.first();
		args = this->mArguments.mid(1);
	} else if (!this->mCommand.isEmpty()) {
		if (auto parts = splitCommandLine(this->mCommand); !parts) {
			qWarning() << "command has a quote that is not closed, starting the shell instead:" << this->mCommand;
		} else if (!parts->isEmpty()) {
			program = parts->takeFirst();
			args = *parts;
		}
	}
	const bool defaultShell = program.isEmpty();
	if (defaultShell) {
		program = qEnvironmentVariable("SHELL");
		if (program.isEmpty()) program = QStringLiteral("/bin/sh");
	}

	const auto cwd = this->startDirectory();
	// Known before the first output, so that the icon does not change right away.
	this->updatePlace(QFileInfo(cwd.isEmpty() ? QDir::currentPath() : cwd).canonicalFilePath());

	QStringList env = {
	    QStringLiteral("TERM=") + QLatin1String(TermName),
	    QStringLiteral("COLORTERM=truecolor"),
	    QStringLiteral("TERM_PROGRAM=dux-console"),
	};

	this->mProgram = program;
	this->mInteractiveShell = defaultShell || isInteractiveShell(program, args);
	this->addShellIntegration(program, args, env);
	this->mRuntime.start();
	if (this->mPty.start(program, args, cwd, env, this->mCols, this->mRows)) {
		this->resizePty();
		this->mProgramDelay.start(); // a program started right away may print nothing for long
		emit this->runningChanged();
	}
}

// Only for a shell started without options of its own, which could say which files to load.
void TerminalItem::addShellIntegration(const QString& program, QStringList& args, QStringList& env) const {
	const auto& dir = shellIntegrationDir();
	if (!this->mShellIntegration || dir.isEmpty() || !args.isEmpty()) return;
	const auto shell = program.section('/', -1);
	if (shell == QLatin1String("bash")) {
		const auto script = dir + QStringLiteral("/bash.sh");
		if (QFileInfo::exists(script)) args = {QStringLiteral("--rcfile"), script};
	} else if (shell == QLatin1String("zsh")) {
		if (!QFileInfo::exists(dir + QStringLiteral("/zsh/.zshenv"))) return;
		if (qEnvironmentVariableIsSet("ZDOTDIR")) env << QStringLiteral("DUX_CONSOLE_ZDOTDIR=") + qEnvironmentVariable("ZDOTDIR");
		env << QStringLiteral("ZDOTDIR=") + dir + QStringLiteral("/zsh");
	}
}

void TerminalItem::writeToTerminal(const QByteArray& bytes) {
	const auto lock = this->lockTerminal();
	this->mWriter.write(this->mTerm, bytes.constData(), static_cast<size_t>(bytes.size()));
	this->mGeneration++;
	this->terminalChanged();
}

void TerminalItem::onPtyOutput(const char* data, size_t len) {
	{
		const auto lock = this->lockTerminal();
		this->mWriter.write(this->mTerm, data, len);
		this->mGeneration++;
	}
	// However much arrives, the UI hears about it once per event-loop turn.
	if (!this->mOutputPending.exchange(true)) {
		QMetaObject::invokeMethod(this, &TerminalItem::onOutputParsed, Qt::QueuedConnection);
	}
}

void TerminalItem::onOutputParsed() {
	this->mOutputPending = false;
	bool held = false;
	bool fresh = false;
	{
		const auto lock = this->lockTerminal();
		held = this->mHeld;
		fresh = std::exchange(this->mFrameFresh, false);
		if (!held) {
			this->mHoldTimeout.stop();
		} else if (this->mTimedHold != this->mHoldCount) {
			this->mTimedHold = this->mHoldCount;
			this->mHoldTimeout.start();
		}
	}
	this->refreshScrollState();
	this->terminalChanged();
	if (this->mPointerInside) this->updateHoveredLink();
	this->updatePointerShape();
	if (!this->mDirectoryCheck.isActive()) this->mDirectoryCheck.start();
	if (held && !fresh) return; // nothing new to show before the program finished its frame
	this->mBlinkOn = true;
	this->update();
}

// The program never finished its frame (it crashed, say): show what there is.
void TerminalItem::onHoldTimeout() {
	{
		const auto lock = this->lockTerminal();
		if (!this->mHeld || this->mTimedHold != this->mHoldCount) return;
		// Turned off, so that the next program can hold the screen again. Does not call back.
		const GhosttyTerminalModeConfig off {GHOSTTY_MODE_SYNCHRONIZED_OUTPUT, false};
		ghostty_terminal_set(this->mTerm, GHOSTTY_TERMINAL_OPT_MODE, &off);
		this->mHeld = false;
	}
	this->update();
}

void TerminalItem::terminalChanged() {
	if (!this->mSearchQuery.isEmpty() && !this->mSearchRefresh.isActive()) {
		this->mSearchRefresh.start(this->altScreen() ? ScreenSearchRefreshMs : SearchRefreshMs);
	}
	emit this->contentChanged();
}

void TerminalItem::onPtyFinished(int code) {
	{
		const auto lock = this->lockTerminal();
		this->mNewProgress.reset();
		this->mStatusRecords.programsGone();
	}
	this->takeProgramStatus();
	this->setProgress({GHOSTTY_TERMINAL_PROGRESS_STATE_REMOVE, -1});
	emit this->runningChanged();
	this->mExitCode = code;

	bool keep = this->mKeepOpen == QLatin1String("always");
	if (this->mKeepOpen == QLatin1String("error") && code != 0) {
		// Ctrl+C was meant to end it.
		if (this->mInteractiveShell) keep = this->mRuntime.elapsed() <= ShellFailureMs;
		else keep = code != 128 + SIGINT;
	}
	if (!keep) {
		emit this->exited(code);
		return;
	}

	static constexpr int Crashes[] = {SIGILL, SIGTRAP, SIGABRT, SIGBUS, SIGFPE, SIGSEGV, SIGSYS};
	const int signal = code - 128; // how shells pass on a signal, and Pty too
	this->mEndNumber = code;
	if (code == 0) {
		this->mEndReason = QStringLiteral("success");
	} else if (code == 127 && this->programMissing()) {
		this->mEndReason = QStringLiteral("notFound");
	} else if (signal > 0 && signal <= SIGSYS) {
		this->mEndReason = std::ranges::find(Crashes, signal) != std::end(Crashes) ? QStringLiteral("crash") : QStringLiteral("signal");
		this->mEndNumber = signal;
	} else {
		this->mEndReason = QStringLiteral("code");
	}
	this->mEnded = true;
	emit this->endedChanged();
	this->updateHoveredLink();
	this->updatePointerShape();
	this->update();
}

// Whether the program could not be started because there is none (its own exit code can be 127 too).
bool TerminalItem::programMissing() const {
	if (!this->mProgram.contains('/')) return QStandardPaths::findExecutable(this->mProgram).isEmpty();
	const QFileInfo file(QDir(this->startDirectory()), this->mProgram);
	return !file.isFile();
}

void TerminalItem::dismiss() {
	if (this->mEnded) emit this->exited(this->mExitCode);
}

void TerminalItem::restart() {
	if (!this->mEnded) return;
	// The program had no chance to clean up if it crashed: end what it was in the middle of, leave
	// its full screen and turn off what it switched on. The history stays.
	QByteArray reset = "\x18"
	                   "\x1b_Ga=d,d=i,i=4294967295,q=2\x1b\\"; // no such image, but it ends one that is half sent
	if (this->altScreen()) reset += "\x1b[?1049l";
	reset += "\x1b" "7\x1b[r\x1b" "8"                                // scroll region (that moves the cursor)
	         "\x1b[0m\x1b(B\x0f\x1b[4l\x1b[?7h\x1b[?25h\x1b[0 q"    // style, charset, insert, wrap, cursor
	         "\x1b[?1l\x1b>\x1b[<99u\x1b[>4;0m"                     // cursor keys, keypad, Kitty keyboard, modifyOtherKeys
	         "\x1b[?9l\x1b[?1000l\x1b[?1002l\x1b[?1003l"            // mouse
	         "\x1b[?1005l\x1b[?1006l\x1b[?1015l\x1b[?1016l\x1b[>0s"
	         "\x1b[?1004l\x1b[?2004l\x1b[?2026l\x1b[?2031l"         // focus, paste, synchronized output, light/dark
	         "\x1b]8;;\x1b\\\x1b]22;text\x1b\\";                    // link, pointer
	{
		const auto lock = this->lockTerminal();
		this->writeToTerminal(reset);
		uint16_t column = 0;
		ghostty_terminal_get(this->mTerm, GHOSTTY_TERMINAL_DATA_CURSOR_X, &column);
		if (column > 0) this->writeToTerminal("\r\n");
	}
	this->mEnded = false;
	this->mStarted = false;
	this->mKeysDown.clear();
	this->mMouseButtonsDown = 0;
	emit this->endedChanged();
	this->setScrollOffset(0);
	this->onOutputParsed();
	this->ensureStarted(true);
}

// ---- libghostty-vt callbacks ------------------------------------------------------

// The callbacks run wherever the terminal is fed, mostly on the reader thread; Qt objects are
// only touched on the UI thread.
void TerminalItem::cbWritePty(GhosttyTerminal /*terminal*/, void* user, const uint8_t* data, size_t len) {
	auto* self = static_cast<TerminalItem*>(user);
	QByteArray bytes(reinterpret_cast<const char*>(data), static_cast<qsizetype>(len));
	if (QThread::currentThread() == self->thread()) {
		self->mPty.write(bytes);
	} else {
		QMetaObject::invokeMethod(self, [self, bytes] { self->mPty.write(bytes); }, Qt::QueuedConnection);
	}
}

void TerminalItem::cbBell(GhosttyTerminal /*terminal*/, void* user) {
	auto* self = static_cast<TerminalItem*>(user);
	// Binary output can hold thousands of bells.
	if (self->mLastBell.isValid() && self->mLastBell.elapsed() < BellIntervalMs) return;
	self->mLastBell.start();
	QMetaObject::invokeMethod(self, &TerminalItem::bell, Qt::QueuedConnection);
}

void TerminalItem::cbTitleChanged(GhosttyTerminal terminal, void* user) {
	auto* self = static_cast<TerminalItem*>(user);
	GhosttyString title {};
	if (ghostty_terminal_get(terminal, GHOSTTY_TERMINAL_DATA_TITLE, &title) != GHOSTTY_SUCCESS) return;
	const auto text = QString::fromUtf8(reinterpret_cast<const char*>(title.ptr), static_cast<qsizetype>(title.len));
	QMetaObject::invokeMethod(self, [self, text] {
		if (text == self->mTitle) return;
		self->mTitle = text;
		emit self->titleChanged();
	}, Qt::QueuedConnection);
}

bool TerminalItem::cbSize(GhosttyTerminal /*terminal*/, void* user, GhosttySizeReportSize* out) {
	const auto* self = static_cast<TerminalItem*>(user);
	out->rows = static_cast<uint16_t>(self->mRows);
	out->columns = static_cast<uint16_t>(self->mCols);
	out->cell_width = static_cast<uint32_t>(self->mCellPixels.width());
	out->cell_height = static_cast<uint32_t>(self->mCellPixels.height());
	return true;
}

void TerminalItem::cbClipboardWrite(GhosttyTerminal /*terminal*/, void* user, const GhosttyClipboardWrite* write) {
	auto* self = static_cast<TerminalItem*>(user);
	auto reply = GHOSTTY_INIT_SIZED(GhosttyClipboardWriteReply);
	reply.result = GHOSTTY_CLIPBOARD_WRITE_RESULT_UNSUPPORTED;
	QString text;
	for (size_t i = 0; i < write->contents_len && text.isEmpty(); i++) {
		if (isPlainText(write->contents[i].mime)) text = fromGhostty(write->contents[i].data);
	}
	// Emptying the clipboard is refused: what the user copied would be gone without a trace.
	if (!text.isEmpty()) {
		const auto mode = clipboardMode(write->location);
		QMetaObject::invokeMethod(self, [self, text, mode] {
			auto* clipboard = QGuiApplication::clipboard();
			if (mode == QClipboard::Clipboard || clipboard->supportsSelection()) clipboard->setText(text, mode);
			if (mode == QClipboard::Clipboard) emit self->copied();
		}, Qt::QueuedConnection);
		reply.result = GHOSTTY_CLIPBOARD_WRITE_RESULT_SUCCESS;
	} else if (write->contents_len == 0) {
		reply.result = GHOSTTY_CLIPBOARD_WRITE_RESULT_DENIED;
	}
	write->reply(write, &reply);
}

// The answer is due before this returns, on the reader thread: it comes from a copy.
void TerminalItem::cbClipboardRead(GhosttyTerminal /*terminal*/, void* /*user*/, const GhosttyClipboardRead* read) {
	const auto text = ClipboardCache::instance().text(clipboardMode(read->location)).toUtf8();
	const QByteArray plain = "text/plain";
	const auto available = toGhostty(plain);
	std::vector<GhosttyClipboardContent> contents;
	for (size_t i = 0; i < read->mimes_len && contents.empty(); i++) {
		if (isPlainText(read->mimes[i]) && !text.isEmpty()) contents.push_back({read->mimes[i], toGhostty(text)});
	}
	auto reply = GHOSTTY_INIT_SIZED(GhosttyClipboardReadReply);
	reply.result = GHOSTTY_CLIPBOARD_READ_RESULT_SUCCESS;
	reply.contents = contents.data();
	reply.contents_len = contents.size();
	if (!text.isEmpty()) {
		reply.available = &available;
		reply.available_len = 1;
	}
	read->reply(read, &reply);
}

// The answers the terminal gives by itself, plus the clipboard (as Ghostty).
bool TerminalItem::cbDeviceAttributes(GhosttyTerminal /*terminal*/, void* /*user*/, GhosttyDeviceAttributes* out) {
	out->primary.conformance_level = GHOSTTY_DA_CONFORMANCE_VT220;
	out->primary.features[0] = GHOSTTY_DA_FEATURE_ANSI_COLOR;
	out->primary.features[1] = GHOSTTY_DA_FEATURE_CLIPBOARD;
	out->primary.num_features = 2;
	out->secondary.device_type = GHOSTTY_DA_DEVICE_TYPE_VT220;
	return true;
}

bool TerminalItem::cbColorScheme(GhosttyTerminal /*terminal*/, void* user, GhosttyColorScheme* out) {
	auto* self = static_cast<TerminalItem*>(user);
	const auto lock = self->lockTerminal();
	*out = self->mColorScheme;
	return true;
}

// Programs may report thousands of times a second: the UI thread only takes the newest one.
void TerminalItem::cbProgress(GhosttyTerminal /*terminal*/, void* user, const GhosttyTerminalProgressReport* report) {
	auto* self = static_cast<TerminalItem*>(user);
	const auto lock = self->lockTerminal();
	const bool told = self->mNewProgress.has_value();
	self->mNewProgress = *report;
	if (told) return;
	QMetaObject::invokeMethod(self, [self] {
		std::optional<GhosttyTerminalProgressReport> newest;
		{
			const auto lock = self->lockTerminal();
			newest.swap(self->mNewProgress);
		}
		if (newest) self->setProgress(*newest);
	}, Qt::QueuedConnection);
}

void TerminalItem::cbProgramStatus(GhosttyTerminal /*terminal*/, void* user, const GhosttyTerminalProgramStatus* report) {
	auto* self = static_cast<TerminalItem*>(user);
	const auto text = [](const GhosttyString& s) { return QString::fromUtf8(reinterpret_cast<const char*>(s.ptr), static_cast<qsizetype>(s.len)); };
	const auto lock = self->lockTerminal();
	self->mStatusRecords.apply({report->state, report->kind, report->progress, text(report->id), text(report->title), text(report->message)});
	self->statusRecordsChanged();
}

// Tells the UI thread once, however many reports come until it looks.
void TerminalItem::statusRecordsChanged() {
	const auto lock = this->lockTerminal();
	if (std::exchange(this->mStatusPending, true)) return;
	QMetaObject::invokeMethod(this, &TerminalItem::takeProgramStatus, Qt::QueuedConnection);
}

void TerminalItem::takeProgramStatus() {
	ProgramStatus::Summary status;
	{
		const auto lock = this->lockTerminal();
		this->mStatusPending = false;
		status = this->mStatusRecords.summary();
	}
	if (status == this->mStatus) return;
	this->mStatus = status;
	if (!status.attention.isEmpty() && status.serial > this->mStatusTold && !this->mAttention.isActive()) this->mAttention.start();
	emit this->programStatusChanged();
}

void TerminalItem::setProgress(const GhosttyTerminalProgressReport& report) {
	QString state;
	int progress = report.progress < 0 ? -1 : std::min<int>(report.progress, 100);
	switch (report.state) {
	case GHOSTTY_TERMINAL_PROGRESS_STATE_SET: state = progress < 0 ? QStringLiteral("busy") : QStringLiteral("normal"); break;
	case GHOSTTY_TERMINAL_PROGRESS_STATE_ERROR: state = QStringLiteral("error"); break;
	case GHOSTTY_TERMINAL_PROGRESS_STATE_PAUSE: state = QStringLiteral("paused"); break;
	case GHOSTTY_TERMINAL_PROGRESS_STATE_INDETERMINATE: state = QStringLiteral("busy"); break;
	default: break;
	}
	if (state.isEmpty() || state == QLatin1String("busy")) progress = -1;
	if (state.isEmpty()) this->mProgressTimeout.stop();
	else this->mProgressTimeout.start();
	if (state == this->mProgressState && progress == this->mProgress) return;
	this->mProgressState = state;
	this->mProgress = progress;
	emit this->progressChanged();
}

void TerminalItem::cbNotification(GhosttyTerminal /*terminal*/, void* user, const GhosttyTerminalDesktopNotification* notification) {
	auto* self = static_cast<TerminalItem*>(user);
	const auto text = [](const GhosttyString& s) { return QString::fromUtf8(reinterpret_cast<const char*>(s.ptr), static_cast<qsizetype>(s.len)); };
	const auto lock = self->lockTerminal();
	auto& waiting = self->mNotifications;
	if (waiting.size() == 2) waiting.pop_back();
	waiting.emplace_back(text(notification->title), text(notification->body));
	if (waiting.size() > 1) return; // the UI was told already
	QMetaObject::invokeMethod(self, [self] {
		std::vector<std::pair<QString, QString>> requests;
		{
			const auto lock = self->lockTerminal();
			requests.swap(self->mNotifications);
		}
		for (const auto& [title, body]: requests) emit self->notificationRequested(title, body);
	}, Qt::QueuedConnection);
}

void TerminalItem::cbSemanticPrompt(GhosttyTerminal /*terminal*/, void* user, const GhosttyTerminalSemanticPrompt* event) {
	auto* self = static_cast<TerminalItem*>(user);
	const auto lock = self->lockTerminal();
	if (event->kind == GHOSTTY_SEMANTIC_PROMPT_PROMPT_START) self->mPromptSeen = true;
	self->mCommandRunning = event->kind == GHOSTTY_SEMANTIC_PROMPT_OUTPUT_START;

	if (event->kind == GHOSTTY_SEMANTIC_PROMPT_OUTPUT_START) {
		// fish and zsh send the command line, for bash it is read from the screen.
		self->mCommandLine = QString::fromUtf8(reinterpret_cast<const char*>(event->command.ptr), static_cast<qsizetype>(event->command.len)).simplified();
		if (self->mCommandLine.isEmpty()) self->mCommandLine = self->submittedCommand();
		self->mCommandTime.start();
	} else if (event->kind == GHOSTTY_SEMANTIC_PROMPT_COMMAND_END && self->mCommandTime.isValid()) {
		const auto seconds = static_cast<qreal>(self->mCommandTime.elapsed()) / 1000;
		const int code = event->has_exit_code ? event->exit_code : -1;
		self->mCommandTime.invalidate();
		const auto status = self->mStatusRecords.summary();
		const bool reported = status.fresh && status.attention != QLatin1String("blocked");
		QMetaObject::invokeMethod(self, [self, command = self->mCommandLine, code, seconds, reported] {
			emit self->commandFinished(command, code, seconds, reported);
		}, Qt::QueuedConnection);
	} else if (event->kind == GHOSTTY_SEMANTIC_PROMPT_PROMPT_START && event->prompt_kind == GHOSTTY_SEMANTIC_PROMPT_PROMPT_PRIMARY) {
		self->mCommandTime.invalidate(); // its end was never reported
		self->mStatusRecords.programsGone();
		self->statusRecordsChanged();
	}
}

QString TerminalItem::submittedCommand() const {
	static constexpr int MaxRows = 50;
	const auto lock = this->lockTerminal();
	const int last = this->historyRows() + this->mRows - 1;
	GhosttySelection selection {};
	bool found = false;
	for (int y = last; y >= 0 && y > last - this->mRows - MaxRows; y--) {
		GhosttyGridRef ref {};
		for (int x = this->mCols - 1; x >= 0; x--) {
			if (ghostty_terminal_grid_ref(this->mTerm, point(GHOSTTY_POINT_TAG_SCREEN, x, y), &ref) != GHOSTTY_SUCCESS) continue;
			GhosttyCell cell = 0;
			ghostty_grid_ref_cell(&ref, &cell);
			bool text = false;
			GhosttyCellSemanticContent content = GHOSTTY_CELL_SEMANTIC_OUTPUT;
			ghostty_cell_get(cell, GHOSTTY_CELL_DATA_HAS_TEXT, &text);
			ghostty_cell_get(cell, GHOSTTY_CELL_DATA_SEMANTIC_CONTENT, &content);
			if (!text || content != GHOSTTY_CELL_SEMANTIC_INPUT) continue;
			if (!found) selection.end = ref;
			selection.start = ref;
			found = true;
		}
		GhosttyRow row = 0;
		if (ghostty_terminal_grid_ref(this->mTerm, point(GHOSTTY_POINT_TAG_SCREEN, 0, y), &ref) != GHOSTTY_SUCCESS) continue;
		ghostty_grid_ref_row(&ref, &row);
		GhosttyRowSemanticPrompt prompt = GHOSTTY_ROW_SEMANTIC_NONE;
		ghostty_row_get(row, GHOSTTY_ROW_DATA_SEMANTIC_PROMPT, &prompt);
		if (prompt == GHOSTTY_ROW_SEMANTIC_PROMPT) break;
	}
	return found ? this->formatSelection(selection).simplified() : QString();
}

void TerminalItem::cbRenderHold(GhosttyTerminal /*terminal*/, void* user, bool held) {
	auto* self = static_cast<TerminalItem*>(user);
	const auto lock = self->lockTerminal();
	if (held) {
		// The screen is complete right now. One chunk of output can end a frame and begin the
		// next, so this may be the only chance to see it.
		const std::lock_guard frame(self->mFrameLock);
		self->beginFrame();
		ghostty_render_state_end_update(self->mRender);
		self->mFrameFresh = true;
		self->mHoldCount++;
	}
	self->mHeld = held;
}

// ---- scrolling ----------------------------------------------------------------

GhosttyTerminalScrollbar TerminalItem::scrollbar() const {
	const auto lock = this->lockTerminal();
	GhosttyTerminalScrollbar bar {};
	ghostty_terminal_get(this->mTerm, GHOSTTY_TERMINAL_DATA_SCROLLBAR, &bar);
	return bar;
}

int TerminalItem::historyRows() const {
	const auto bar = this->scrollbar();
	return bar.total > bar.len ? static_cast<int>(bar.total - bar.len) : 0;
}

int TerminalItem::scrollbackCount() const {
	return std::min(this->historyRows(), this->mScrollbackMax);
}

int TerminalItem::scrollOffset() const {
	const auto bar = this->scrollbar();
	if (bar.total < bar.len + bar.offset) return 0;
	return static_cast<int>(bar.total - bar.len - bar.offset);
}

bool TerminalItem::altScreen() const {
	const auto lock = this->lockTerminal();
	GhosttyTerminalScreen screen = GHOSTTY_TERMINAL_SCREEN_PRIMARY;
	ghostty_terminal_get(this->mTerm, GHOSTTY_TERMINAL_DATA_ACTIVE_SCREEN, &screen);
	return screen == GHOSTTY_TERMINAL_SCREEN_ALTERNATE;
}

void TerminalItem::setScrollOffset(int v) {
	const auto lock = this->lockTerminal();
	v = std::clamp(v, 0, this->scrollbackCount());
	if (v == this->scrollOffset()) return;
	GhosttyTerminalScrollViewport target {};
	target.tag = GHOSTTY_TERMINAL_SCROLL_VIEWPORT_ROW;
	target.value.row = static_cast<size_t>(this->historyRows() - v);
	ghostty_terminal_scroll_viewport(this->mTerm, target);
	this->mCachedOffset = this->scrollOffset();
	this->historyUsed();
	if (this->mPointerInside) this->updateHoveredLink();
	this->update();
	emit this->scrollChanged();
}

void TerminalItem::jumpToPrompt(int direction) {
	const auto lock = this->lockTerminal();
	if (direction == 0 || !this->mPromptSeen || this->altScreen()) return;
	const int before = this->scrollOffset();
	GhosttyTerminalScrollViewport target {};
	target.tag = GHOSTTY_TERMINAL_SCROLL_VIEWPORT_DELTA_PROMPT;
	target.value.delta_prompt = direction;
	ghostty_terminal_scroll_viewport(this->mTerm, target);
	if (direction > 0 && this->scrollOffset() == before) this->setScrollOffset(0);
	this->refreshScrollState();
	if (this->mPointerInside) this->updateHoveredLink();
	this->update();
	emit this->scrolledByUser();
}

// Called after the terminal changed: QML hears about history, offset and screen changes.
void TerminalItem::refreshScrollState() {
	const auto lock = this->lockTerminal();
	this->historyUsed();
	const bool alt = this->altScreen();
	bool changed = false;
	if (alt != this->mCachedAlt) {
		this->mCachedAlt = alt;
		this->clearSelection();
		this->mAutoscroll.stop();
		ghostty_selection_gesture_reset(this->mGesture, this->mTerm);
		this->endSearch(); // what it found is on the other screen
		changed = true;
	}
	// While the user reads history the view stays on its lines; it must not drift past the limit.
	if (this->scrollOffset() > this->scrollbackCount()) this->setScrollOffset(this->scrollbackCount());

	const int history = this->scrollbackCount();
	const int offset = this->scrollOffset();
	if (changed || history != this->mCachedScrollback || offset != this->mCachedOffset) {
		this->mCachedScrollback = history;
		this->mCachedOffset = offset;
		this->scheduleScrollChanged();
	}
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

// ---- text -------------------------------------------------------------------

QString TerminalItem::rowText(GhosttyPointTag tag, uint32_t y) const {
	const auto lock = this->lockTerminal();
	QString out;
	for (int x = 0; x < this->mCols; x++) {
		GhosttyGridRef ref {};
		if (ghostty_terminal_grid_ref(this->mTerm, point(tag, x, static_cast<int>(y)), &ref) != GHOSTTY_SUCCESS) break;
		GhosttyCell cell = 0;
		ghostty_grid_ref_cell(&ref, &cell);
		GhosttyCellWide wide = GHOSTTY_CELL_WIDE_NARROW;
		ghostty_cell_get(cell, GHOSTTY_CELL_DATA_WIDE, &wide);
		if (wide == GHOSTTY_CELL_WIDE_SPACER_TAIL || wide == GHOSTTY_CELL_WIDE_SPACER_HEAD) continue;

		uint32_t codepoints[16];
		size_t count = 0;
		if (ghostty_grid_ref_graphemes(&ref, codepoints, 16, &count) == GHOSTTY_SUCCESS && count > 0 && codepoints[0] != images::Placeholder) {
			out += QString::fromUcs4(reinterpret_cast<const char32_t*>(codepoints), static_cast<qsizetype>(count));
		} else {
			out += QLatin1Char(' ');
		}
	}
	while (out.endsWith(QLatin1Char(' '))) out.chop(1);
	return out;
}

QString TerminalItem::screenText() const {
	const auto lock = this->lockTerminal();
	QStringList rows;
	for (int r = 0; r < this->mRows; r++) rows << this->rowText(GHOSTTY_POINT_TAG_ACTIVE, static_cast<uint32_t>(r));
	return rows.join('\n');
}

QString TerminalItem::formatSelection(const GhosttySelection& selection) const {
	const auto lock = this->lockTerminal();
	if (QThread::currentThread() == this->thread()) this->historyUsed(); // starts a timer
	if (ghostty_formatter_set(this->mFormatter, GHOSTTY_FORMATTER_OPT_SELECTION, &selection) != GHOSTTY_SUCCESS) return {};
	uint8_t* buf = nullptr;
	size_t len = 0;
	QString text;
	if (ghostty_formatter_format_alloc(this->mFormatter, nullptr, &buf, &len) == GHOSTTY_SUCCESS) {
		text = QString::fromUtf8(reinterpret_cast<const char*>(buf), static_cast<qsizetype>(len));
		ghostty_free(nullptr, buf, len);
	}
	ghostty_formatter_set(this->mFormatter, GHOSTTY_FORMATTER_OPT_SELECTION, nullptr);
	return images::withoutPlaceholders(text);
}

QString TerminalItem::currentDirectory() const {
	if (!this->mPty.running()) return {};
	const auto directoryOf = [](pid_t pid) { return QFileInfo(QStringLiteral("/proc/%1/cwd").arg(pid)).symLinkTarget(); };
	const auto shell = this->mPty.innermostShell([](pid_t pid) { return isInteractiveShell(pid); });
	const auto dir = directoryOf(shell);
	return dir.isEmpty() ? directoryOf(this->mPty.pid()) : dir; // another user's shell keeps its own to itself
}

bool TerminalItem::openDirectory() const {
	const auto dir = this->currentDirectory();
	if (dir.isEmpty() || !QFileInfo(dir).isDir()) return false; // the program ended or the directory was deleted
	return QDesktopServices::openUrl(QUrl::fromLocalFile(dir));
}

void TerminalItem::checkDirectory() {
	const auto dir = this->currentDirectory();
	QString name;
	if (dir == places::standard().home) name = QStringLiteral("~");
	else if (dir == QLatin1String("/")) name = dir;
	else name = QFileInfo(dir).fileName();
	if (!dir.isEmpty()) this->updatePlace(dir); // each time: the folder may have become a repository
	if (name.isEmpty() || name == this->mDirectoryName) return; // an ended shell keeps its last one
	this->mDirectoryName = name;
	emit this->directoryNameChanged();
}

QString TerminalItem::runningProgram() const {
	if (!this->mPty.running()) return {};
	const auto kind = programs::kindOf(this->mPty.foregroundPrograms(knownShells()));
	return kind.isEmpty() && this->altScreen() ? QStringLiteral("fullscreen") : kind;
}

void TerminalItem::checkProgram() {
	const auto kind = this->runningProgram();
	if (kind.isEmpty() || kind == this->mProgramKind) {
		this->mProgramDelay.stop();
		this->setProgram(kind);
	} else if (!this->mProgramDelay.isActive() || kind != this->mNextProgram) {
		this->mNextProgram = kind;
		this->mProgramDelay.start();
	}
}

void TerminalItem::setProgram(const QString& kind) {
	if (kind == this->mProgramKind) return;
	this->mProgramKind = kind;
	emit this->programChanged();
}

void TerminalItem::updatePlace(const QString& dir) {
	auto place = places::kindOf(dir, places::standard());
	if (place == this->mPlace) return;
	this->mPlace = std::move(place);
	emit this->placeChanged();
}

// ---- selection ----------------------------------------------------------------

bool TerminalItem::hasSelection() const {
	const auto lock = this->lockTerminal();
	GhosttySelection selection {};
	return ghostty_terminal_get(this->mTerm, GHOSTTY_TERMINAL_DATA_SELECTION, &selection) == GHOSTTY_SUCCESS;
}

QString TerminalItem::selectedText() const {
	const auto lock = this->lockTerminal();
	GhosttySelection selection {};
	if (ghostty_terminal_get(this->mTerm, GHOSTTY_TERMINAL_DATA_SELECTION, &selection) != GHOSTTY_SUCCESS) return {};
	return this->formatSelection(selection);
}

void TerminalItem::setSelection(const GhosttySelection& selection) {
	const auto lock = this->lockTerminal();
	ghostty_terminal_set(this->mTerm, GHOSTTY_TERMINAL_OPT_SELECTION, &selection);
	this->update();
}

void TerminalItem::clearSelection() {
	const auto lock = this->lockTerminal();
	this->mSelecting = false;
	if (!this->hasSelection()) return;
	ghostty_terminal_set(this->mTerm, GHOSTTY_TERMINAL_OPT_SELECTION, nullptr);
	this->update();
}

void TerminalItem::setPrimarySelectionText() {
	const auto text = this->selectedText();
	if (!text.isEmpty()) QGuiApplication::clipboard()->setText(text, QClipboard::Selection);
}

// "All" runs from the oldest history line shown to the last line with text, so no blank rows
// at the bottom come along.
bool TerminalItem::allSelection(GhosttySelection* out) const {
	const auto lock = this->lockTerminal();
	int last = this->mRows - 1;
	while (last > 0 && this->rowText(GHOSTTY_POINT_TAG_ACTIVE, static_cast<uint32_t>(last)).isEmpty()) last--;
	const int hidden = this->historyRows() - this->scrollbackCount();

	GhosttySelection selection {};
	if (ghostty_terminal_grid_ref(this->mTerm, point(GHOSTTY_POINT_TAG_SCREEN, 0, hidden), &selection.start) != GHOSTTY_SUCCESS) return false;
	if (ghostty_terminal_grid_ref(this->mTerm, point(GHOSTTY_POINT_TAG_ACTIVE, this->mCols - 1, last), &selection.end) != GHOSTTY_SUCCESS) return false;
	*out = selection;
	return true;
}

void TerminalItem::selectAll() {
	const auto lock = this->lockTerminal();
	GhosttySelection selection {};
	if (!this->allSelection(&selection)) return;
	this->mSelecting = false;
	this->setSelection(selection);
	// Not into the primary selection: a whole history there is more in the way than useful.
}

void TerminalItem::copyAll() {
	const auto lock = this->lockTerminal();
	GhosttySelection selection {};
	if (!this->allSelection(&selection)) return;
	const auto text = this->formatSelection(selection);
	if (text.isEmpty()) return;
	QGuiApplication::clipboard()->setText(text);
	emit this->copied();
}

bool TerminalItem::lastOutput(GhosttySelection* out) const {
	const auto lock = this->lockTerminal();
	if (!this->mPromptSeen || this->altScreen()) return false;
	const int first = this->historyRows() - this->scrollbackCount();

	bool ended = !this->mCommandRunning; // above the prompt of a running command they all have
	for (int y = this->historyRows() + this->mRows - 1; y >= first; y--) {
		GhosttyGridRef ref {};
		GhosttyRow row = 0;
		if (ghostty_terminal_grid_ref(this->mTerm, point(GHOSTTY_POINT_TAG_SCREEN, 0, y), &ref) != GHOSTTY_SUCCESS) continue;
		ghostty_grid_ref_row(&ref, &row);
		GhosttyRowSemanticPrompt prompt = GHOSTTY_ROW_SEMANTIC_NONE;
		ghostty_row_get(row, GHOSTTY_ROW_DATA_SEMANTIC_PROMPT, &prompt);
		if (prompt == GHOSTTY_ROW_SEMANTIC_PROMPT) ended = true;
		if (prompt != GHOSTTY_ROW_SEMANTIC_NONE || !ended) continue;

		for (int x = 0; x < this->mCols; x++) {
			if (ghostty_terminal_grid_ref(this->mTerm, point(GHOSTTY_POINT_TAG_SCREEN, x, y), &ref) != GHOSTTY_SUCCESS) break;
			GhosttyCell cell = 0;
			ghostty_grid_ref_cell(&ref, &cell);
			bool text = false;
			GhosttyCellSemanticContent content = GHOSTTY_CELL_SEMANTIC_OUTPUT;
			ghostty_cell_get(cell, GHOSTTY_CELL_DATA_HAS_TEXT, &text);
			ghostty_cell_get(cell, GHOSTTY_CELL_DATA_SEMANTIC_CONTENT, &content);
			if (!text || content != GHOSTTY_CELL_SEMANTIC_OUTPUT) continue;

			GhosttySelection selection {};
			if (ghostty_terminal_select_output(this->mTerm, &ref, &selection) != GHOSTTY_SUCCESS) return false;
			// Nothing above it: what was printed before the first prompt (a greeting), unless the
			// command's own prompt is no longer in the history.
			GhosttyPointCoordinate start {};
			ghostty_terminal_point_from_grid_ref(this->mTerm, &selection.start, GHOSTTY_POINT_TAG_SCREEN, &start);
			if (start.y == 0 && this->historyRows() < this->mScrollbackMax) return false;
			*out = selection;
			return true;
		}
	}
	return false;
}

bool TerminalItem::hasLastOutput() const {
	GhosttySelection selection {};
	const auto lock = this->lockTerminal();
	return this->lastOutput(&selection);
}

void TerminalItem::copyLastOutput() {
	const auto lock = this->lockTerminal();
	GhosttySelection selection {};
	if (!this->lastOutput(&selection)) return;
	auto text = this->formatSelection(selection);
	while (text.endsWith('\n')) text.chop(1);
	if (text.endsWith(QChar(0x23CE))) text.chop(1); // fish shows it after output without a newline
	if (text.isEmpty()) return;
	QGuiApplication::clipboard()->setText(text);
	emit this->copied();
}

// Like Ghostty's clear: history and screen go, the prompt stays. A shell waiting at its
// prompt gets Ctrl+L and redraws the whole prompt itself; anything else keeps the
// cursor's line, moved to the top. Full-screen apps own their screen, so nothing happens there.
bool TerminalItem::runsShell() const {
	return knownShells().contains(this->programName());
}

QString TerminalItem::programName() const {
	if (this->mPty.pid() <= 0) return {};
	return QFileInfo(QFileInfo(QStringLiteral("/proc/%1/exe").arg(this->mPty.pid())).symLinkTarget()).fileName();
}

QStringList TerminalItem::runningCommands() const {
	if (!this->mPty.running()) return {};
	auto commands = this->mPty.foregroundCommands();
	if (!this->runsShell()) {
		const auto program = this->programName();
		if (!program.isEmpty()) {
			commands.removeAll(program);
			commands.prepend(program);
		}
	}
	return commands;
}

void TerminalItem::clearScreen() {
	const auto lock = this->lockTerminal();
	if (this->altScreen()) return;
	this->setScrollOffset(0);
	this->clearSelection();

	const bool atPrompt = this->runsShell() && this->mPty.idleInForeground();

	QByteArray seq;
	if (!atPrompt) {
		uint16_t row = 0;
		uint16_t col = 0;
		ghostty_terminal_get(this->mTerm, GHOSTTY_TERMINAL_DATA_CURSOR_Y, &row);
		ghostty_terminal_get(this->mTerm, GHOSTTY_TERMINAL_DATA_CURSOR_X, &col);
		if (row > 0) seq += "\x1b[" + QByteArray::number(row) + "S"; // cursor line to the top
		seq += "\x1b[2;1H\x1b[J";                                       // everything below it
		seq += "\x1b[1;" + QByteArray::number(col + 1) + "H";
	}
	seq += "\x1b[3J"; // the history
	seq += "\x1b_Ga=d,d=A,q=2\x1b\\"; // images on the screen
	this->writeToTerminal(seq);
	this->refreshScrollState();
	this->update();

	if (atPrompt) this->mPty.write(QByteArrayLiteral("\x0c"));
}

void TerminalItem::copySelection() {
	const auto text = this->selectedText();
	if (text.isEmpty()) return;
	QGuiApplication::clipboard()->setText(text);
	emit this->copied();
}

bool TerminalItem::modeEnabled(GhosttyMode mode) const {
	const auto lock = this->lockTerminal();
	GhosttyTerminalModeConfig config {};
	config.mode = mode;
	if (ghostty_terminal_get(this->mTerm, GHOSTTY_TERMINAL_DATA_MODE, &config) != GHOSTTY_SUCCESS) return false;
	return config.value;
}

// Every way to paste goes through here. A program that knows about pastes gets several lines as one
// piece, any other runs each line at once; the sequence that ends a paste is never there by accident.
void TerminalItem::pasteText(const QString& text) {
	const auto data = text.toUtf8();
	const bool risky = this->modeEnabled(GHOSTTY_MODE_BRACKETED_PASTE) ? data.contains("\x1b[201~") : !ghostty_paste_is_safe(data.constData(), static_cast<size_t>(data.size()));
	if (!risky || !this->mPasteProtection || !this->mPty.running()) {
		this->pasteAnyway(text);
		return;
	}
	// Later: a click or drop still has to finish, and it takes the keyboard for the terminal.
	QMetaObject::invokeMethod(this, [this, text] { emit this->pasteHeld(text); }, Qt::QueuedConnection);
}

// Brackets the text if the app asked for bracketed paste; control bytes that could end the paste are dropped.
void TerminalItem::pasteAnyway(QString text) {
	if (text.isEmpty()) return;
	text.replace(QStringLiteral("\r\n"), QStringLiteral("\n"));
	auto data = text.toUtf8();
	const bool bracketed = this->modeEnabled(GHOSTTY_MODE_BRACKETED_PASTE);

	size_t needed = 0;
	ghostty_paste_encode(data.data(), static_cast<size_t>(data.size()), bracketed, nullptr, 0, &needed);
	if (needed == 0) return;
	QByteArray out(static_cast<qsizetype>(needed), '\0');
	size_t written = 0;
	if (ghostty_paste_encode(data.data(), static_cast<size_t>(data.size()), bracketed, reinterpret_cast<uint8_t*>(out.data()), needed, &written) != GHOSTTY_SUCCESS) return;
	out.truncate(static_cast<qsizetype>(written));
	this->setScrollOffset(0);
	this->mPty.write(out);
}

void TerminalItem::pasteClipboard() {
	this->pasteText(QGuiApplication::clipboard()->text());
}

// ---- drag and drop ------------------------------------------------------------

bool TerminalItem::acceptDrag(QDropEvent* event) const {
	const auto* data = event->mimeData();
	const bool fits = this->mPty.running() && (event->possibleActions() & Qt::CopyAction) && (data->hasUrls() || data->hasText());
	if (fits) event->setDropAction(Qt::CopyAction);
	event->setAccepted(fits);
	return fits;
}

void TerminalItem::dragEnterEvent(QDragEnterEvent* event) { this->acceptDrag(event); }

void TerminalItem::dragMoveEvent(QDragMoveEvent* event) { this->acceptDrag(event); }

// Goes in like a paste, at the cursor: files as their paths, links as their address.
void TerminalItem::dropEvent(QDropEvent* event) {
	if (!this->acceptDrag(event)) return;
	QStringList words;
	for (const auto& url: event->mimeData()->urls()) {
		words << (url.isLocalFile() ? quoteForShell(url.toLocalFile()) : QString::fromUtf8(url.toEncoded()));
	}
	this->pasteText(words.isEmpty() ? event->mimeData()->text() : words.join(' '));
	this->forceActiveFocus(Qt::OtherFocusReason);
}

// ---- painting ---------------------------------------------------------------

void TerminalItem::beginFrame() {
	ghostty_render_state_begin_update(this->mRender, this->mTerm);
	this->mFrameTop = static_cast<int>(this->scrollbar().offset);

	GhosttyKittyGraphics graphics = nullptr;
	uint64_t generation = 0;
	if (ghostty_terminal_get(this->mTerm, GHOSTTY_TERMINAL_DATA_KITTY_GRAPHICS, &graphics) == GHOSTTY_SUCCESS) {
		ghostty_kitty_graphics_get(graphics, GHOSTTY_KITTY_GRAPHICS_DATA_GENERATION, &generation);
	}
	if (generation == 0) { // no image so far
		this->mFrameImages.clear();
		return;
	}
	// The pixels have to be copied before the terminal changes, and where they go is known after this.
	ghostty_render_state_end_update(this->mRender);
	this->mFrameImages.read(this->mRender, this->mTerm, this->mWriter, this->mCellPixels);
}

// Runs for every painted frame, so animations stand still while nobody sees them.
void TerminalItem::tickAnimations() {
	GhosttyKittyGraphics graphics = nullptr;
	if (ghostty_terminal_get(this->mTerm, GHOSTTY_TERMINAL_DATA_KITTY_GRAPHICS, &graphics) != GHOSTTY_SUCCESS) return;
	static const auto clock = [] {
		QElapsedTimer t;
		t.start();
		return t;
	}();
	const auto now = static_cast<uint64_t>(clock.elapsed());
	uint64_t next = 0;
	if (ghostty_kitty_graphics_animation_tick(graphics, now, &next) != GHOSTTY_SUCCESS) return;
	const int wait = static_cast<int>(std::clamp<uint64_t>(next > now ? next - now : 0, AnimationMinMs, 60000));
	QMetaObject::invokeMethod(this, [this, wait] { this->mAnimation.start(wait); }, Qt::QueuedConnection);
}

// Without a graphics card (in a virtual machine, say) Mesa emulates OpenGL. Painting through that
// crashes once a second window is open and leaves old text behind, so the picture is painted in
// memory there. Only the render thread can ask for the renderer.
QSGNode* TerminalItem::updatePaintNode(QSGNode* node, UpdatePaintNodeData* data) {
	if (!node && this->renderTarget() != QQuickPaintedItem::Image && emulatedOpenGl()) this->setRenderTarget(QQuickPaintedItem::Image);
	return QQuickPaintedItem::updatePaintNode(node, data);
}

void TerminalItem::paint(QPainter* p) {
	const bool allLinks = this->mAllLinksShown;
	std::unique_lock frame(this->mFrameLock, std::defer_lock);
	{
		const auto lock = this->lockTerminal();
		frame.lock();
		// While the program is in the middle of a frame, the last complete one is painted again.
		if (!this->mHeld) {
			this->tickAnimations();
			this->beginFrame();
			this->mFrameLinks.clear();
			if (allLinks) this->mFrameLinks = this->visibleLinks(); // underlined
			if (this->mHoverLink.valid()) this->mFrameLinks.push_back(this->mHoverLink);
			this->mFrameShowsMatches = !this->mMatches.empty() && this->searchShift(&this->mFrameShift);
		}
	}
	ghostty_render_state_end_update(this->mRender);
	const int top = this->mFrameTop;
	const int shift = this->mFrameShift;
	// First match that ends on or after a screen row; mMatches is ordered and does not overlap.
	auto firstMatchFrom = [this, shift](int y) {
		return std::lower_bound(this->mMatches.begin(), this->mMatches.end(), y, [shift](const SearchMatch& m, int row) {
			return m.endY + shift < row;
		});
	};

	auto colors = GHOSTTY_INIT_SIZED(GhosttyRenderStateColors);
	ghostty_render_state_get(this->mRender, GHOSTTY_RENDER_STATE_DATA_COLORS, &colors);
	const QColor defaultBg = fromRgb(colors.background);
	const QColor defaultFg = fromRgb(colors.foreground);

	p->setRenderHint(QPainter::TextAntialiasing, true);
	if (this->mPaintsBackground) p->fillRect(QRectF(0, 0, this->width(), this->height()), defaultBg);

	// Cells mostly start between two pixels on a scaled screen. What fills them goes to whole ones, so
	// that neighbors touch.
	const qreal scale = p->deviceTransform().m11();
	const auto pixelsOf = [this, scale](int x, int y, int columns) {
		const auto pixel = [scale](qreal v) { return qRound(v * scale); };
		const QPoint from(pixel(this->mPaddingX + x * this->mCellW), pixel(this->mPaddingY + y * this->mCellH));
		const QPoint to(pixel(this->mPaddingX + (x + columns) * this->mCellW), pixel(this->mPaddingY + (y + 1) * this->mCellH));
		return QRect(from, to - QPoint(1, 1));
	};
	const auto styleOf = [](const FrameCell& cell) {
		return static_cast<cellpainter::Glyphs::Style>((cell.style.flags & GHOSTTY_STYLE_FLAG_BOLD ? cellpainter::Glyphs::Bold : 0)
		                                               | (cell.style.flags & GHOSTTY_STYLE_FLAG_ITALIC ? cellpainter::Glyphs::Italic : 0));
	};
	const auto textOf = [](const FrameCell& cell) { return cell.text.isEmpty() ? QString::fromUcs4(&cell.character, 1) : cell.text; };
	const auto isBox = [this](const FrameCell& cell) { return this->mDrawBoxCharacters && cell.text.isEmpty() && boxdrawing::covers(cell.character); };

	auto cursor = GHOSTTY_INIT_SIZED(GhosttyRenderStateCursor);
	ghostty_render_state_get(this->mRender, GHOSTTY_RENDER_STATE_DATA_CURSOR, &cursor);

	const images::Geometry imageGeometry {
	    QRectF(this->mPaddingX, this->mPaddingY, this->mCols * this->mCellW, this->mRows * this->mCellH),
	    QSizeF(this->mCellW, this->mCellH), this->mCellPixels, this->mScale};
	this->mFrameImages.paint(p, GHOSTTY_IMAGE_LAYER_BELOW_BACKGROUND, imageGeometry);

	const auto cols = static_cast<size_t>(this->mCols);
	this->mFrameCells.resize(cols * static_cast<size_t>(this->mRows));
	FrameCell cursorCell;
	QColor contrastText, contrastBg, contrastResult; // neighbors mostly have the same colors

	ghostty_render_state_get(this->mRender, GHOSTTY_RENDER_STATE_DATA_ROW_ITERATOR, &this->mRowIter);
	int rows = 0;
	for (; rows < this->mRows && ghostty_render_state_row_iterator_next(this->mRowIter); rows++) {
		const int r = rows;
		const qreal y = this->mPaddingY + r * this->mCellH;
		const auto row = std::span(this->mFrameCells).subspan(static_cast<size_t>(r) * cols, cols);

		auto rowSelection = GHOSTTY_INIT_SIZED(GhosttyRenderStateRowSelection);
		const bool hasSelection = ghostty_render_state_row_get(this->mRowIter, GHOSTTY_RENDER_STATE_ROW_DATA_SELECTION, &rowSelection) == GHOSTTY_SUCCESS;
		ghostty_render_state_row_get(this->mRowIter, GHOSTTY_RENDER_STATE_ROW_DATA_CELLS, &this->mRowCells);

		int c = 0;
		for (; c < this->mCols && ghostty_render_state_row_cells_next(this->mRowCells); c++) {
			auto& cell = row[static_cast<size_t>(c)];
			GhosttyCell raw = 0;
			ghostty_render_state_row_cells_get(this->mRowCells, GHOSTTY_RENDER_STATE_ROW_CELLS_DATA_RAW, &raw);
			GhosttyCellWide wide = GHOSTTY_CELL_WIDE_NARROW;
			ghostty_cell_get(raw, GHOSTTY_CELL_DATA_WIDE, &wide);
			cell.width = wide == GHOSTTY_CELL_WIDE_WIDE ? 2 : 1;

			cell.style = {};
			ghostty_render_state_row_cells_get(this->mRowCells, GHOSTTY_RENDER_STATE_ROW_CELLS_DATA_STYLE, &cell.style);
			GhosttyColorRgb rgb {};
			cell.fg = ghostty_render_state_row_cells_get(this->mRowCells, GHOSTTY_RENDER_STATE_ROW_CELLS_DATA_FG_COLOR, &rgb) == GHOSTTY_SUCCESS ? fromRgb(rgb) : defaultFg;
			cell.bg = ghostty_render_state_row_cells_get(this->mRowCells, GHOSTTY_RENDER_STATE_ROW_CELLS_DATA_BG_COLOR, &rgb) == GHOSTTY_SUCCESS ? fromRgb(rgb) : defaultBg;
			if (cell.style.flags & GHOSTTY_STYLE_FLAG_INVERSE) std::swap(cell.fg, cell.bg);
			cell.selected = hasSelection && c >= rowSelection.start_x && c <= rowSelection.end_x;
			cell.link = false;
			if (allLinks) ghostty_cell_get(raw, GHOSTTY_CELL_DATA_HAS_HYPERLINK, &cell.link);
			cell.character = 0;
			cell.text.clear();
			if (wide != GHOSTTY_CELL_WIDE_SPACER_TAIL && wide != GHOSTTY_CELL_WIDE_SPACER_HEAD
			    && !(cell.style.flags & GHOSTTY_STYLE_FLAG_INVISIBLE)) {
				uint32_t codepoints[16];
				GhosttyCodepointBuffer graphemes {codepoints, 16, 0};
				const auto result = ghostty_render_state_row_cells_get(this->mRowCells, GHOSTTY_RENDER_STATE_ROW_CELLS_DATA_GRAPHEMES_BUF, &graphemes);
				if ((result == GHOSTTY_SUCCESS || result == GHOSTTY_OUT_OF_SPACE) && graphemes.len > 0 && codepoints[0] != images::Placeholder) {
					cell.character = codepoints[0];
					if (graphemes.len > 1) cell.text = QString::fromUcs4(reinterpret_cast<const char32_t*>(codepoints), static_cast<qsizetype>(std::min<size_t>(graphemes.len, 16)));
				}
			}

			if (cell.selected) {
				cell.bg = this->mSelectionColor;
				cell.fg = this->mSelectionText;
				continue;
			}
			if (this->mMinimumContrast > 1 && !contrast::isGraphic(cell.character)) {
				if (cell.fg != contrastText || cell.bg != contrastBg) {
					contrastText = cell.fg;
					contrastBg = cell.bg;
					contrastResult = contrast::readable(cell.fg, cell.bg, this->mMinimumContrast);
				}
				cell.fg = contrastResult;
			}
			// After the contrast, so that faint text stays fainter than the rest.
			if (cell.style.flags & GHOSTTY_STYLE_FLAG_FAINT) cell.fg = mix(cell.bg, cell.fg, 0.6);
		}
		for (; c < this->mCols; c++) row[static_cast<size_t>(c)] = FrameCell {0, {}, defaultFg, defaultBg, {}, 1, false};

		// search matches; a selection stays on top
		if (this->mFrameShowsMatches) {
			const int sy = top + r;
			for (auto it = firstMatchFrom(sy); it != this->mMatches.end() && it->startY + shift <= sy; ++it) {
				const bool current = it - this->mMatches.begin() == this->mCurrentMatch;
				const int from = it->startY + shift == sy ? it->startX : 0;
				const int to = it->endY + shift == sy ? std::min(it->endX, this->mCols - 1) : this->mCols - 1;
				for (int x = from; x <= to; x++) {
					auto& cell = row[static_cast<size_t>(x)];
					if (cell.selected) continue;
					cell.bg = current ? this->mCurrentMatchColor : this->mMatchColor;
					cell.fg = current ? this->mCurrentMatchText : this->mMatchText;
				}
			}
		}

		for (const auto& link: this->mFrameLinks) {
			const int sy = top + r;
			if (sy >= link.startY && sy <= link.endY) {
				const int from = sy == link.startY ? link.startX : 0;
				const int to = sy == link.endY ? std::min(link.endX, this->mCols - 1) : this->mCols - 1;
				for (int x = from; x <= to; x++) row[static_cast<size_t>(x)].link = true;
			}
		}

		if (cursor.viewport_has_value && cursor.viewport_y == r && cursor.viewport_x < this->mCols) {
			cursorCell = row[cursor.viewport_x];
		}

		// backgrounds, merged into runs
		for (int x = 0; x < this->mCols;) {
			const auto bg = row[static_cast<size_t>(x)].bg;
			int end = x + 1;
			while (end < this->mCols && row[static_cast<size_t>(end)].bg == bg) end++;
			if (bg != defaultBg) this->mFrameRects.add(pixelsOf(x, r, end - x), bg);
			x = end;
		}
	}

	this->mFrameRects.flush(p, scale);

	this->mFrameImages.paint(p, GHOSTTY_IMAGE_LAYER_BELOW_TEXT, imageGeometry);

	// glyphs
	const bool cursorShown = cursor.visible && !this->mEnded && cursor.viewport_has_value;
	std::u32string word;
	for (int r = 0; r < rows; r++) {
		// What may be drawn together with its neighbors. The character at the cursor stands alone, so that
		// it can be told apart while editing.
		const auto joins = [&](int x, const FrameCell& cell) {
			return cell.character > U' ' && cell.text.isEmpty() && cell.width == 1 && !isBox(cell)
			    && !(cursorShown && cursor.viewport_y == r && cursor.viewport_x == x)
			    && this->mFrameGlyphs.has(cell.character, styleOf(cell));
		};
		for (int x = 0; x < this->mCols; x++) {
			const auto& cell = this->mFrameCells[static_cast<size_t>(r) * cols + static_cast<size_t>(x)];
			if (cell.character == 0 || (cell.character == U' ' && cell.text.isEmpty())) continue;
			if (isBox(cell)) {
				boxdrawing::draw(cell.character, pixelsOf(x, r, 1), cell.fg, this->mFrameRects);
				continue;
			}
			const QPointF at(x * this->mCellW, r * this->mCellH);
			const auto style = styleOf(cell);
			if (this->mLigatures && joins(x, cell)) {
				word.assign(1, cell.character);
				for (int next = x + 1; next < this->mCols; next++) {
					const auto& other = this->mFrameCells[static_cast<size_t>(r) * cols + static_cast<size_t>(next)];
					if (styleOf(other) != style || other.fg != cell.fg || !joins(next, other)) break;
					word += other.character;
				}
				if (word.size() > 1) {
					this->mFrameGlyphs.addJoined(word, style, cell.fg, at, this->mCellW);
					x += static_cast<int>(word.size()) - 1;
					continue;
				}
			}
			if (cell.text.isEmpty() && this->mFrameGlyphs.add(cell.character, style, cell.fg, at)) continue;
			p->setFont(this->mFrameGlyphs.font(style));
			p->setPen(cell.fg);
			p->drawText(QPointF(this->mPaddingX, this->mPaddingY + this->mAscent) + at, textOf(cell));
		}
	}
	this->mFrameRects.flush(p, scale);
	this->mFrameGlyphs.flush(p, QPointF(this->mPaddingX, this->mPaddingY + this->mAscent));

	// decorations
	for (int r = 0; r < rows; r++) {
		const qreal y = this->mPaddingY + r * this->mCellH;
		const auto row = std::span(this->mFrameCells).subspan(static_cast<size_t>(r) * cols, cols);
		for (int x = 0; x < this->mCols; x++) {
			const auto& cell = row[static_cast<size_t>(x)];
			const qreal cx = this->mPaddingX + x * this->mCellW;
			const qreal w = cell.width * this->mCellW;
			const auto flags = cell.style.flags;

			const int underline = GHOSTTY_STYLE_UNDERLINE(cell.style);
			if (cell.link && underline != GHOSTTY_SGR_UNDERLINE_SINGLE) {
				p->setPen(QPen(cell.fg, 1));
				const qreal uy = std::min(y + this->mAscent + 1.5, y + this->mCellH - 1);
				p->drawLine(QPointF(cx, uy), QPointF(cx + w, uy));
			}
			if (underline != GHOSTTY_SGR_UNDERLINE_NONE) {
				QColor color = cell.fg;
				if (cell.style.underline_color.tag == GHOSTTY_STYLE_COLOR_RGB) color = fromRgb(cell.style.underline_color.value.rgb);
				else if (cell.style.underline_color.tag == GHOSTTY_STYLE_COLOR_PALETTE) color = fromRgb(colors.palette[cell.style.underline_color.value.palette]);
				const qreal uy = std::min(y + this->mAscent + 1.5, y + this->mCellH - 1);
				QPen pen(color, 1);
				if (underline == GHOSTTY_SGR_UNDERLINE_DOTTED) pen.setStyle(Qt::DotLine);
				else if (underline == GHOSTTY_SGR_UNDERLINE_DASHED) pen.setStyle(Qt::DashLine);
				p->setPen(pen);
				if (underline == GHOSTTY_SGR_UNDERLINE_CURLY) {
					QPainterPath wave;
					wave.moveTo(cx, uy);
					for (qreal dx = 0; dx < w; dx += 2) wave.lineTo(cx + dx + 2, uy + ((static_cast<int>(dx / 2) % 2) ? -1 : 1));
					p->setRenderHint(QPainter::Antialiasing, true);
					p->drawPath(wave);
					p->setRenderHint(QPainter::Antialiasing, false);
				} else {
					p->drawLine(QPointF(cx, uy), QPointF(cx + w, uy));
					if (underline == GHOSTTY_SGR_UNDERLINE_DOUBLE) p->drawLine(QPointF(cx, uy + 2), QPointF(cx + w, uy + 2));
				}
			}
			if (flags & GHOSTTY_STYLE_FLAG_STRIKETHROUGH) {
				p->setPen(cell.fg);
				const qreal sy = y + this->mCellH / 2;
				p->drawLine(QPointF(cx, sy), QPointF(cx + w, sy));
			}
			if (flags & GHOSTTY_STYLE_FLAG_OVERLINE) {
				p->setPen(cell.fg);
				p->drawLine(QPointF(cx, y + 0.5), QPointF(cx + w, y + 0.5));
			}
		}
	}

	this->mFrameImages.paint(p, GHOSTTY_IMAGE_LAYER_ABOVE_TEXT, imageGeometry);

	// cursor
	this->mCursorBlinking = cursor.blinking;
	const bool focused = this->hasActiveFocus();
	if (this->mPasswordLock && this->passwordInput() && !this->mEnded && cursor.viewport_has_value) {
		// Always there, also if the program hides its cursor, and without blinking. It may reach into
		// the next cell, but not past the last column.
		const qreal scale = std::min(this->mCellH * 0.85 / LockBounds.height(), this->mCellW * 2 / LockBounds.width());
		const qreal w = LockBounds.width() * scale;
		const qreal x = std::max(0.0, std::min(cursor.viewport_x * this->mCellW, this->mCols * this->mCellW - w));
		const qreal y = cursor.viewport_y * this->mCellH + (this->mCellH - LockBounds.height() * scale) / 2;
		p->save();
		p->setRenderHint(QPainter::Antialiasing, true);
		p->translate(this->mPaddingX + x, this->mPaddingY + y);
		p->scale(scale, scale);
		p->translate(-LockBounds.topLeft());
		p->fillPath(lockShape(), colors.cursor_has_value ? fromRgb(colors.cursor) : this->mCursorColor);
		p->restore();
	} else if (cursor.visible && !this->mEnded && cursor.viewport_has_value && (!cursor.blinking || !focused || this->mBlinkOn)) {
		int col = cursor.viewport_x;
		int width = cursorCell.width;
		if (cursor.wide_tail && col > 0) {
			col--;
			width = 2;
		}
		const qreal x = this->mPaddingX + col * this->mCellW;
		const qreal y = this->mPaddingY + cursor.viewport_y * this->mCellH;
		const qreal w = width * this->mCellW;
		const QColor color = colors.cursor_has_value ? fromRgb(colors.cursor) : this->mCursorColor;

		switch (cursor.visual_style) {
		case GHOSTTY_CURSOR_STYLE_BAR: p->fillRect(QRectF(x, y, 2, this->mCellH), color); break;
		case GHOSTTY_CURSOR_STYLE_UNDERLINE: p->fillRect(QRectF(x, y + this->mCellH - 2, w, 2), color); break;
		default:
			if (!focused || cursor.visual_style == GHOSTTY_CURSOR_STYLE_BLOCK_HOLLOW) {
				p->setPen(QPen(color, 1));
				p->setBrush(Qt::NoBrush);
				p->drawRect(QRectF(x + 0.5, y + 0.5, w - 1, this->mCellH - 1));
			} else {
				p->fillRect(QRectF(x, y, w, this->mCellH), color);
				if (isBox(cursorCell)) {
					boxdrawing::draw(cursorCell.character, pixelsOf(col, cursor.viewport_y, width), defaultBg, this->mFrameRects);
					this->mFrameRects.flush(p, scale);
				} else if (cursorCell.character != 0) {
					p->setFont(this->mFrameGlyphs.font(styleOf(cursorCell)));
					p->setPen(defaultBg);
					p->drawText(QPointF(x, y + this->mAscent), textOf(cursorCell));
				}
			}
			break;
		}
	}

	ghostty_render_state_clean(this->mRender);
}

// ---- keyboard ---------------------------------------------------------------

void TerminalItem::sendText(const QString& text) {
	this->mPty.write(text.toUtf8());
}

// Encodes a key for the app the way it asked for (legacy xterm sequences, or the Kitty keyboard protocol).
bool TerminalItem::sendKey(QKeyEvent* e, GhosttyKeyAction action) {
	const auto lock = this->lockTerminal();
	const auto m = e->modifiers();
	auto info = keyInfo(e->key(), m & Qt::KeypadModifier);
	GhosttyMods mods = modsOf(m);
	if (e->key() == Qt::Key_Backtab) mods |= GHOSTTY_MODS_SHIFT;

	// The text the key types without Ctrl or Alt applied; control characters are left to the key code.
	const auto text = e->text();
	QString typed;
	if (!text.isEmpty() && text.at(0).unicode() >= 0x20 && text.at(0).unicode() != 0x7f) {
		typed = text;
	} else if (e->key() >= 0x20 && e->key() <= 0x7e) {
		const auto ch = QChar(e->key());
		typed = (mods & GHOSTTY_MODS_SHIFT) ? ch.toUpper() : ch.toLower();
	}
	if (info.key == GHOSTTY_KEY_UNIDENTIFIED && typed.isEmpty()) return false;
	if (info.unshifted == 0 && !typed.isEmpty() && !(mods & GHOSTTY_MODS_SHIFT)) info.unshifted = typed.toUcs4().value(0);

	this->mKeyText = typed.toUtf8();
	ghostty_key_event_set_action(this->mKeyEvent, action);
	ghostty_key_event_set_key(this->mKeyEvent, info.key);
	ghostty_key_event_set_mods(this->mKeyEvent, mods);
	ghostty_key_event_set_consumed_mods(this->mKeyEvent, !typed.isEmpty() ? (mods & GHOSTTY_MODS_SHIFT) : 0);
	ghostty_key_event_set_composing(this->mKeyEvent, false);
	ghostty_key_event_set_utf8(this->mKeyEvent, GhosttyString {reinterpret_cast<const uint8_t*>(this->mKeyText.constData()), static_cast<size_t>(this->mKeyText.size())});
	ghostty_key_event_set_unshifted_codepoint(this->mKeyEvent, info.unshifted);

	ghostty_key_encoder_set_from_terminal(this->mKeyEncoder, this->mTerm);
	uint8_t buf[128];
	size_t written = 0;
	if (ghostty_key_encoder_encode(this->mKeyEncoder, this->mKeyEvent, buf, sizeof(buf), &written) != GHOSTTY_SUCCESS) return false;
	if (written > 0) this->mPty.write(QByteArray(reinterpret_cast<const char*>(buf), static_cast<qsizetype>(written)));
	return true;
}

void TerminalItem::sendKeyCode(GhosttyKey key, GhosttyMods mods) {
	const auto lock = this->lockTerminal();
	this->mKeyText.clear();
	ghostty_key_event_set_action(this->mKeyEvent, GHOSTTY_KEY_ACTION_PRESS);
	ghostty_key_event_set_key(this->mKeyEvent, key);
	ghostty_key_event_set_mods(this->mKeyEvent, mods);
	ghostty_key_event_set_consumed_mods(this->mKeyEvent, 0);
	ghostty_key_event_set_utf8(this->mKeyEvent, GhosttyString {nullptr, 0});
	ghostty_key_event_set_unshifted_codepoint(this->mKeyEvent, 0);
	ghostty_key_encoder_set_from_terminal(this->mKeyEncoder, this->mTerm);
	uint8_t buf[64];
	size_t written = 0;
	if (ghostty_key_encoder_encode(this->mKeyEncoder, this->mKeyEvent, buf, sizeof(buf), &written) == GHOSTTY_SUCCESS && written > 0) {
		this->mPty.write(QByteArray(reinterpret_cast<const char*>(buf), static_cast<qsizetype>(written)));
	}
}

void TerminalItem::keyPressEvent(QKeyEvent* e) {
	const auto m = e->modifiers();
	const int key = e->key();
	const bool ctrl = m & Qt::ControlModifier;
	const bool shift = m & Qt::ShiftModifier;

	this->trackLinkKeys(e, true);
	if (this->middleScrolling()) {
		this->stopMiddleScroll();
		if (key == Qt::Key_Escape) { e->accept(); return; }
	}
	if (isModifierKey(key)) { e->ignore(); return; }

	// app shortcuts
	if (shift && !ctrl && key == Qt::Key_Insert) { this->pasteClipboard(); e->accept(); return; }
	if (ctrl && !shift && key == Qt::Key_Insert) { this->copySelection(); e->accept(); return; }
	if (shift && !ctrl && key == Qt::Key_PageUp) { this->setScrollOffset(this->scrollOffset() + this->mRows - 1); emit this->scrolledByUser(); e->accept(); return; }
	if (shift && !ctrl && key == Qt::Key_PageDown) { this->setScrollOffset(this->scrollOffset() - (this->mRows - 1)); emit this->scrolledByUser(); e->accept(); return; }

	// Nobody is listening any more: Enter closes, Tab and the arrows go to the buttons, other keys do
	// nothing, so that typing on does not throw the output away.
	if (this->mEnded) {
		const bool enter = key == Qt::Key_Return || key == Qt::Key_Enter;
		if (enter && !(m & ~Qt::KeypadModifier) && !e->isAutoRepeat()) this->dismiss();
		const bool plain = !(m & (Qt::ControlModifier | Qt::AltModifier | Qt::MetaModifier));
		const bool back = key == Qt::Key_Backtab || (key == Qt::Key_Tab && shift);
		if (plain && (back || key == Qt::Key_Left)) emit this->endActionsRequested(-1);
		else if (plain && (key == Qt::Key_Tab || key == Qt::Key_Right)) emit this->endActionsRequested(1);
		e->accept();
		return;
	}

	this->clearSelection();
	this->setScrollOffset(0);
	this->mBlinkOn = true;

	if (this->sendKey(e, e->isAutoRepeat() ? GHOSTTY_KEY_ACTION_REPEAT : GHOSTTY_KEY_ACTION_PRESS)) {
		this->mKeysDown.insert(key);
		e->accept();
		return;
	}
	e->ignore();
}

// Only apps using the Kitty keyboard protocol hear releases; for the rest this writes nothing.
void TerminalItem::keyReleaseEvent(QKeyEvent* e) {
	this->trackLinkKeys(e, false);
	if (e->isAutoRepeat() || !this->mKeysDown.remove(e->key())) { e->ignore(); return; }
	this->sendKey(e, GHOSTTY_KEY_ACTION_RELEASE);
	e->accept();
}

void TerminalItem::focusInEvent(QFocusEvent* /*event*/) {
	this->mBlinkOn = true;
	if (this->modeEnabled(GHOSTTY_MODE_FOCUS_EVENT)) {
		uint8_t buf[8];
		size_t written = 0;
		if (ghostty_focus_encode(GHOSTTY_FOCUS_GAINED, buf, sizeof(buf), &written) == GHOSTTY_SUCCESS) {
			this->mPty.write(QByteArray(reinterpret_cast<const char*>(buf), static_cast<qsizetype>(written)));
		}
	}
	this->update();
}

void TerminalItem::focusOutEvent(QFocusEvent* /*event*/) {
	this->stopMiddleScroll();
	this->mKeysDown.clear();
	// Keys released elsewhere are never heard of.
	this->mPointerMods = Qt::NoModifier;
	this->updateHoveredLink();
	if (this->modeEnabled(GHOSTTY_MODE_FOCUS_EVENT)) {
		uint8_t buf[8];
		size_t written = 0;
		if (ghostty_focus_encode(GHOSTTY_FOCUS_LOST, buf, sizeof(buf), &written) == GHOSTTY_SUCCESS) {
			this->mPty.write(QByteArray(reinterpret_cast<const char*>(buf), static_cast<qsizetype>(written)));
		}
	}
	this->update();
}

// ---- mouse & selection ---------------------------------------------------------

GhosttyPoint TerminalItem::viewportPoint(const QPointF& p) const {
	const int col = std::clamp(static_cast<int>(std::floor((p.x() - this->mPaddingX) / this->mCellW)), 0, this->mCols - 1);
	const int row = std::clamp(static_cast<int>(std::floor((p.y() - this->mPaddingY) / this->mCellH)), 0, this->mRows - 1);
	return point(GHOSTTY_POINT_TAG_VIEWPORT, col, row);
}

bool TerminalItem::mouseTracking() const {
	if (this->mEnded) return false; // the output can be selected, whatever the program left on
	const auto lock = this->lockTerminal();
	bool tracking = false;
	ghostty_terminal_get(this->mTerm, GHOSTTY_TERMINAL_DATA_MOUSE_TRACKING, &tracking);
	return tracking;
}

bool TerminalItem::appTakesMouse(Qt::KeyboardModifiers mods) const {
	const auto lock = this->lockTerminal();
	if (!this->mouseTracking()) return false;
	if (!(mods & Qt::ShiftModifier)) return true;
	if (this->mMouseShiftCapture == QLatin1String("never")) return false;
	bool capture = false;
	return ghostty_terminal_get(this->mTerm, GHOSTTY_TERMINAL_DATA_MOUSE_SHIFT_CAPTURE, &capture) == GHOSTTY_SUCCESS && capture;
}

void TerminalItem::sendMouse(GhosttyMouseAction action, GhosttyMouseButton button, const QPointF& pos, Qt::KeyboardModifiers mods) {
	const auto lock = this->lockTerminal();
	ghostty_mouse_encoder_set_from_terminal(this->mMouseEncoder, this->mTerm);
	auto size = GHOSTTY_INIT_SIZED(GhosttyMouseEncoderSize);
	// In the pixels programs are told, for those that ask for the position in pixels.
	const qreal fx = this->mCellPixels.width() / this->mCellW;
	const qreal fy = this->mCellPixels.height() / this->mCellH;
	const int left = qRound(this->mPaddingX * fx);
	const int top = qRound(this->mPaddingY * fy);
	size.screen_width = static_cast<uint32_t>(this->width() * fx);
	size.screen_height = static_cast<uint32_t>(this->height() * fy);
	size.cell_width = static_cast<uint32_t>(this->mCellPixels.width());
	size.cell_height = static_cast<uint32_t>(this->mCellPixels.height());
	size.padding_left = static_cast<uint32_t>(left);
	size.padding_top = static_cast<uint32_t>(top);
	size.padding_right = static_cast<uint32_t>(std::max(0.0, this->width() * fx - left - this->mCols * this->mCellPixels.width()));
	size.padding_bottom = static_cast<uint32_t>(std::max(0.0, this->height() * fy - top - this->mRows * this->mCellPixels.height()));
	ghostty_mouse_encoder_set(this->mMouseEncoder, GHOSTTY_MOUSE_ENCODER_OPT_SIZE, &size);
	const bool anyPressed = this->mMouseButtonsDown > 0;
	ghostty_mouse_encoder_set(this->mMouseEncoder, GHOSTTY_MOUSE_ENCODER_OPT_ANY_BUTTON_PRESSED, &anyPressed);

	ghostty_mouse_event_set_action(this->mMouseEvent, action);
	if (button == GHOSTTY_MOUSE_BUTTON_UNKNOWN) ghostty_mouse_event_clear_button(this->mMouseEvent);
	else ghostty_mouse_event_set_button(this->mMouseEvent, button);
	ghostty_mouse_event_set_mods(this->mMouseEvent, modsOf(mods));
	ghostty_mouse_event_set_position(this->mMouseEvent, GhosttyMousePosition {
	    static_cast<float>(left + (pos.x() - this->mPaddingX) * fx), static_cast<float>(top + (pos.y() - this->mPaddingY) * fy)});

	uint8_t buf[64];
	size_t written = 0;
	if (ghostty_mouse_encoder_encode(this->mMouseEncoder, this->mMouseEvent, buf, sizeof(buf), &written) == GHOSTTY_SUCCESS && written > 0) {
		this->mPty.write(QByteArray(reinterpret_cast<const char*>(buf), static_cast<qsizetype>(written)));
	}
}

// Apps that turned on mouse reporting get the mouse; Shift mostly keeps it for selecting and the menu.
bool TerminalItem::forwardMouse(QMouseEvent* e, GhosttyMouseAction action) {
	if (!this->appTakesMouse(e->modifiers())) return false;

	auto buttonOf = [](Qt::MouseButton b) {
		switch (b) {
		case Qt::LeftButton: return GHOSTTY_MOUSE_BUTTON_LEFT;
		case Qt::MiddleButton: return GHOSTTY_MOUSE_BUTTON_MIDDLE;
		case Qt::RightButton: return GHOSTTY_MOUSE_BUTTON_RIGHT;
		default: return GHOSTTY_MOUSE_BUTTON_UNKNOWN;
		}
	};

	GhosttyMouseButton button = GHOSTTY_MOUSE_BUTTON_UNKNOWN;
	if (action == GHOSTTY_MOUSE_ACTION_MOTION) {
		if (e->buttons() & Qt::LeftButton) button = GHOSTTY_MOUSE_BUTTON_LEFT;
		else if (e->buttons() & Qt::MiddleButton) button = GHOSTTY_MOUSE_BUTTON_MIDDLE;
		else if (e->buttons() & Qt::RightButton) button = GHOSTTY_MOUSE_BUTTON_RIGHT;
	} else {
		button = buttonOf(e->button());
		if (button == GHOSTTY_MOUSE_BUTTON_UNKNOWN) return true;
		if (action == GHOSTTY_MOUSE_ACTION_PRESS) this->mMouseButtonsDown++;
		else this->mMouseButtonsDown = std::max(0, this->mMouseButtonsDown - 1);
	}
	this->sendMouse(action, button, e->position(), e->modifiers());
	return true;
}

void TerminalItem::mousePressEvent(QMouseEvent* e) {
	const auto lock = this->lockTerminal();
	this->forceActiveFocus(Qt::MouseFocusReason);
	this->mIgnoredRelease = Qt::NoButton;
	if (this->middleScrolling()) {
		this->stopMiddleScroll();
		this->mIgnoredRelease = e->button();
		e->accept();
		return;
	}
	if (this->forwardMouse(e, GHOSTTY_MOUSE_ACTION_PRESS)) { e->accept(); return; }

	if (e->button() == Qt::MiddleButton) {
		this->middlePress(e->position());
		e->accept();
		return;
	}

	if (e->button() == Qt::RightButton) {
		emit this->contextMenuRequested(e->position().x(), e->position().y());
		e->accept();
		return;
	}

	if (e->button() != Qt::LeftButton) { e->ignore(); return; }

	// A link opens when the button is let go on it. With Ctrl+click nothing is selected; a plain
	// click still selects when the mouse moves away before it is let go.
	this->mPressedLink.clear();
	if (this->linkKeysHeld(e->modifiers())) {
		this->mPressedLink = this->linkAtPosition(e->position()).uri;
		if (!this->mPressedLink.isEmpty() && this->mLinkClick != QLatin1String("click")) {
			this->clearSelection();
			e->accept();
			return;
		}
	}

	// Shift+click extends a selection; while an app takes the mouse, Shift already means selecting.
	if ((e->modifiers() & Qt::ShiftModifier) && !this->mouseTracking() && this->hasSelection()) {
		this->extendSelection(e->position());
	} else {
		this->startSelection(e->position());
	}
	e->accept();
}

void TerminalItem::mouseMoveEvent(QMouseEvent* e) {
	const auto lock = this->lockTerminal();
	if (this->mMiddleHeld) {
		this->mPointer = e->position();
		if (std::abs(this->mPointer.y() - this->mScrollOrigin.y()) > MiddleScrollStill) this->mMiddleDragged = true;
		e->accept();
		return;
	}
	if (this->forwardMouse(e, GHOSTTY_MOUSE_ACTION_MOTION)) { e->accept(); return; }
	if (!this->mSelecting) return;
	this->dragSelection(e->position());
	e->accept();
}

void TerminalItem::mouseReleaseEvent(QMouseEvent* e) {
	if (e->button() == std::exchange(this->mIgnoredRelease, Qt::NoButton)) { e->accept(); return; }
	if (e->button() == Qt::MiddleButton && this->mMiddleHeld) {
		this->mMiddleHeld = false;
		if (this->mMiddleDragged) this->stopMiddleScroll();
		e->accept();
		return;
	}
	if (const auto link = std::exchange(this->mMiddleLink, QString()); e->button() == Qt::MiddleButton && !link.isEmpty()) {
		if (this->linkAtPosition(e->position()).uri == link) this->openLink(link);
		e->accept();
		return;
	}
	if (this->forwardMouse(e, GHOSTTY_MOUSE_ACTION_RELEASE)) { e->accept(); return; }
	if (e->button() != Qt::LeftButton) return;
	if (this->mSelecting) this->endSelection(e->position());
	const auto pressed = std::exchange(this->mPressedLink, QString());
	if (!pressed.isEmpty() && !this->hasSelection() && this->linkAtPosition(e->position()).uri == pressed) {
		// The second click of a double click does not open it again.
		const bool again = pressed == this->mLastOpenedLink && this->mLastOpened.isValid()
		                && this->mLastOpened.elapsed() < QGuiApplication::styleHints()->mouseDoubleClickInterval();
		if (!again) this->openLink(pressed);
		this->mLastOpenedLink = pressed;
		this->mLastOpened.start();
		e->accept();
		return;
	}
	this->setPrimarySelectionText();
	e->accept();
}

// Qt delivers the second click of a double click as a press first, then this; the press did
// the work already (for apps too, which would otherwise hear the click twice).
void TerminalItem::mouseDoubleClickEvent(QMouseEvent* e) {
	e->accept();
}

void TerminalItem::setGestureGeometry(GhosttySelectionGestureEvent event, const QPointF& pos) const {
	GhosttySelectionGestureGeometry geometry {};
	geometry.columns = static_cast<uint32_t>(this->mCols);
	geometry.cell_width = static_cast<uint32_t>(std::max(1.0, this->mCellW));
	geometry.padding_left = static_cast<uint32_t>(this->mPaddingX);
	geometry.screen_height = static_cast<uint32_t>(std::max(1.0, this->height()));
	const GhosttySurfacePosition at {pos.x(), pos.y()};
	ghostty_selection_gesture_event_set(event, GHOSTTY_SELECTION_GESTURE_EVENT_OPT_GEOMETRY, &geometry);
	ghostty_selection_gesture_event_set(event, GHOSTTY_SELECTION_GESTURE_EVENT_OPT_POSITION, &at);
}

void TerminalItem::startSelection(const QPointF& pos) {
	const auto lock = this->lockTerminal();
	this->mExtending = false;
	GhosttyGridRef ref {};
	if (ghostty_terminal_grid_ref(this->mTerm, this->viewportPoint(pos), &ref) != GHOSTTY_SUCCESS) return;

	const GhosttySurfacePosition at {pos.x(), pos.y()};
	const uint64_t now = monotonicNs();
	const uint64_t interval = static_cast<uint64_t>(QGuiApplication::styleHints()->mouseDoubleClickInterval()) * 1000000;
	const double distance = std::max(1, QGuiApplication::styleHints()->mouseDoubleClickDistance());
	ghostty_selection_gesture_event_set(this->mPressEvent, GHOSTTY_SELECTION_GESTURE_EVENT_OPT_REF, &ref);
	ghostty_selection_gesture_event_set(this->mPressEvent, GHOSTTY_SELECTION_GESTURE_EVENT_OPT_POSITION, &at);
	ghostty_selection_gesture_event_set(this->mPressEvent, GHOSTTY_SELECTION_GESTURE_EVENT_OPT_TIME_NS, &now);
	ghostty_selection_gesture_event_set(this->mPressEvent, GHOSTTY_SELECTION_GESTURE_EVENT_OPT_REPEAT_INTERVAL_NS, &interval);
	ghostty_selection_gesture_event_set(this->mPressEvent, GHOSTTY_SELECTION_GESTURE_EVENT_OPT_REPEAT_DISTANCE, &distance);

	// One click selects nothing yet, two select the word, three the line.
	GhosttySelection selection {};
	if (ghostty_selection_gesture_event(this->mGesture, this->mTerm, this->mPressEvent, &selection) == GHOSTTY_SUCCESS) {
		this->setSelection(selection);
	} else {
		this->clearSelection();
	}
	this->mSelecting = true;
	this->mDragPos = pos;
}

void TerminalItem::extendSelection(const QPointF& pos) {
	const auto lock = this->lockTerminal();
	GhosttySelection current {};
	GhosttySelection ordered {};
	GhosttyGridRef ref {};
	if (ghostty_terminal_get(this->mTerm, GHOSTTY_TERMINAL_DATA_SELECTION, &current) != GHOSTTY_SUCCESS
	    || ghostty_terminal_selection_ordered(this->mTerm, &current, GHOSTTY_SELECTION_ORDER_FORWARD, &ordered) != GHOSTTY_SUCCESS
	    || ghostty_terminal_grid_ref(this->mTerm, this->viewportPoint(pos), &ref) != GHOSTTY_SUCCESS) {
		this->startSelection(pos);
		return;
	}
	// A click before the selection moves its start, any other its end.
	GhosttySelection probe {};
	probe.start = ordered.start;
	probe.end = ref;
	GhosttySelectionOrder order = GHOSTTY_SELECTION_ORDER_FORWARD;
	ghostty_terminal_selection_order(this->mTerm, &probe, &order);
	const GhosttyGridRef keep = order == GHOSTTY_SELECTION_ORDER_REVERSE ? ordered.end : ordered.start;

	GhosttyPointCoordinate keepAt {};
	if (ghostty_terminal_point_from_grid_ref(this->mTerm, &keep, GHOSTTY_POINT_TAG_SCREEN, &keepAt) != GHOSTTY_SUCCESS) return;
	ghostty_tracked_grid_ref_free(this->mAnchor);
	this->mAnchor = nullptr;
	if (ghostty_terminal_grid_ref_track(this->mTerm, point(GHOSTTY_POINT_TAG_SCREEN, keepAt.x, static_cast<int>(keepAt.y)), &this->mAnchor) != GHOSTTY_SUCCESS) return;

	// The next click starts counting anew.
	ghostty_selection_gesture_reset(this->mGesture, this->mTerm);
	this->mExtending = true;
	this->mSelecting = true;
	this->dragSelection(pos);
}

void TerminalItem::dragSelection(const QPointF& pos) {
	const auto lock = this->lockTerminal();
	this->mDragPos = pos;
	GhosttyGridRef ref {};
	if (ghostty_terminal_grid_ref(this->mTerm, this->viewportPoint(pos), &ref) != GHOSTTY_SUCCESS) return;

	GhosttySelection selection {};
	bool selected = false;
	if (this->mExtending) {
		selected = this->mAnchor && ghostty_tracked_grid_ref_snapshot(this->mAnchor, &selection.start) == GHOSTTY_SUCCESS;
		selection.end = ref;
	} else {
		ghostty_selection_gesture_event_set(this->mDragEvent, GHOSTTY_SELECTION_GESTURE_EVENT_OPT_REF, &ref);
		this->setGestureGeometry(this->mDragEvent, pos);
		selected = ghostty_selection_gesture_event(this->mGesture, this->mTerm, this->mDragEvent, &selection) == GHOSTTY_SUCCESS;
	}
	if (selected) {
		this->setSelection(selection);
	} else {
		// Back on the cell where a plain click started: nothing is selected.
		ghostty_terminal_set(this->mTerm, GHOSTTY_TERMINAL_OPT_SELECTION, nullptr);
		this->update();
	}
	this->updateAutoscroll();
}

void TerminalItem::endSelection(const QPointF& pos) {
	const auto lock = this->lockTerminal();
	this->mAutoscroll.stop();
	if (!this->mExtending) {
		GhosttyGridRef ref {};
		if (ghostty_terminal_grid_ref(this->mTerm, this->viewportPoint(pos), &ref) == GHOSTTY_SUCCESS) {
			ghostty_selection_gesture_event_set(this->mReleaseEvent, GHOSTTY_SELECTION_GESTURE_EVENT_OPT_REF, &ref);
		} else {
			ghostty_selection_gesture_event_set(this->mReleaseEvent, GHOSTTY_SELECTION_GESTURE_EVENT_OPT_REF, nullptr);
		}
		ghostty_selection_gesture_event(this->mGesture, this->mTerm, this->mReleaseEvent, nullptr);
	}
	this->mSelecting = false;
	this->mExtending = false;
}

int TerminalItem::autoscrollDirection() const {
	if (!this->mSelecting) return 0;
	if (this->mExtending) {
		if (this->mDragPos.y() < this->mPaddingY) return -1;
		if (this->mDragPos.y() >= this->mPaddingY + this->mRows * this->mCellH) return 1;
		return 0;
	}
	const auto lock = this->lockTerminal();
	GhosttySelectionGestureAutoscroll direction = GHOSTTY_SELECTION_GESTURE_AUTOSCROLL_NONE;
	ghostty_selection_gesture_get(this->mGesture, this->mTerm, GHOSTTY_SELECTION_GESTURE_DATA_AUTOSCROLL, &direction);
	if (direction == GHOSTTY_SELECTION_GESTURE_AUTOSCROLL_UP) return -1;
	if (direction == GHOSTTY_SELECTION_GESTURE_AUTOSCROLL_DOWN) return 1;
	return 0;
}

// Past the top or bottom edge the view scrolls along, faster the further out the pointer is.
void TerminalItem::updateAutoscroll() {
	const int direction = this->autoscrollDirection();
	if (direction == 0 || this->altScreen()) {
		this->mAutoscroll.stop();
		return;
	}
	const qreal beyond = direction < 0 ? this->mPaddingY - this->mDragPos.y()
	                                   : this->mDragPos.y() - (this->mPaddingY + this->mRows * this->mCellH);
	const int rowsOut = static_cast<int>(std::max(0.0, beyond) / std::max(1.0, this->mCellH));
	this->mAutoscroll.setInterval(std::max(10, AutoscrollMs - rowsOut * 10));
	if (!this->mAutoscroll.isActive()) this->mAutoscroll.start();
}

void TerminalItem::autoscrollTick() {
	const auto lock = this->lockTerminal();
	const int direction = this->autoscrollDirection();
	if (direction == 0 || this->altScreen()) {
		this->mAutoscroll.stop();
		return;
	}
	if (this->mExtending) {
		this->setScrollOffset(this->scrollOffset() - direction);
		this->dragSelection(this->mDragPos);
	} else {
		const auto viewport = this->viewportPoint(this->mDragPos).value.coordinate;
		ghostty_selection_gesture_event_set(this->mTickEvent, GHOSTTY_SELECTION_GESTURE_EVENT_OPT_VIEWPORT, &viewport);
		this->setGestureGeometry(this->mTickEvent, this->mDragPos);
		GhosttySelection selection {};
		if (ghostty_selection_gesture_event(this->mGesture, this->mTerm, this->mTickEvent, &selection) == GHOSTTY_SUCCESS) {
			this->setSelection(selection);
		}
		// The tick scrolled the view itself.
		this->setScrollOffset(this->scrollOffset()); // keeps it inside scrollbackLines
		this->refreshScrollState();
		this->updateAutoscroll();
	}
	emit this->scrolledByUser();
	this->update();
}

void TerminalItem::setMiddleClick(const QString& v) {
	if (v == this->mMiddleClick) return;
	this->mMiddleClick = v;
	this->stopMiddleScroll();
	emit this->middleClickChanged();
}

void TerminalItem::middlePress(const QPointF& pos) {
	if (this->mMiddleClick != QLatin1String("scroll") || this->altScreen()) {
		this->pasteText(QGuiApplication::clipboard()->text(QClipboard::Selection));
		return;
	}
	if (const auto link = this->linkAtPosition(pos).uri; !link.isEmpty() && this->canOpenLink(link)) {
		this->mMiddleLink = link;
		return;
	}
	if (this->scrollbackCount() == 0) return;
	this->mScrollOrigin = pos;
	this->mPointer = pos;
	this->mMiddleRows = 0;
	this->mMiddleHeld = true;
	this->mMiddleDragged = false;
	this->mMiddleClock.start();
	this->mMiddleScroll.start();
	this->updatePointerShape();
	emit this->middleScrollingChanged();
}

void TerminalItem::stopMiddleScroll() {
	if (!this->middleScrolling()) return;
	this->mMiddleScroll.stop();
	this->mMiddleHeld = false;
	this->updatePointerShape();
	emit this->middleScrollingChanged();
}

// Scrolls towards the pointer, faster the further it is from where the button went down.
void TerminalItem::middleScrollTick() {
	const auto lock = this->lockTerminal();
	if (this->altScreen()) {
		this->stopMiddleScroll();
		return;
	}
	const qreal seconds = std::min<qreal>(static_cast<qreal>(this->mMiddleClock.restart()) / 1000, 0.1);
	const qreal away = this->mPointer.y() - this->mScrollOrigin.y();
	const qreal beyond = std::abs(away) - MiddleScrollStill;
	if (beyond <= 0) {
		this->mMiddleRows = 0;
		return;
	}
	const qreal speed = 4 * std::pow(beyond / std::max(1.0, this->mCellH), 1.5); // rows per second
	this->mMiddleRows += (away < 0 ? speed : -speed) * seconds;
	const int rows = static_cast<int>(this->mMiddleRows);
	if (rows == 0) return;
	this->mMiddleRows -= rows;
	this->setScrollOffset(this->scrollOffset() + rows);
	emit this->scrolledByUser();
}

void TerminalItem::hoverEnterEvent(QHoverEvent* e) {
	this->mPointerInside = true;
	this->mPointer = e->position();
	this->mPointerMods = e->modifiers();
	this->updateHoveredLink();
	e->ignore();
}

void TerminalItem::hoverLeaveEvent(QHoverEvent* e) {
	this->mPointerInside = false;
	this->updateHoveredLink();
	e->ignore();
}

void TerminalItem::hoverMoveEvent(QHoverEvent* e) {
	// Qt Quick repeats hover events after frames with the keys it last saw, which lag one key
	// behind on Wayland: without a move, the keys followed from the keyboard stay.
	if (!this->mPointerInside || e->position() != this->mPointer) this->mPointerMods = e->modifiers();
	this->mPointerInside = true;
	this->mPointer = e->position();
	this->updateHoveredLink();
	if (!this->mouseTracking()) { e->ignore(); return; }
	// The encoder only reports motion if the app asked for it.
	this->sendMouse(GHOSTTY_MOUSE_ACTION_MOTION, GHOSTTY_MOUSE_BUTTON_UNKNOWN, e->position(), e->modifiers());
}

void TerminalItem::wheelEvent(QWheelEvent* e) {
	this->stopMiddleScroll();
	this->mWheelAccum += e->angleDelta().y();
	const int steps = this->mWheelAccum / 120;
	if (steps == 0) { e->accept(); return; }
	this->mWheelAccum -= steps * 120;

	const bool force = e->modifiers() & Qt::ShiftModifier;
	// Ctrl+wheel zooms, unless the app takes the mouse.
	if (this->mZoomWheel && (e->modifiers() & Qt::ControlModifier) && !this->mouseTracking()) {
		emit this->zoomRequested(steps);
		e->accept();
		return;
	}
	if (this->appTakesMouse(e->modifiers())) {
		const auto button = steps > 0 ? GHOSTTY_MOUSE_BUTTON_FOUR : GHOSTTY_MOUSE_BUTTON_FIVE;
		for (int i = 0; i < std::abs(steps); i++) this->sendMouse(GHOSTTY_MOUSE_ACTION_PRESS, button, e->position(), e->modifiers());
	} else if (this->altScreen() && !force) {
		// Full-screen apps without mouse support: wheel acts like the arrow keys.
		for (int i = 0; i < std::abs(steps) * WheelLines; i++) {
			this->sendKeyCode(steps > 0 ? GHOSTTY_KEY_ARROW_UP : GHOSTTY_KEY_ARROW_DOWN, 0);
		}
	} else {
		this->setScrollOffset(this->scrollOffset() + steps * WheelLines);
		emit this->scrolledByUser();
	}
	e->accept();
}

// ---- links ------------------------------------------------------------------------

bool TerminalItem::canOpenLink(const QString& link) const {
	return link.startsWith('/') ? QFileInfo::exists(link) : links::openableUrl(link).isValid();
}

bool TerminalItem::openLink(const QString& link) const {
	if (link.startsWith('/')) return localfile::open(link);
	const auto url = links::openableUrl(link);
	if (!url.isValid()) return false;
	if (url.isLocalFile() && localfile::isProgram(url.toLocalFile())) return localfile::open(url.toLocalFile());
	return QDesktopServices::openUrl(url);
}

QString TerminalItem::linkAt(qreal x, qreal y) const {
	return this->linkAtPosition({x, y}).uri;
}

bool TerminalItem::linkKeysHeld(Qt::KeyboardModifiers mods) const {
	if (this->mLinkClick == QLatin1String("off")) return false;
	Qt::KeyboardModifiers needed;
	if (this->mLinkClick != QLatin1String("click")) needed |= Qt::ControlModifier;
	if ((mods & needed) != needed) return false;
	// An app that takes the mouse gets plain clicks; Shift keeps them here, as for selecting.
	return !this->appTakesMouse(mods);
}

TerminalItem::Link TerminalItem::linkAtPosition(const QPointF& p) const {
	if (this->mLinkClick == QLatin1String("off")) return {};
	const int col = static_cast<int>(std::floor((p.x() - this->mPaddingX) / this->mCellW));
	const int row = static_cast<int>(std::floor((p.y() - this->mPaddingY) / this->mCellH));
	if (col < 0 || col >= this->mCols || row < 0 || row >= this->mRows) return {};
	return this->linkAtCell(col, row);
}

// A hyperlink a program set (OSC 8) wins over what is written in the text.
TerminalItem::Link TerminalItem::linkAtCell(int col, int viewportRow) const {
	const auto lock = this->lockTerminal();
	const int y = static_cast<int>(this->scrollbar().offset) + viewportRow;
	auto link = this->hyperlinkAt(col, y);
	if (!link.valid()) link = this->writtenLinkAt(col, y);
	return link;
}

QString TerminalItem::hyperlinkUri(int x, int y) const {
	const auto lock = this->lockTerminal();
	GhosttyGridRef ref {};
	if (ghostty_terminal_grid_ref(this->mTerm, point(GHOSTTY_POINT_TAG_SCREEN, x, y), &ref) != GHOSTTY_SUCCESS) return {};
	uint8_t buf[512];
	size_t len = 0;
	const auto result = ghostty_grid_ref_hyperlink_uri(&ref, buf, sizeof(buf), &len);
	if (result == GHOSTTY_SUCCESS) return QString::fromUtf8(reinterpret_cast<const char*>(buf), static_cast<qsizetype>(len));
	if (result != GHOSTTY_OUT_OF_SPACE) return {};
	QByteArray big(static_cast<qsizetype>(len), '\0');
	if (ghostty_grid_ref_hyperlink_uri(&ref, reinterpret_cast<uint8_t*>(big.data()), len, &len) != GHOSTTY_SUCCESS) return {};
	return QString::fromUtf8(big.constData(), static_cast<qsizetype>(len));
}

// The run of cells around (x, y) that carry the same hyperlink, across rows.
TerminalItem::Link TerminalItem::hyperlinkAt(int x, int y) const {
	const auto lock = this->lockTerminal();
	auto uri = this->hyperlinkUri(x, y);
	if (uri.isEmpty() && x > 0) {
		// The right half of a wide character belongs to the cell before it.
		uri = this->hyperlinkUri(x - 1, y);
		if (!uri.isEmpty()) x--;
	}
	if (uri.isEmpty()) return {};

	const int first = this->historyRows() - this->scrollbackCount();
	const int total = static_cast<int>(this->scrollbar().total);
	const int maxCells = MaxLinkRows * this->mCols;
	Link link {y, x, y, x, uri};
	// Walks cell by cell while the link goes on; a cell between two parts of it (the empty half
	// of a wide character) does not end it.
	auto walk = [&](int dir, int* endX, int* endY) {
		int cx = *endX;
		int cy = *endY;
		for (int i = 0; i < maxCells; i++) {
			cx += dir;
			if (cx < 0) { cx = this->mCols - 1; cy--; }
			if (cx >= this->mCols) { cx = 0; cy++; }
			if (cy < first || cy >= total) return;
			if (this->hyperlinkUri(cx, cy) == uri) {
				*endX = cx;
				*endY = cy;
			} else if (std::abs((cy - *endY) * this->mCols + (cx - *endX)) > 1) {
				return; // two cells in a row without it
			}
		}
	};
	walk(-1, &link.startX, &link.startY);
	walk(1, &link.endX, &link.endY);
	return link;
}

QString TerminalItem::resolveFile(const QString& name) const {
	auto& names = this->mFileNames;
	if (!names.age.isValid() || names.age.hasExpired(FileNamesMs)) {
		names.age.start();
		names.directory = this->currentDirectory();
		const auto running = this->runningCommands();
		names.remote = running.contains(QLatin1String("ssh")) || running.contains(QLatin1String("mosh-client"));
		names.paths.clear();
	}
	if (names.remote) return {};
	if (const auto known = names.paths.constFind(name); known != names.paths.constEnd()) return *known;

	QString path;
	if (name.startsWith('/')) path = name;
	else if (name.startsWith(QLatin1String("~/"))) path = QDir::homePath() + name.mid(1);
	else if (!names.directory.isEmpty()) path = names.directory + '/' + name;
	const QFileInfo info(path);
	// No devices or pipes: opening one can do something.
	path = !path.isEmpty() && (info.isFile() || info.isDir()) ? QDir::cleanPath(path) : QString();
	names.paths.insert(name, path);
	return path;
}

// A URL or file written out in the text, found in the whole line the cell is part of (wrapped rows joined).
TerminalItem::Link TerminalItem::writtenLinkAt(int x, int y) const {
	const auto lock = this->lockTerminal();
	const int first = this->historyRows() - this->scrollbackCount();
	const int total = static_cast<int>(this->scrollbar().total);
	int start = y;
	while (start > first && y - start < MaxLinkRows && this->rowWraps(start - 1)) start--;
	int end = y;
	while (end + 1 < total && end - y < MaxLinkRows && this->rowWraps(end)) end++;

	QString text;
	std::vector<TextCell> cells;
	for (int row = start; row <= end; row++) {
		qsizetype contentEnd = 0;
		this->appendRowText(row, text, cells, &contentEnd);
	}
	const auto at = std::find_if(cells.begin(), cells.end(), [x, y](const TextCell& c) {
		return c.y == y && c.x <= x && x < c.x + c.width;
	});
	if (at == cells.end()) return {};
	const auto index = static_cast<qsizetype>(at - cells.begin());

	for (const auto& [span, target]: links::findLinks(text, [this](const QString& name) { return this->resolveFile(name); })) {
		if (index < span.start || index >= span.start + span.length) continue;
		const auto& a = cells[static_cast<size_t>(span.start)];
		const auto& b = cells[static_cast<size_t>(span.start + span.length - 1)];
		return {a.y, a.x, b.y, b.x + b.width - 1, target};
	}
	return {};
}

// Without asking where the pointer is: after a resize (fullscreen) the compositor may not say
// until the mouse moves.
bool TerminalItem::showAllLinks() const {
	return this->mLinkUnderlineAll && this->linkKeysHeld(this->mPointerMods);
}

std::vector<TerminalItem::Link> TerminalItem::visibleLinks() const {
	const auto lock = this->lockTerminal();
	const int top = static_cast<int>(this->scrollbar().offset);
	const int bottom = std::min(top + this->mRows, static_cast<int>(this->scrollbar().total)) - 1;
	const int first = this->historyRows() - this->scrollbackCount();
	// A line wrapped in from above the screen counts from its start.
	int y = top;
	while (y > first && top - y < MaxLinkRows && this->rowWraps(y - 1)) y--;

	std::vector<Link> found;
	while (y <= bottom) {
		QString text;
		std::vector<TextCell> cells;
		qsizetype contentEnd = 0;
		for (int rows = 0; this->appendRowText(y, text, cells, &contentEnd) && rows < MaxLinkRows; rows++) y++;
		y++;
		for (const auto& [span, target]: links::findLinks(text, [this](const QString& name) { return this->resolveFile(name); })) {
			const auto& a = cells[static_cast<size_t>(span.start)];
			const auto& b = cells[static_cast<size_t>(span.start + span.length - 1)];
			found.push_back({a.y, a.x, b.y, b.x + b.width - 1, target});
		}
	}
	return found;
}

void TerminalItem::updatePointerShape() {
	auto shape = Qt::PointingHandCursor;
	if (this->middleScrolling()) {
		shape = Qt::SizeVerCursor;
	} else if (!this->hoveredLinkOpenable()) {
		const auto lock = this->lockTerminal();
		GhosttyMouseShape asked = GHOSTTY_MOUSE_SHAPE_TEXT;
		ghostty_terminal_get(this->mTerm, GHOSTTY_TERMINAL_DATA_MOUSE_SHAPE, &asked);
		shape = this->mEnded ? Qt::IBeamCursor : cursorShape(asked);
	}
	if (shape == this->mPointerShape) return;
	this->mPointerShape = shape;
	this->setCursor(QCursor(shape));
}

void TerminalItem::updateHoveredLink() {
	if (const bool all = this->showAllLinks(); all != this->mAllLinksShown) {
		this->mAllLinksShown = all;
		this->update();
	}
	Link link;
	if (this->mPointerInside && this->linkKeysHeld(this->mPointerMods)) link = this->linkAtPosition(this->mPointer);
	if (link == this->mHoverLink) return;
	this->mHoverLink = link;
	this->updatePointerShape();
	emit this->hoveredLinkChanged();
	this->update();
}

bool TerminalItem::hoveredLinkOpenable() const {
	return this->mHoverLink.valid() && this->canOpenLink(this->mHoverLink.uri);
}

QRectF TerminalItem::hoveredLinkRect() const {
	if (!this->mHoverLink.valid()) return {};
	const auto lock = this->lockTerminal();
	const int top = static_cast<int>(this->scrollbar().offset);
	const auto& l = this->mHoverLink;
	const int r0 = std::clamp(l.startY - top, 0, this->mRows - 1);
	const int r1 = std::clamp(l.endY - top, 0, this->mRows - 1);
	const int x0 = l.startY == l.endY ? l.startX : 0;
	const int x1 = l.startY == l.endY ? l.endX : this->mCols - 1;
	return {this->mPaddingX + x0 * this->mCellW, this->mPaddingY + r0 * this->mCellH,
	    (x1 - x0 + 1) * this->mCellW, (r1 - r0 + 1) * this->mCellH};
}

void TerminalItem::trackLinkKeys(QKeyEvent* e, bool pressed) {
	auto mods = e->modifiers();
	Qt::KeyboardModifier own = Qt::NoModifier;
	if (e->key() == Qt::Key_Control) own = Qt::ControlModifier;
	else if (e->key() == Qt::Key_Shift) own = Qt::ShiftModifier;
	if (own != Qt::NoModifier) mods.setFlag(own, pressed);
	if (mods == this->mPointerMods) return;
	this->mPointerMods = mods;
	this->updateHoveredLink();
}

// ---- search -----------------------------------------------------------------------

int TerminalItem::searchCurrent() const {
	return this->mCurrentMatch < 0 ? 0 : static_cast<int>(this->mMatches.size()) - this->mCurrentMatch;
}

int TerminalItem::viewportBottomRow() const {
	const auto lock = this->lockTerminal();
	return static_cast<int>(this->scrollbar().offset) + this->mRows - 1;
}

bool TerminalItem::searchShift(int* out) const {
	const auto lock = this->lockTerminal();
	GhosttyPointCoordinate p {};
	if (this->altScreen() != this->mSearchedAlt) return false;
	if (!this->mSearchAnchor || ghostty_tracked_grid_ref_point(this->mSearchAnchor, GHOSTTY_POINT_TAG_SCREEN, &p) != GHOSTTY_SUCCESS) {
		return false;
	}
	*out = static_cast<int>(p.y) - this->mSearchAnchorY;
	return true;
}

bool TerminalItem::appendRowText(int y, QString& text, std::vector<TextCell>& cells, qsizetype* contentEnd) const {
	const auto lock = this->lockTerminal();
	*contentEnd = text.size();
	bool wraps = false;
	for (int x = 0; x < this->mCols; x++) {
		GhosttyGridRef ref {};
		if (ghostty_terminal_grid_ref(this->mTerm, point(GHOSTTY_POINT_TAG_SCREEN, x, y), &ref) != GHOSTTY_SUCCESS) break;
		if (x == 0) {
			GhosttyRow row = 0;
			if (ghostty_grid_ref_row(&ref, &row) == GHOSTTY_SUCCESS) ghostty_row_get(row, GHOSTTY_ROW_DATA_WRAP, &wraps);
		}
		GhosttyCell cell = 0;
		ghostty_grid_ref_cell(&ref, &cell);
		GhosttyCellWide wide = GHOSTTY_CELL_WIDE_NARROW;
		ghostty_cell_get(cell, GHOSTTY_CELL_DATA_WIDE, &wide);
		if (wide == GHOSTTY_CELL_WIDE_SPACER_TAIL || wide == GHOSTTY_CELL_WIDE_SPACER_HEAD) continue;
		const TextCell at {y, static_cast<uint16_t>(x), static_cast<uint16_t>(wide == GHOSTTY_CELL_WIDE_WIDE ? 2 : 1)};

		uint32_t codepoints[16];
		size_t count = 0;
		if (ghostty_grid_ref_graphemes(&ref, codepoints, 16, &count) == GHOSTTY_SUCCESS && count > 0 && codepoints[0] != images::Placeholder) {
			const auto chars = QString::fromUcs4(reinterpret_cast<const char32_t*>(codepoints), static_cast<qsizetype>(std::min<size_t>(count, 16)));
			for (const QChar ch: chars) {
				text += ch;
				cells.push_back(at);
			}
			*contentEnd = text.size();
		} else {
			text += QLatin1Char(' ');
			cells.push_back(at);
		}
	}
	return wraps;
}

bool TerminalItem::rowWraps(int y) const {
	const auto lock = this->lockTerminal();
	GhosttyGridRef ref {};
	GhosttyRow row = 0;
	bool wraps = false;
	if (ghostty_terminal_grid_ref(this->mTerm, point(GHOSTTY_POINT_TAG_SCREEN, 0, y), &ref) == GHOSTTY_SUCCESS
	    && ghostty_grid_ref_row(&ref, &row) == GHOSTTY_SUCCESS) {
		ghostty_row_get(row, GHOSTTY_ROW_DATA_WRAP, &wraps);
	}
	return wraps;
}

// History and screen as one text (a full-screen program only has the screen): a line the terminal wrapped is joined with the next, every
// other line ends in '\n'. Rows past scrollbackLines are left out, the view never shows them.
void TerminalItem::readSearchText() {
	const auto lock = this->lockTerminal();
	const uint64_t generation = this->mGeneration.load();
	if (generation == this->mSearchTextGeneration) return;
	this->mSearchTextGeneration = generation;
	this->historyUsed();
	this->mSearchText.clear();
	this->mSearchCells.clear();

	const int total = static_cast<int>(this->scrollbar().total);
	const int first = this->historyRows() - this->scrollbackCount();
	for (int y = first; y < total; y++) {
		qsizetype contentEnd = 0;
		if (!this->appendRowText(y, this->mSearchText, this->mSearchCells, &contentEnd)) {
			this->mSearchText.truncate(contentEnd);
			this->mSearchCells.resize(static_cast<size_t>(contentEnd));
			this->mSearchText += QLatin1Char('\n');
			this->mSearchCells.push_back({y, static_cast<uint16_t>(this->mCols), 1});
		}
	}

	// The bottom row tells later how far everything moved when old history is dropped.
	const auto bottom = point(GHOSTTY_POINT_TAG_SCREEN, 0, std::max(0, total - 1));
	if (this->mSearchAnchor) ghostty_tracked_grid_ref_set(this->mSearchAnchor, this->mTerm, bottom);
	else ghostty_terminal_grid_ref_track(this->mTerm, bottom, &this->mSearchAnchor);
	this->mSearchAnchorY = std::max(0, total - 1);
	this->mSearchedAlt = this->altScreen();
}

void TerminalItem::runSearch(bool keep) {
	this->mSearchRefresh.stop();
	// The match to stay on, or the bottom of the view, in rows as they are now.
	int targetY = this->viewportBottomRow();
	int targetX = INT_MAX;
	{
		const auto lock = this->lockTerminal();
		int shift = 0;
		if (keep && this->mCurrentMatch >= 0 && this->searchShift(&shift)) {
			targetY = this->mMatches[static_cast<size_t>(this->mCurrentMatch)].startY + shift;
			targetX = this->mMatches[static_cast<size_t>(this->mCurrentMatch)].startX;
		}
		this->readSearchText();
	}
	this->mMatches.clear();
	this->mCurrentMatch = -1;
	this->mSearchInvalid = false;

	QString pattern = this->mSearchRegex ? this->mSearchQuery : QRegularExpression::escape(this->mSearchQuery);
	if (this->mSearchWord) pattern = QStringLiteral("(?<!\\w)(?:%1)(?!\\w)").arg(pattern);
	auto options = QRegularExpression::UseUnicodePropertiesOption | QRegularExpression::MultilineOption;
	if (!this->mSearchCase) options |= QRegularExpression::CaseInsensitiveOption;
	const QRegularExpression re(pattern, options);

	if (!re.isValid()) {
		this->mSearchInvalid = true;
	} else {
		auto it = re.globalMatch(this->mSearchText);
		while (it.hasNext() && this->mMatches.size() < MaxMatches) {
			const auto m = it.next();
			if (m.capturedLength() == 0) continue;
			const auto& a = this->mSearchCells[static_cast<size_t>(m.capturedStart())];
			const auto& b = this->mSearchCells[static_cast<size_t>(m.capturedEnd() - 1)];
			this->mMatches.push_back({a.y, a.x, b.y, b.x + b.width - 1});
		}
	}

	if (!this->mMatches.empty()) {
		// The last match that starts at or before the target; none above it: the newest.
		const auto it = std::upper_bound(this->mMatches.begin(), this->mMatches.end(), std::pair(targetY, targetX),
		    [](const std::pair<int, int>& t, const SearchMatch& m) { return t < std::pair(m.startY, m.startX); });
		this->mCurrentMatch = it == this->mMatches.begin() ? static_cast<int>(this->mMatches.size()) - 1
		                                                   : static_cast<int>(it - this->mMatches.begin()) - 1;
	}
	this->updateSearchMarks();
	emit this->searchChanged();
	this->update();
}

void TerminalItem::search(const QString& text, bool caseSensitive, bool wholeWord, bool regex) {
	if (text.isEmpty()) {
		this->endSearch();
		return;
	}
	const bool fresh = this->mSearchQuery.isEmpty();
	this->mSearchQuery = text;
	this->mSearchCase = caseSensitive;
	this->mSearchWord = wholeWord;
	this->mSearchRegex = regex;
	this->runSearch(!fresh);
	if (this->mCurrentMatch >= 0) this->scrollToMatch(this->mMatches[static_cast<size_t>(this->mCurrentMatch)]);
}

void TerminalItem::selectMatch(int index, bool scroll) {
	this->mCurrentMatch = index;
	if (scroll) this->scrollToMatch(this->mMatches[static_cast<size_t>(index)]);
	this->updateSearchMarks();
	emit this->searchChanged();
	this->update();
}

void TerminalItem::findNext() {
	if (this->mSearchQuery.isEmpty()) return;
	if (this->mSearchRefresh.isActive()) this->runSearch(true);
	if (this->mMatches.empty()) return;
	const int count = static_cast<int>(this->mMatches.size());
	this->selectMatch(this->mCurrentMatch <= 0 ? count - 1 : this->mCurrentMatch - 1, true);
}

void TerminalItem::findPrevious() {
	if (this->mSearchQuery.isEmpty()) return;
	if (this->mSearchRefresh.isActive()) this->runSearch(true);
	if (this->mMatches.empty()) return;
	const int count = static_cast<int>(this->mMatches.size());
	this->selectMatch(this->mCurrentMatch < 0 || this->mCurrentMatch >= count - 1 ? 0 : this->mCurrentMatch + 1, true);
}

void TerminalItem::endSearch() {
	this->mSearchRefresh.stop();
	if (this->mSearchQuery.isEmpty() && this->mMatches.empty() && !this->mSearchInvalid) return;
	this->mSearchQuery.clear();
	this->mMatches.clear();
	this->mCurrentMatch = -1;
	this->mSearchInvalid = false;
	this->mSearchText.clear();
	this->mSearchCells = {};
	this->mSearchTextGeneration = UINT64_MAX;
	this->updateSearchMarks();
	emit this->searchChanged();
	this->update();
}

// Scrolls a match into the middle of the view, unless it is in view already.
void TerminalItem::scrollToMatch(const SearchMatch& match) {
	const auto lock = this->lockTerminal();
	int shift = 0;
	if (!this->searchShift(&shift)) return;
	const int start = match.startY + shift;
	const int end = match.endY + shift;
	const int top = static_cast<int>(this->scrollbar().offset);
	if (start >= top && end < top + this->mRows) return;
	this->setScrollOffset(this->historyRows() - (start - this->mRows / 2));
	emit this->scrolledByUser();
}

std::pair<int, int> TerminalItem::markRange() const {
	const auto lock = this->lockTerminal();
	return {this->historyRows() - this->scrollbackCount(), this->scrollbackCount() + this->mRows};
}

void TerminalItem::updateSearchMarks() {
	this->mSearchMarks.clear();
	this->mSearchCurrentMark = -1;
	int shift = 0;
	if (this->mMatches.empty() || !this->searchShift(&shift)) return;
	const auto [first, total] = this->markRange();
	auto place = [&](const SearchMatch& m) { return static_cast<qreal>(m.startY + shift - first) / std::max(1, total); };

	int lastBucket = -1;
	for (const auto& m: this->mMatches) {
		const qreal at = place(m);
		if (at < 0 || at > 1) continue;
		const int bucket = static_cast<int>(at * MarkResolution);
		if (bucket == lastBucket) continue;
		lastBucket = bucket;
		this->mSearchMarks << at;
	}
	if (this->mCurrentMatch >= 0) this->mSearchCurrentMark = place(this->mMatches[static_cast<size_t>(this->mCurrentMatch)]);
}

void TerminalItem::selectMatchAt(qreal position) {
	int shift = 0;
	if (this->mMatches.empty() || !this->searchShift(&shift)) return;
	const auto [first, total] = this->markRange();
	const int row = first + static_cast<int>(std::lround(position * total)) - shift; // in the rows mMatches uses
	// The matches are ordered: the nearest is the first one starting at or after the row, or the one before.
	const auto it = std::lower_bound(this->mMatches.begin(), this->mMatches.end(), row,
	    [](const SearchMatch& m, int r) { return m.startY < r; });
	auto best = it == this->mMatches.end() ? it - 1 : it;
	if (it != this->mMatches.begin() && it != this->mMatches.end() && row - (it - 1)->startY < it->startY - row) best = it - 1;
	this->selectMatch(static_cast<int>(best - this->mMatches.begin()), true);
}

// ---- overview -----------------------------------------------------------------

// A program can have set another one.
QColor TerminalItem::colorNow(GhosttyTerminalData which, const QColor& fallback) const {
	const auto lock = this->lockTerminal();
	GhosttyColorRgb rgb {};
	return ghostty_terminal_get(this->mTerm, which, &rgb) == GHOSTTY_SUCCESS ? fromRgb(rgb) : fallback;
}

void TerminalItem::readOverview(int firstRow, int columns, std::span<OverviewCell> out) const {
	std::ranges::fill(out, OverviewCell {});
	if (columns <= 0) return;
	const auto lock = this->lockTerminal();
	this->historyUsed();

	GhosttyColorRgb palette[256] {};
	ghostty_terminal_get(this->mTerm, GHOSTTY_TERMINAL_DATA_COLOR_PALETTE, palette);
	const QColor defaultText = this->colorNow(GHOSTTY_TERMINAL_DATA_COLOR_FOREGROUND, this->mForeground);
	const QColor defaultBackground = this->colorNow(GHOSTTY_TERMINAL_DATA_COLOR_BACKGROUND, this->mBackground);
	const auto resolve = [&palette](const GhosttyStyleColor& color, const QColor& fallback) {
		switch (color.tag) {
		case GHOSTTY_STYLE_COLOR_PALETTE: return fromRgb(palette[color.value.palette]);
		case GHOSTTY_STYLE_COLOR_RGB: return fromRgb(color.value.rgb);
		default: return fallback;
		}
	};

	const QRgb imageColor = this->overviewGray(0.35);

	// Neighbors mostly look the same.
	GhosttyStyleId lastId = 0;
	void* lastPage = nullptr; // style numbers belong to a page
	bool known = false;
	bool invisible = false;
	QRgb text = 0;
	QRgb background = 0;
	const auto setColors = [&](const GhosttyStyle& style) {
		QColor fg = resolve(style.fg_color, defaultText);
		QColor bg = resolve(style.bg_color, defaultBackground);
		if (style.flags & GHOSTTY_STYLE_FLAG_INVERSE) std::swap(fg, bg);
		if (this->mMinimumContrast > 1) fg = contrast::readable(fg, bg, this->mMinimumContrast);
		if (style.flags & GHOSTTY_STYLE_FLAG_FAINT) fg = mix(bg, fg, 0.6);
		invisible = style.flags & GHOSTTY_STYLE_FLAG_INVISIBLE;
		text = fg.rgb();
		background = bg == defaultBackground ? 0 : bg.rgb();
	};

	const int top = this->historyRows() - this->scrollbackCount() + firstRow;
	const int rows = static_cast<int>(out.size()) / columns;
	for (int row = 0; row < rows; row++) {
		for (int x = 0; x < std::min(columns, this->mCols); x++) {
			GhosttyGridRef ref {};
			if (ghostty_terminal_grid_ref(this->mTerm, point(GHOSTTY_POINT_TAG_SCREEN, x, top + row), &ref) != GHOSTTY_SUCCESS) break;
			GhosttyCell cell = 0;
			ghostty_grid_ref_cell(&ref, &cell);
			if (cell == 0) continue; // never written to
			auto& to = out[static_cast<size_t>(row) * static_cast<size_t>(columns) + static_cast<size_t>(x)];

			GhosttyCellContentTag tag = GHOSTTY_CELL_CONTENT_CODEPOINT;
			ghostty_cell_get(cell, GHOSTTY_CELL_DATA_CONTENT_TAG, &tag);
			if (tag == GHOSTTY_CELL_CONTENT_BG_COLOR_PALETTE) {
				GhosttyColorPaletteIndex index = 0;
				ghostty_cell_get(cell, GHOSTTY_CELL_DATA_COLOR_PALETTE, &index);
				to.background = fromRgb(palette[index]).rgb();
				continue;
			}
			if (tag == GHOSTTY_CELL_CONTENT_BG_COLOR_RGB) {
				GhosttyColorRgb rgb {};
				ghostty_cell_get(cell, GHOSTTY_CELL_DATA_COLOR_RGB, &rgb);
				to.background = fromRgb(rgb).rgb();
				continue;
			}

			GhosttyStyleId id = 0;
			ghostty_cell_get(cell, GHOSTTY_CELL_DATA_STYLE_ID, &id);
			if (!known || id != lastId || ref.node != lastPage) {
				GhosttyStyle style {};
				ghostty_grid_ref_style(&ref, &style);
				setColors(style);
				known = true;
				lastId = id;
				lastPage = ref.node;
			}
			to.background = background;
			uint32_t character = 0;
			ghostty_cell_get(cell, GHOSTTY_CELL_DATA_CODEPOINT, &character);
			GhosttyCellWide wide = GHOSTTY_CELL_WIDE_NARROW;
			ghostty_cell_get(cell, GHOSTTY_CELL_DATA_WIDE, &wide);
			if (character == images::Placeholder) {
				to.background = imageColor;
			} else if (wide == GHOSTTY_CELL_WIDE_SPACER_TAIL && x > 0) {
				to.text = out[static_cast<size_t>(row) * static_cast<size_t>(columns) + static_cast<size_t>(x) - 1].text;
			} else if (character > U' ' && character != 0xa0 && !invisible) {
				to.text = text;
			}
		}
	}
}

std::vector<QRect> TerminalItem::overviewImages(int firstRow, int rows) const {
	const auto lock = this->lockTerminal();
	const int top = this->historyRows() - this->scrollbackCount();
	std::vector<QRect> found;
	for (auto area: images::areas(this->mTerm)) {
		area.translate(0, -top);
		if (area.bottom() < firstRow || area.top() >= firstRow + rows) continue;
		found.push_back(area);
	}
	return found;
}

QRgb TerminalItem::overviewGray(qreal strength) const {
	const auto lock = this->lockTerminal();
	return mix(this->colorNow(GHOSTTY_TERMINAL_DATA_COLOR_BACKGROUND, this->mBackground),
	    this->colorNow(GHOSTTY_TERMINAL_DATA_COLOR_FOREGROUND, this->mForeground), strength).rgb();
}

std::vector<TerminalItem::OverviewMatch> TerminalItem::overviewMatches(int firstRow, int rows) const {
	std::vector<OverviewMatch> found;
	const auto lock = this->lockTerminal();
	int shift = 0;
	if (this->mMatches.empty() || !this->searchShift(&shift)) return found;
	shift -= this->historyRows() - this->scrollbackCount(); // from the rows mMatches uses to ours
	const auto begin = std::lower_bound(this->mMatches.begin(), this->mMatches.end(), firstRow,
	    [shift](const SearchMatch& m, int row) { return m.endY + shift < row; });
	for (auto it = begin; it != this->mMatches.end() && it->startY + shift < firstRow + rows; ++it) {
		const bool current = it - this->mMatches.begin() == this->mCurrentMatch;
		for (int y = std::max(it->startY, firstRow - shift); y <= it->endY && y + shift < firstRow + rows; y++) {
			found.push_back({y + shift, y == it->startY ? it->startX : 0, y == it->endY ? it->endX : this->mCols - 1, current});
		}
	}
	return found;
}
