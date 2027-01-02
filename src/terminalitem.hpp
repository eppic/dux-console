#pragma once

#include <QClipboard>
#include <QColor>
#include <QElapsedTimer>
#include <QFont>
#include <QPointer>
#include <QQuickWindow>
#include <QQuickPaintedItem>
#include <QTimer>
#include <QVariantList>
#include <QSet>
#include <atomic>
#include <mutex>
#include <optional>
#include <span>
#include <vector>
#include <ghostty/vt.h>

#include "cellpainter.hpp"
#include "images.hpp"
#include "programstatus.hpp"
#include "pty.hpp"

// A terminal screen: libghostty-vt for the emulation, a Pty for the shell,
// painted as a monospace grid. The program's output is parsed on the Pty's reader thread;
// everything that touches the terminal holds mTermLock.
class TerminalItem: public QQuickPaintedItem {
	Q_OBJECT
	Q_PROPERTY(QString fontFamily READ fontFamily WRITE setFontFamily NOTIFY fontChanged)
	Q_PROPERTY(qreal fontSize READ fontSize WRITE setFontSize NOTIFY fontChanged)
	Q_PROPERTY(QString cursorStyle READ cursorStyle WRITE setCursorStyle NOTIFY cursorStyleChanged)
	// A lock takes the cursor's place while a program asks for a password.
	// Text gets at least this contrast ratio to its background, 1 leaves all colors as they are.
	Q_PROPERTY(qreal minimumContrast READ minimumContrast WRITE setMinimumContrast NOTIFY minimumContrastChanged)
	Q_PROPERTY(bool drawBoxCharacters READ drawBoxCharacters WRITE setDrawBoxCharacters NOTIFY drawBoxCharactersChanged)
	Q_PROPERTY(bool ligatures READ ligatures WRITE setLigatures NOTIFY ligaturesChanged)
	Q_PROPERTY(bool passwordLock READ passwordLock WRITE setPasswordLock NOTIFY passwordLockChanged)
	Q_PROPERTY(bool passwordInput READ passwordInput NOTIFY passwordInputChanged)
	// What the program reports about its work (OSC 9;4): "" for nothing, "normal", "error", "paused" or
	// "busy", which has no percentage. The others have one, 0 to 100, or -1 if the program sent none.
	Q_PROPERTY(QString progressState READ progressState NOTIFY progressChanged)
	Q_PROPERTY(int progress READ progress NOTIFY progressChanged)
	// What programs say they are doing (OSC 7501), see ProgramStatus::Summary: whether something works
	// on its own, how far it is (-1 if not known), and why the user should look, if so.
	Q_PROPERTY(bool statusWorking READ statusWorking NOTIFY programStatusChanged)
	Q_PROPERTY(int statusProgress READ statusProgress NOTIFY programStatusChanged)
	Q_PROPERTY(QString statusAttention READ statusAttention NOTIFY programStatusChanged)
	// It has a text and is of the command that runs or ran last: other ways to tell the same are doubles.
	Q_PROPERTY(bool statusFresh READ statusFresh NOTIFY programStatusChanged)
	Q_PROPERTY(bool cursorBlink READ cursorBlink WRITE setCursorBlink NOTIFY cursorBlinkChanged)
	Q_PROPERTY(int scrollbackLines READ scrollbackLines WRITE setScrollbackLines NOTIFY scrollbackLinesChanged)
	// Megabytes of history kept at most, counted uncompressed; 0 means no limit. Works next to
	// scrollbackLines: whichever is reached first drops the oldest lines.
	Q_PROPERTY(int scrollbackMemory READ scrollbackMemory WRITE setScrollbackMemory NOTIFY scrollbackMemoryChanged)
	// Megabytes of images programs can show, for the normal and the full-screen view each; 0 means none.
	Q_PROPERTY(int imageMemory READ imageMemory WRITE setImageMemory NOTIFY imageMemoryChanged)
	Q_PROPERTY(int paddingX READ paddingX WRITE setPaddingX NOTIFY paddingChanged)
	// Room at the right edge that the text leaves free, for the minimap.
	Q_PROPERTY(qreal reservedRight READ reservedRight WRITE setReservedRight NOTIFY reservedRightChanged)
	Q_PROPERTY(int paddingY READ paddingY WRITE setPaddingY NOTIFY paddingChanged)
	Q_PROPERTY(QColor foreground READ foreground WRITE setForeground NOTIFY colorsChanged)
	Q_PROPERTY(QColor background READ background WRITE setBackground NOTIFY colorsChanged)
	// Off: whatever is behind the item shows wherever a program sets no background color.
	Q_PROPERTY(bool paintsBackground MEMBER mPaintsBackground NOTIFY paintsBackgroundChanged)
	Q_PROPERTY(QColor cursorColor READ cursorColor WRITE setCursorColor NOTIFY colorsChanged)
	Q_PROPERTY(QColor selectionColor READ selectionColor WRITE setSelectionColor NOTIFY colorsChanged)
	Q_PROPERTY(QColor selectionTextColor READ selectionTextColor WRITE setSelectionTextColor NOTIFY colorsChanged)
	Q_PROPERTY(QVariantList palette READ palette WRITE setPalette NOTIFY colorsChanged)
	Q_PROPERTY(QColor matchColor READ matchColor WRITE setMatchColor NOTIFY colorsChanged)
	Q_PROPERTY(QColor matchTextColor READ matchTextColor WRITE setMatchTextColor NOTIFY colorsChanged)
	Q_PROPERTY(QColor currentMatchColor READ currentMatchColor WRITE setCurrentMatchColor NOTIFY colorsChanged)
	Q_PROPERTY(QColor currentMatchTextColor READ currentMatchTextColor WRITE setCurrentMatchTextColor NOTIFY colorsChanged)
	Q_PROPERTY(QString command READ command WRITE setCommand NOTIFY commandChanged)
	// The program and its arguments, as given; wins over `command`.
	Q_PROPERTY(QStringList arguments READ arguments WRITE setArguments NOTIFY commandChanged)
	Q_PROPERTY(QString workingDirectory READ workingDirectory WRITE setWorkingDirectory NOTIFY commandChanged)
	Q_PROPERTY(QString title READ title NOTIFY titleChanged)
	// The last folder of the shell's working directory ("~" at home), a tab title for shells that
	// set none. Looked at shortly after output, so a cd shows with the next prompt.
	Q_PROPERTY(QString directoryName READ directoryName NOTIFY directoryNameChanged)
	// What kind of folder that is, see places::kindOf.
	Q_PROPERTY(QString place READ place NOTIFY placeChanged)
	// What kind of program has been running in the foreground for a moment, see programs::kindOf;
	// "fullscreen" for any other that fills the screen.
	Q_PROPERTY(QString program READ program NOTIFY programChanged)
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
	// Search: matches in history and screen, and which one is current, counted from the newest (1)
	// up; 0 while none is. searchInvalid: the regular expression does not compile.
	Q_PROPERTY(int searchMatchCount READ searchMatchCount NOTIFY searchChanged)
	Q_PROPERTY(int searchCurrent READ searchCurrent NOTIFY searchChanged)
	Q_PROPERTY(bool searchInvalid READ searchInvalid NOTIFY searchChanged)
	// Where the matches are, for marks along the scrollbar: 0 is the oldest line of history, 1
	// the bottom of the screen. Matches closer than the marks can show are listed once.
	// searchCurrentMark is the current match, -1 without one.
	Q_PROPERTY(QList<qreal> searchMarks READ searchMarks NOTIFY searchChanged)
	Q_PROPERTY(qreal searchCurrentMark READ searchCurrentMark NOTIFY searchChanged)
	// How links open: "ctrl" (Ctrl+click), "click" or "off" (no links at all). While an app takes
	// the mouse, Shift is needed as well.
	Q_PROPERTY(QString linkClick READ linkClick WRITE setLinkClick NOTIFY linkClickChanged)
	// "paste": the middle button pastes the selection. "scroll": it opens links, and elsewhere the view
	// scrolls towards the pointer until the next click or key. Full-screen programs always get the paste.
	Q_PROPERTY(QString middleClick READ middleClick WRITE setMiddleClick NOTIFY middleClickChanged)
	Q_PROPERTY(bool middleScrolling READ middleScrolling NOTIFY middleScrollingChanged)
	Q_PROPERTY(QPointF scrollOrigin READ scrollOrigin NOTIFY middleScrollingChanged)
	// Whether Ctrl+wheel asks to zoom (zoomRequested); otherwise it scrolls like the plain wheel.
	Q_PROPERTY(bool zoomWheel MEMBER mZoomWheel NOTIFY zoomWheelChanged)
	// Whether a paste that could run commands on its own is held back (pasteHeld).
	Q_PROPERTY(bool pasteProtection MEMBER mPasteProtection NOTIFY pasteProtectionChanged)
	// Whether every link on screen is underlined while the keys that open links are held, not
	// only the one under the pointer.
	Q_PROPERTY(bool linkUnderlineAll MEMBER mLinkUnderlineAll NOTIFY linkUnderlineAllChanged)
	// Who gets the mouse with Shift held while an app takes the mouse: "app" gives it to an app that
	// asks for it (XTSHIFTESCAPE), "never" always keeps it for selecting, links and the menu.
	Q_PROPERTY(QString mouseShiftCapture READ mouseShiftCapture WRITE setMouseShiftCapture NOTIFY mouseShiftCaptureChanged)
	// What happens when the program ends: "error" keeps the terminal with its output when that was a
	// failure, "always" keeps it every time, "never" does not. A shell counts as failed only right
	// after its start, as it ends with the code of its last command. A kept terminal has `ended`
	// set; otherwise, and once the user is done with a kept one (Enter), exited() is sent.
	Q_PROPERTY(QString keepOpen READ keepOpen WRITE setKeepOpen NOTIFY keepOpenChanged)
	Q_PROPERTY(bool ended READ ended NOTIFY endedChanged)
	// How a kept program ended: "success", "code", "crash", "signal" (stopped by one) or "notFound";
	// the exit code or signal number that goes with it, and the program's name.
	Q_PROPERTY(QString endReason READ endReason NOTIFY endedChanged)
	Q_PROPERTY(int endNumber READ endNumber NOTIFY endedChanged)
	Q_PROPERTY(QString endedProgram READ endedProgram NOTIFY endedChanged)
	// Whether programs may use the clipboard and the middle-click selection by escape sequences
	// (OSC 52), also over SSH: "write" lets them copy, "readWrite" lets them read as well, "off" neither.
	// Loads the scripts that mark prompts and output into bash and zsh when they start (see
	// addShellIntegration). fish marks them by itself.
	Q_PROPERTY(bool shellIntegration READ shellIntegration WRITE setShellIntegration NOTIFY shellIntegrationChanged)
	Q_PROPERTY(QString programClipboard READ programClipboard WRITE setProgramClipboard NOTIFY programClipboardChanged)
	// The link under the pointer while the keys that open it are held, empty without one; where it
	// is drawn, in item coordinates (rows it spans are covered whole); and whether it may be opened.
	Q_PROPERTY(QString hoveredLink READ hoveredLink NOTIFY hoveredLinkChanged)
	Q_PROPERTY(QRectF hoveredLinkRect READ hoveredLinkRect NOTIFY hoveredLinkChanged)
	Q_PROPERTY(bool hoveredLinkOpenable READ hoveredLinkOpenable NOTIFY hoveredLinkChanged)

public:
	explicit TerminalItem(QQuickItem* parent = nullptr);
	~TerminalItem() override;

	Q_DISABLE_COPY_MOVE(TerminalItem)

	void paint(QPainter* painter) override;

	[[nodiscard]] qreal cellWidth() const { return this->mCellW; }
	[[nodiscard]] qreal cellHeight() const { return this->mCellH; }
	[[nodiscard]] int scrollbackCount() const;
	[[nodiscard]] int scrollOffset() const;
	[[nodiscard]] bool altScreen() const;
	void setScrollOffset(int v);

	[[nodiscard]] QString fontFamily() const { return this->mFontFamily; }
	void setFontFamily(const QString& v);
	[[nodiscard]] qreal fontSize() const { return this->mFontSize; }
	void setFontSize(qreal v);
	[[nodiscard]] QString cursorStyle() const { return this->mCursorStyle; }
	void setCursorStyle(const QString& v);
	[[nodiscard]] bool cursorBlink() const { return this->mCursorBlink; }
	void setCursorBlink(bool v);
	[[nodiscard]] bool drawBoxCharacters() const { return this->mDrawBoxCharacters; }
	void setDrawBoxCharacters(bool v);
	[[nodiscard]] bool ligatures() const { return this->mLigatures; }
	void setLigatures(bool v);
	[[nodiscard]] bool passwordLock() const { return this->mPasswordLock; }
	void setPasswordLock(bool v);
	[[nodiscard]] qreal minimumContrast() const { return this->mMinimumContrast; }
	void setMinimumContrast(qreal v);
	[[nodiscard]] QString progressState() const { return this->mProgressState; }
	[[nodiscard]] int progress() const { return this->mProgress; }
	[[nodiscard]] bool statusWorking() const { return this->mStatus.working; }
	[[nodiscard]] int statusProgress() const { return this->mStatus.progress; }
	[[nodiscard]] QString statusAttention() const { return this->mStatus.attention; }
	[[nodiscard]] bool statusFresh() const { return this->mStatus.fresh; }
	[[nodiscard]] bool passwordInput() const { return this->mPty.passwordInput(); }
	[[nodiscard]] int scrollbackLines() const { return this->mScrollbackMax; }
	void setScrollbackLines(int v);
	[[nodiscard]] int scrollbackMemory() const { return this->mScrollbackMemory; }
	void setScrollbackMemory(int v);
	[[nodiscard]] int imageMemory() const { return this->mImageMemory; }
	void setImageMemory(int v);
	// Bytes of memory the screen and its history take right now. For tests and tooling.
	[[nodiscard]] uint64_t memoryUsage() const;
	[[nodiscard]] int paddingX() const { return this->mPaddingX; }
	void setPaddingX(int v);
	[[nodiscard]] int paddingY() const { return this->mPaddingY; }
	[[nodiscard]] qreal reservedRight() const { return this->mReservedRight; }
	void setReservedRight(qreal v);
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
	[[nodiscard]] QColor matchColor() const { return this->mMatchColor; }
	void setMatchColor(const QColor& v);
	[[nodiscard]] QColor matchTextColor() const { return this->mMatchText; }
	void setMatchTextColor(const QColor& v);
	[[nodiscard]] QColor currentMatchColor() const { return this->mCurrentMatchColor; }
	void setCurrentMatchColor(const QColor& v);
	[[nodiscard]] QColor currentMatchTextColor() const { return this->mCurrentMatchText; }
	void setCurrentMatchTextColor(const QColor& v);
	[[nodiscard]] int searchMatchCount() const { return static_cast<int>(this->mMatches.size()); }
	[[nodiscard]] int searchCurrent() const;
	[[nodiscard]] bool searchInvalid() const { return this->mSearchInvalid; }
	[[nodiscard]] QList<qreal> searchMarks() const { return this->mSearchMarks; }
	[[nodiscard]] qreal searchCurrentMark() const { return this->mSearchCurrentMark; }
	[[nodiscard]] QString linkClick() const { return this->mLinkClick; }
	void setLinkClick(const QString& v);
	[[nodiscard]] QString middleClick() const { return this->mMiddleClick; }
	void setMiddleClick(const QString& v);
	[[nodiscard]] bool middleScrolling() const { return this->mMiddleScroll.isActive(); }
	[[nodiscard]] QPointF scrollOrigin() const { return this->mScrollOrigin; }
	[[nodiscard]] QString mouseShiftCapture() const { return this->mMouseShiftCapture; }
	void setMouseShiftCapture(const QString& v);
	[[nodiscard]] QString hoveredLink() const { return this->mHoverLink.uri; }
	[[nodiscard]] QRectF hoveredLinkRect() const;
	[[nodiscard]] bool hoveredLinkOpenable() const;
	[[nodiscard]] bool shellIntegration() const { return this->mShellIntegration; }
	void setShellIntegration(bool v);
	// The folder with the scripts for it, the same for every terminal.
	static void setShellIntegrationDir(const QString& dir);
	[[nodiscard]] QString programClipboard() const { return this->mProgramClipboard; }
	void setProgramClipboard(const QString& v);
	[[nodiscard]] QString keepOpen() const { return this->mKeepOpen; }
	void setKeepOpen(const QString& v);
	[[nodiscard]] bool ended() const { return this->mEnded; }
	[[nodiscard]] QString endReason() const { return this->mEndReason; }
	[[nodiscard]] int endNumber() const { return this->mEndNumber; }
	[[nodiscard]] QString endedProgram() const { return this->mProgram.section('/', -1); }
	[[nodiscard]] QString command() const { return this->mCommand; }
	void setCommand(const QString& v);
	[[nodiscard]] QStringList arguments() const { return this->mArguments; }
	void setArguments(const QStringList& v);
	[[nodiscard]] QString workingDirectory() const { return this->mWorkingDirectory; }
	void setWorkingDirectory(const QString& v);
	[[nodiscard]] QString title() const { return this->mTitle; }
	[[nodiscard]] bool running() const { return this->mPty.running(); }
	[[nodiscard]] int columns() const { return this->mCols; }
	[[nodiscard]] int rows() const { return this->mRows; }

	// The visible screen as plain text, one line per row. For tests and tooling.
	Q_INVOKABLE QString screenText() const;
	Q_INVOKABLE QString selectedText() const;
	// Working directory of the shell, also of one started inside it; empty if it is not running.
	Q_INVOKABLE QString currentDirectory() const;
	[[nodiscard]] QString directoryName() const { return this->mDirectoryName; }
	[[nodiscard]] QString place() const { return this->mPlace; }
	[[nodiscard]] QString program() const { return this->mProgramKind; }
	// What closing this terminal would stop: the commands running in its foreground, led by
	// the program itself when that is not a shell (a `command` such as btop). Empty at a prompt.
	Q_INVOKABLE QStringList runningCommands() const;
	Q_INVOKABLE void copySelection();
	Q_INVOKABLE void pasteClipboard();
	// Pastes without a check, for what the user agreed to after pasteHeld.
	Q_INVOKABLE void pasteAnyway(QString text);
	Q_INVOKABLE void sendText(const QString& text);
	Q_INVOKABLE bool hasSelection() const;
	Q_INVOKABLE void selectAll();
	// History and screen to the clipboard and the middle-click selection, without marking anything.
	Q_INVOKABLE void copyAll();
	// The next three need the marks a shell sets around prompts and output (OSC 133).
	// Scrolls to an older (-1) or newer (1) prompt; past the newest one to the end.
	Q_INVOKABLE void jumpToPrompt(int direction);
	// Whether a command that ended has output to copy.
	Q_INVOKABLE bool hasLastOutput() const;
	Q_INVOKABLE void copyLastOutput();
	// Empties the history and the screen, keeping the prompt (see the definition).
	Q_INVOKABLE void clearScreen();
	// Start the program now instead of when the window first shows (see ensureStarted).
	Q_INVOKABLE void start();
	// Runs a program that ended and was kept again; its output stays in the history.
	Q_INVOKABLE void restart();
	// Done with a kept terminal: sends exited().
	Q_INVOKABLE void dismiss();
	// Marks every match of `text` and makes the one nearest above the bottom of the view current.
	// An empty text ends the search, and so does a full-screen app that starts or
	// ends. While one shows, only the screen is searched: it has no history.
	Q_INVOKABLE void search(const QString& text, bool caseSensitive, bool wholeWord, bool regex);
	// Next goes up into older output, previous down to newer; both wrap around.
	Q_INVOKABLE void findNext();
	Q_INVOKABLE void findPrevious();
	Q_INVOKABLE void endSearch();
	// Makes the match nearest to a place along the scrollbar (0..1, see searchMarks) current.
	Q_INVOKABLE void selectMatchAt(qreal position);
	// The link at a place in the item (an OSC 8 hyperlink or a URL in the text), empty if there is
	// none or links are off.
	Q_INVOKABLE QString linkAt(qreal x, qreal y) const;
	// Whether a link may be opened (http, https, ftp, mailto, files on this machine), and opening
	// it with the desktop's default program. False if it may not be or did not open.
	Q_INVOKABLE bool canOpenLink(const QString& link) const;
	Q_INVOKABLE bool openLink(const QString& link) const;
	// What the minimap draws. Rows are counted from the oldest line of history the view can show;
	// colors are 0 where there is nothing to draw.
	struct OverviewCell {
		QRgb text = 0;
		QRgb background = 0;
	};
	struct OverviewMatch {
		int row = 0;
		int startX = 0;
		int endX = 0; // inclusive
		bool current = false;
	};
	// Fills `out` row by row with the first `columns` cells of each. The cells of
	// image placeholders are gray.
	void readOverview(int firstRow, int columns, std::span<OverviewCell> out) const;
	// The matches of the search in these rows, one for each row they cover.
	[[nodiscard]] std::vector<OverviewMatch> overviewMatches(int firstRow, int rows) const;
	// The cells under the images that reach into these rows; they can begin before and end after them,
	// and go on to the right of the last column.
	[[nodiscard]] std::vector<QRect> overviewImages(int firstRow, int rows) const;
	// Between the background (0) and the text color (1).
	[[nodiscard]] QRgb overviewGray(qreal strength) const;
	// Another number whenever the text may have changed.
	[[nodiscard]] uint64_t contentGeneration() const { return this->mGeneration.load(); }
	// Shows the directory the program is in with the desktop's file manager.
	Q_INVOKABLE bool openDirectory() const;

signals:
	void paintsBackgroundChanged();
	void fontChanged();
	void cursorStyleChanged();
	void cursorBlinkChanged();
	void drawBoxCharactersChanged();
	void ligaturesChanged();
	void passwordLockChanged();
	void minimumContrastChanged();
	void passwordInputChanged();
	void progressChanged();
	void programStatusChanged();
	// A program waits for the user, is done or failed (`statusAttention`), at most twice a second.
	void attentionRequested(const QString& state, const QString& kind, const QString& text);
	void scrollbackLinesChanged();
	void scrollbackMemoryChanged();
	void imageMemoryChanged();
	void paddingChanged();
	void reservedRightChanged();
	void colorsChanged();
	void commandChanged();
	void titleChanged();
	void directoryNameChanged();
	void placeChanged();
	void programChanged();
	void runningChanged();
	void gridChanged();
	// The text may have changed. Once per event-loop turn, however much a program prints.
	void contentChanged();
	void scrollChanged();
	void searchChanged();
	void linkClickChanged();
	void middleClickChanged();
	void middleScrollingChanged();
	void mouseShiftCaptureChanged();
	void keepOpenChanged();
	void shellIntegrationChanged();
	void programClipboardChanged();
	void pasteProtectionChanged();
	// Text went to the clipboard (not the middle-click selection), from the user or the program.
	void copied();
	void endedChanged();
	// Tab or an arrow key in a kept terminal: to the first (1) or last (-1) button beside it.
	void endActionsRequested(int direction);
	void zoomWheelChanged();
	void linkUnderlineAllChanged();
	// Ctrl went up in this terminal's window (ends Ctrl+Tab through recent tabs).
	void controlReleased();
	void hoveredLinkChanged();
	// The user scrolled with the wheel or the keyboard (not new output).
	void scrolledByUser();
	// Right click (Shift+right click while an app takes the mouse), in item coordinates.
	void contextMenuRequested(qreal x, qreal y);
	// Ctrl+wheel: steps up (positive, larger) or down.
	void zoomRequested(int steps);
	void exited(int exitCode);
	void bell();
	// A command typed at the shell's prompt ended after `seconds`, in a shell that marks its commands
	// (OSC 133). The exit code is -1 if the shell did not tell it, `commandLine` may be empty.
	// `reported`: the program told its result itself (see statusFresh).
	void commandFinished(const QString& commandLine, int exitCode, qreal seconds, bool reported);
	// The program asks for a desktop notification (OSC 9, OSC 777). The title may be empty.
	void notificationRequested(const QString& title, const QString& body);
	// Nothing was pasted: the text could run commands on its own. pasteAnyway() does it after all.
	void pasteHeld(const QString& text);

protected:
	void componentComplete() override;
	void geometryChange(const QRectF& newGeometry, const QRectF& oldGeometry) override;
	void itemChange(ItemChange change, const ItemChangeData& value) override;
	bool eventFilter(QObject* watched, QEvent* event) override;
	void keyPressEvent(QKeyEvent* event) override;
	void keyReleaseEvent(QKeyEvent* event) override;
	QSGNode* updatePaintNode(QSGNode* node, UpdatePaintNodeData* data) override;
	void focusInEvent(QFocusEvent* event) override;
	void focusOutEvent(QFocusEvent* event) override;
	void mousePressEvent(QMouseEvent* event) override;
	void mouseMoveEvent(QMouseEvent* event) override;
	void mouseReleaseEvent(QMouseEvent* event) override;
	void mouseDoubleClickEvent(QMouseEvent* event) override;
	void hoverEnterEvent(QHoverEvent* event) override;
	void hoverMoveEvent(QHoverEvent* event) override;
	void hoverLeaveEvent(QHoverEvent* event) override;
	void wheelEvent(QWheelEvent* event) override;
	void dragEnterEvent(QDragEnterEvent* event) override;
	void dragMoveEvent(QDragMoveEvent* event) override;
	void dropEvent(QDropEvent* event) override;
	void writeToTerminal(const QByteArray& bytes);
	[[nodiscard]] size_t imagesPainted() const { return this->mFrameImages.count(); }

private:
	[[nodiscard]] bool runsShell() const;
	[[nodiscard]] QString programName() const;
	// libghostty-vt callbacks
	static void cbWritePty(GhosttyTerminal terminal, void* user, const uint8_t* data, size_t len);
	static void cbBell(GhosttyTerminal terminal, void* user);
	static void cbProgress(GhosttyTerminal terminal, void* user, const GhosttyTerminalProgressReport* report);
	void setProgress(const GhosttyTerminalProgressReport& report);
	static void cbProgramStatus(GhosttyTerminal terminal, void* user, const GhosttyTerminalProgramStatus* report);
	void statusRecordsChanged(); // any thread
	void takeProgramStatus();
	static void cbNotification(GhosttyTerminal terminal, void* user, const GhosttyTerminalDesktopNotification* notification);
	static void cbSemanticPrompt(GhosttyTerminal terminal, void* user, const GhosttyTerminalSemanticPrompt* event);
	static void cbTitleChanged(GhosttyTerminal terminal, void* user);
	static bool cbSize(GhosttyTerminal terminal, void* user, GhosttySizeReportSize* out);
	static void cbClipboardWrite(GhosttyTerminal terminal, void* user, const GhosttyClipboardWrite* write);
	static void cbClipboardRead(GhosttyTerminal terminal, void* user, const GhosttyClipboardRead* read);
	static bool cbDeviceAttributes(GhosttyTerminal terminal, void* user, GhosttyDeviceAttributes* out);
	static bool cbColorScheme(GhosttyTerminal terminal, void* user, GhosttyColorScheme* out);
	static void cbRenderHold(GhosttyTerminal terminal, void* user, bool held);

	// Reader thread: one chunk of output.
	void onPtyOutput(const char* data, size_t len);
	// UI thread: the terminal changed since the last call.
	void onOutputParsed();
	void onPtyFinished(int code);
	[[nodiscard]] std::unique_lock<std::recursive_mutex> lockTerminal() const {
		return std::unique_lock(this->mTermLock);
	}
	// A cell as it is painted.
	struct FrameCell {
		char32_t character = 0; // the first one of `text`; 0 and space show nothing
		QString text;           // only if the cell has more than that one
		QColor fg;
		QColor bg;
		GhosttyStyle style {};
		int width = 1;
		bool selected = false;
		bool link = false; // underlined as the link under the pointer
	};
	void resizePty();
	// Copies the terminal's screen for painting; needs mTermLock and mFrameLock, and
	// ghostty_render_state_end_update before the copy is read.
	void beginFrame();
	// Moves animated images on and asks for the next frame in time; needs mTermLock.
	void tickAnimations();
	void applyImageOptions();
	void onHoldTimeout();
	void updateFont();
	void applyColors();
	// Tells a program that asked to hear of it (mode 2031) that light and dark changed.
	void reportColorScheme();
	void applyCursorDefaults();
	void applyScrollbackLimit();
	void applyProgramClipboard();
	void recalcGrid();
	// Starts the program once the item has a size and its window has been shown: before that
	// the size is provisional, and programs that read it only once would keep it. `force` skips
	// waiting for the window.
	void ensureStarted(bool force = false);
	[[nodiscard]] bool windowShown() const;
	// Where the program starts; empty for this app's own directory.
	[[nodiscard]] QString startDirectory() const;
	void refreshScrollState();
	// History is compressed in small steps once nothing wrote or read it for a moment (as Ghostty
	// does); reading compressed history unpacks it by itself.
	void historyUsed() const { this->mCompress.start(CompressIdleMs); }
	void compressStep();
	void scheduleScrollChanged();
	void clearSelection();
	void setSelection(const GhosttySelection& selection);

	// Lines of history the terminal holds, including lines past scrollbackLines that it has not
	// dropped yet (it drops whole pages); the view never shows those.
	[[nodiscard]] int historyRows() const;
	[[nodiscard]] QColor colorNow(GhosttyTerminalData which, const QColor& fallback) const;
	[[nodiscard]] GhosttyTerminalScrollbar scrollbar() const;
	[[nodiscard]] bool modeEnabled(GhosttyMode mode) const;
	[[nodiscard]] bool mouseTracking() const;
	// Whether the mouse belongs to the app with these keys held. Shift keeps it here, unless the
	// app asked for that as well (see mouseShiftCapture).
	[[nodiscard]] bool appTakesMouse(Qt::KeyboardModifiers mods) const;
	[[nodiscard]] GhosttyPoint viewportPoint(const QPointF& p) const;
	[[nodiscard]] QString rowText(GhosttyPointTag tag, uint32_t y) const;
	[[nodiscard]] QString formatSelection(const GhosttySelection& selection) const;
	// History and screen up to the last line with text; false if there is nothing.
	[[nodiscard]] bool allSelection(GhosttySelection* out) const;
	// The output of the last command that ended and printed something.
	[[nodiscard]] bool lastOutput(GhosttySelection* out) const;
	// What was typed at the newest prompt, as one line. Only right after it was submitted.
	[[nodiscard]] QString submittedCommand() const;
	void addShellIntegration(const QString& program, QStringList& args, QStringList& env) const;
	void setPrimarySelectionText();
	bool sendKey(QKeyEvent* event, GhosttyKeyAction action);
	void sendKeyCode(GhosttyKey key, GhosttyMods mods);
	bool forwardMouse(QMouseEvent* event, GhosttyMouseAction action);
	void sendMouse(GhosttyMouseAction action, GhosttyMouseButton button, const QPointF& pos, Qt::KeyboardModifiers mods);
	void pasteText(const QString& text);
	// Whether something dragged over the terminal can be dropped here. Only ever as a copy: a move
	// would make the other program delete its text or file.
	bool acceptDrag(QDropEvent* event) const;
	// Selecting with the mouse: ghostty's gesture counts clicks (cell, word, line), follows drags
	// and asks to scroll when the pointer leaves the view.
	void startSelection(const QPointF& pos);
	// Shift+click: the selection runs from its far end to the click; dragging moves that end.
	void extendSelection(const QPointF& pos);
	void dragSelection(const QPointF& pos);
	void endSelection(const QPointF& pos);
	void updateAutoscroll();
	void autoscrollTick();
	void middlePress(const QPointF& pos);
	void stopMiddleScroll();
	void middleScrollTick();
	// Which way the view should scroll for the drag: -1 up, 1 down, 0 not at all.
	[[nodiscard]] int autoscrollDirection() const;
	void setGestureGeometry(GhosttySelectionGestureEvent event, const QPointF& pos) const;

	// A match in screen coordinates (rows counted from the oldest line the terminal holds);
	// the end is inclusive.
	struct SearchMatch {
		int startY = 0;
		int startX = 0;
		int endY = 0;
		int endX = 0;
	};
	// Where each UTF-16 unit of the search text sits on the screen.
	struct TextCell {
		int y = 0;
		uint16_t x = 0;
		uint16_t width = 1;
	};
	// Appends one screen row (counted from the oldest line the terminal holds) to a text and its
	// cells, blanks included. Returns whether the row wraps into the next one; `contentEnd` is
	// where the text ends without the blanks at the end of the row.
	bool appendRowText(int y, QString& text, std::vector<TextCell>& cells, qsizetype* contentEnd) const;
	[[nodiscard]] bool rowWraps(int y) const;

	// A link in screen rows (counted from the oldest line the terminal holds); the end is inclusive.
	struct Link {
		int startY = 0;
		int startX = 0;
		int endY = 0;
		int endX = 0;
		QString uri;

		[[nodiscard]] bool valid() const { return !this->uri.isEmpty(); }
		bool operator==(const Link&) const = default;
	};
	[[nodiscard]] Link linkAtCell(int col, int viewportRow) const;
	[[nodiscard]] Link linkAtPosition(const QPointF& p) const;
	[[nodiscard]] Link hyperlinkAt(int x, int y) const;
	[[nodiscard]] QString hyperlinkUri(int x, int y) const;
	[[nodiscard]] Link writtenLinkAt(int x, int y) const;
	// The absolute path of a file or directory named in the text, relative to the shell's directory;
	// empty if there is none.
	[[nodiscard]] QString resolveFile(const QString& name) const;
	// The URLs and files written out in the rows on screen, for underlining them all.
	[[nodiscard]] std::vector<Link> visibleLinks() const;
	// Whether all links are underlined now (linkUnderlineAll and the link keys held).
	[[nodiscard]] bool showAllLinks() const;
	// Whether `mods` are the keys that make links clickable now.
	[[nodiscard]] bool linkKeysHeld(Qt::KeyboardModifiers mods) const;
	// Finds the link under the pointer again (pointer moved, keys changed, output, scrolling).
	void updateHoveredLink();
	// The pointer: a hand on a link that opens, else the shape the program asked for (OSC 22).
	void updatePointerShape();
	// Follows Ctrl and Shift from the keyboard, for links under a pointer that does not move.
	void trackLinkKeys(QKeyEvent* event, bool pressed);

	// Reads history and screen into mSearchText unless nothing changed since the last read.
	void readSearchText();
	// Finds the matches again. The current match stays if `keep` and it is still there; else
	// the nearest one above it, or above the bottom of the view, becomes current.
	void runSearch(bool keep);
	void selectMatch(int index, bool scroll);
	void scrollToMatch(const SearchMatch& match);
	// How far the rows moved since the matches were found (old history dropped); false if unknown
	// or if they are on the screen that does not show now.
	[[nodiscard]] bool searchShift(int* out) const;
	[[nodiscard]] int viewportBottomRow() const;
	void terminalChanged();
	// Fills searchMarks from mMatches; called before every searchChanged.
	void updateSearchMarks();
	// The screen row at the top of history the view can show, and the rows it covers in all.
	[[nodiscard]] std::pair<int, int> markRange() const;

	Pty mPty;
	mutable std::recursive_mutex mTermLock;
	std::atomic<bool> mOutputPending = false;
	GhosttyTerminal mTerm = nullptr;

	// Synchronized output (mode 2026): while a program holds the screen, painting repeats the last
	// complete frame, which is copied when the hold begins. Guarded by mTermLock.
	bool mHeld = false;
	QElapsedTimer mLastBell; // guarded by mTermLock, like every callback
	uint64_t mHoldCount = 0;  // tells holds apart
	bool mFrameFresh = false; // a frame was copied that the UI has not heard of yet
	uint64_t mTimedHold = 0;  // the hold mHoldTimeout runs for (UI thread)
	QTimer mHoldTimeout;

	// What paint() draws, guarded by mFrameLock (always taken after mTermLock).
	std::mutex mFrameLock;
	GhosttyRenderState mRender = nullptr;
	int mFrameTop = 0; // the screen row at the top of the frame
	images::Frame mFrameImages;
	images::Writer mWriter; // everything programs write goes through it, under mTermLock
	std::vector<FrameCell> mFrameCells; // row by row, kept to save allocations
	cellpainter::Rects mFrameRects;
	cellpainter::Glyphs mFrameGlyphs;
	QTimer mAnimation; // the next frame of an animated image is due
	GhosttyRenderStateRowIterator mRowIter = nullptr;
	GhosttyRenderStateRowCells mRowCells = nullptr;
	GhosttyKeyEncoder mKeyEncoder = nullptr;
	GhosttyKeyEvent mKeyEvent = nullptr;
	QByteArray mKeyText; // the key event borrows it
	GhosttyMouseEncoder mMouseEncoder = nullptr;
	GhosttyMouseEvent mMouseEvent = nullptr;
	GhosttyFormatter mFormatter = nullptr;
	GhosttyColorRgb mBasePalette[256] {};

	QString mFontFamily;
	qreal mFontSize = 12;
	QFont mFont;
	qreal mCellW = 8;
	qreal mCellH = 16;
	qreal mAscent = 12;
	// A cell in device pixels, as programs are told; guarded by mTermLock like the two above.
	QSize mCellPixels {8, 16};
	qreal mScale = 1;

	QString mCursorStyle = QStringLiteral("block");
	bool mCursorBlink = true;
	bool mDrawBoxCharacters = true; // lines, blocks and Braille: ours instead of the font's
	bool mLigatures = true;         // neighbors in the shapes the font has for them together
	bool mPasswordLock = true;
	bool mCursorBlinking = true; // as the terminal last drew it (apps can change it)
	bool mBlinkOn = true;
	QTimer mBlinkTimer;

	int mPaddingX = 2;
	int mPaddingY = 2;
	qreal mReservedRight = 0;
	QColor mForeground {0xeb, 0xee, 0xf0};
	QColor mBackground {0x0a, 0x0f, 0x10};
	bool mPaintsBackground = true;
	qreal mMinimumContrast = 1;
	QColor mCursorColor {0x7a, 0xd6, 0xee};
	QColor mSelectionColor {0x4e, 0xad, 0xc3};
	QColor mSelectionText {0xeb, 0xee, 0xf0};
	QVariantList mPaletteVar;
	// Light or dark, by the background; guarded by mTermLock.
	GhosttyColorScheme mColorScheme = GHOSTTY_COLOR_SCHEME_DARK;
	GhosttyColorScheme mReportedScheme = GHOSTTY_COLOR_SCHEME_DARK; // last told or announced (UI thread)
	QColor mMatchColor {0x63, 0x3b, 0x48};
	QColor mMatchText {0xff, 0xd8, 0xe4};
	QColor mCurrentMatchColor {0xef, 0xb8, 0xc8};
	QColor mCurrentMatchText {0x4a, 0x25, 0x32};

	// Bumped on every change to the terminal's content.
	std::atomic<uint64_t> mGeneration = 0;
	QString mSearchQuery;
	bool mSearchCase = false;
	bool mSearchWord = false;
	bool mSearchRegex = false;
	bool mSearchInvalid = false;
	std::vector<SearchMatch> mMatches; // oldest first
	int mCurrentMatch = -1;            // index into mMatches
	QString mSearchText;
	std::vector<TextCell> mSearchCells;
	uint64_t mSearchTextGeneration = UINT64_MAX;
	GhosttyTrackedGridRef mSearchAnchor = nullptr; // the bottom row when the text was read
	int mSearchAnchorY = 0;
	bool mSearchedAlt = false; // the text was that of a full-screen program
	QTimer mSearchRefresh;
	QList<qreal> mSearchMarks;
	qreal mSearchCurrentMark = -1;

	QString mCommand;
	QStringList mArguments;
	QString mWorkingDirectory;
	QString mTitle;

	int mCols = 80;
	int mRows = 24;
	bool mStarted = false;
	QString mProgramClipboard = QStringLiteral("write");
	QString mKeepOpen = QStringLiteral("error");
	QString mProgram;             // as started
	bool mInteractiveShell = false;
	QElapsedTimer mRuntime;
	bool mEnded = false;
	int mExitCode = 0;
	QString mEndReason;
	int mEndNumber = 0;
	[[nodiscard]] bool programMissing() const;
	QTimer mStartFallback; // starts the program anyway if the window is never shown
	QTimer mDirectoryCheck; // reads the working directory again after output
	QString mDirectoryName;
	QString mPlace;
	QString mProgramKind;
	QString mNextProgram; // shown once it has run for a moment
	QTimer mProgramDelay;
	void updatePlace(const QString& dir);
	void checkDirectory();
	[[nodiscard]] QString runningProgram() const;
	void checkProgram();
	void setProgram(const QString& kind);
	QPointer<QQuickWindow> mWatchedWindow;
	bool mComplete = false;

	static constexpr int CompressIdleMs = 250;
	static constexpr int CompressStepMs = 1;
	mutable QTimer mCompress;
	int mScrollbackMax = 10000;
	int mScrollbackMemory = 200;
	int mImageMemory = 320;
	int mCachedScrollback = 0;
	int mCachedOffset = 0;
	bool mCachedAlt = false;
	bool mScrollSignalPending = false;

	bool mSelecting = false; // the left button is down for selecting
	bool mExtending = false; // that press was a Shift+click extension
	GhosttyTrackedGridRef mAnchor = nullptr; // the end a Shift+click extension keeps
	GhosttySelectionGesture mGesture = nullptr;
	GhosttySelectionGestureEvent mPressEvent = nullptr;
	GhosttySelectionGestureEvent mReleaseEvent = nullptr;
	GhosttySelectionGestureEvent mDragEvent = nullptr;
	GhosttySelectionGestureEvent mTickEvent = nullptr;
	QPointF mDragPos; // where the pointer was last while selecting
	QTimer mAutoscroll;
	int mWheelAccum = 0;
	QString mMiddleClick = QStringLiteral("paste");
	QTimer mMiddleScroll;        // runs while the middle button's scrolling is on
	QElapsedTimer mMiddleClock;  // since the last tick
	QPointF mScrollOrigin;
	qreal mMiddleRows = 0;       // part of a row still to scroll
	bool mMiddleHeld = false;    // the button that started it is still down
	bool mMiddleDragged = false; // and the pointer moved away meanwhile: letting go ends it
	QString mMiddleLink;         // the link a middle press was on
	Qt::MouseButton mIgnoredRelease = Qt::NoButton; // its press only ended the scrolling

	QString mLinkClick = QStringLiteral("ctrl");
	QString mMouseShiftCapture = QStringLiteral("app");
	bool mShellIntegration = true;
	bool mPromptSeen = false; // the shell marks its prompts; with the terminal's lock
	bool mCommandRunning = false; // as the shell reports it; with the terminal's lock
	QElapsedTimer mCommandTime;   // since it started; invalid without one; with the terminal's lock
	QString mCommandLine;         // what it is; with the terminal's lock
	// Title and body of what is not handed to the UI yet: the first and the newest one, however
	// many a program sends; with the terminal's lock.
	std::vector<std::pair<QString, QString>> mNotifications;
	// The newest report the UI thread did not take yet; under the terminal's lock.
	std::optional<GhosttyTerminalProgressReport> mNewProgress;
	QString mProgressState;
	int mProgress = -1;
	ProgramStatus mStatusRecords;  // under the terminal's lock, like the next one
	bool mStatusPending = false;   // the UI thread was told to look at the records
	ProgramStatus::Summary mStatus; // as the UI thread last saw it
	quint64 mStatusTold = 0;       // the serial of the last attentionRequested
	QTimer mAttention;             // waits a moment: a program may go on by itself
	QTimer mProgressTimeout; // takes away what a program left behind
	bool mZoomWheel = true;
	bool mPasteProtection = true;
	bool mLinkUnderlineAll = true;
	bool mAllLinksShown = false;
	QPointF mPointer;
	bool mPointerInside = false;
	Qt::CursorShape mPointerShape = Qt::IBeamCursor;
	Qt::KeyboardModifiers mPointerMods;
	Link mHoverLink;
	// Which names in the text are files, looked up again every second; with the terminal's lock.
	struct FileNames {
		QElapsedTimer age;
		QString directory;
		bool remote = false; // the text comes from another machine
		QHash<QString, QString> paths;
	};
	mutable FileNames mFileNames;
	// Links underlined in the last frame, and how its search matches were placed (see searchShift).
	std::vector<Link> mFrameLinks;
	bool mFrameShowsMatches = false;
	int mFrameShift = 0;
	QString mPressedLink; // the link a left press started on, opened if the release is on it too
	QString mLastOpenedLink; // the clicks of a double click open a link once
	QElapsedTimer mLastOpened;
	int mMouseButtonsDown = 0;
	QSet<int> mKeysDown; // keys whose press went to the app, so their release can follow
};
