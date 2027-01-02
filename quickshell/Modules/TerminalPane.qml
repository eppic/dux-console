import QtQuick
import Dux.Console
import qs.DCommon.Common
import qs.Services

// One terminal with the app's settings and DMS colors applied.
TerminalView {
    id: pane

    required property int tabId
    // Directory this tab was opened in; empty uses the configured default.
    required property string cwd
    // Program and arguments from the command line or a remote request, as JSON; empty runs the shell.
    required property string argsJson

    fontFamily: AppSettings.fontFamily
    // Zoom in percent of the configured font size: the tab's own or the one its window shares
    // (settings.json "zoomScope").
    property real tabZoom: 100
    property real sharedZoom: 100
    readonly property real zoom: AppSettings.zoomScope === "tab" ? tabZoom : sharedZoom

    fontSize: AppSettings.fontSize * zoom / 100
    cursorStyle: AppSettings.cursorStyle
    cursorBlink: AppSettings.cursorBlink
    drawBoxCharacters: AppSettings.drawBoxCharacters
    ligatures: AppSettings.ligatures
    passwordLock: AppSettings.passwordLock
    scrollbackLines: AppSettings.scrollbackLines
    scrollbackMemory: AppSettings.scrollbackMemory
    imageMemory: AppSettings.imageMemory
    paddingX: AppSettings.paddingX
    paddingY: AppSettings.paddingY
    shellIntegration: AppSettings.shellIntegration
    keepOpen: AppSettings.keepTabOpen
    linkClick: AppSettings.linkClick
    middleClick: AppSettings.middleClick
    mouseShiftCapture: AppSettings.mouseShiftCapture
    programClipboard: AppSettings.programClipboard
    zoomWheel: AppSettings.zoomWheel
    pasteProtection: AppSettings.pasteProtection
    linkUnderlineAll: AppSettings.linkUnderlineAll
    command: AppSettings.command
    arguments: argsJson !== "" ? JSON.parse(argsJson) : []
    workingDirectory: cwd !== "" ? cwd : AppSettings.workingDirectory

    background: DmsColors.terminalBackground
    paintsBackground: false // the window does, see MainWindow
    foreground: DmsColors.terminalForeground
    cursorColor: DmsColors.terminalCursor
    selectionColor: DmsColors.terminalSelection
    selectionTextColor: DmsColors.terminalSelectionText
    palette: DmsColors.ansi
    minimumContrast: ["both", DmsColors.modeKey].includes(AppSettings.minimumContrast) ? 3 : 1
    matchColor: DmsColors.terminalMatch
    matchTextColor: DmsColors.terminalMatchText
    currentMatchColor: DmsColors.terminalCurrentMatch
    currentMatchTextColor: DmsColors.terminalCurrentMatchText

    // Opens the find bar with the selection as the query, if it is a single line.
    function openFind() {
        const selection = hasSelection() ? selectedText() : "";
        findBar.open(selection.indexOf("\n") < 0 && selection.length <= 200 ? selection : "");
    }

    function showZoom() {
        zoomHint.show();
    }

    function showCopied() {
        copyHint.show();
    }

    // Back to where the keyboard was in this tab: the find field or the terminal.
    function restoreFocus() {
        if (findBar.opened && findBar.fieldFocused)
            findBar.focusField();
        else
            forceActiveFocus();
    }

    readonly property bool findOpened: findBar.opened

    // F3 and Shift+F3: the next (older) or previous (newer) match; they open the bar when it is closed.
    function stepFind(older) {
        if (!findBar.opened)
            openFind();
        else
            findBar.step(older);
    }

    // The minimap takes room from the text, so the program gets fewer columns while it shows. None for
    // full-screen programs, which have no history, and in windows too narrow to spare the room.
    property Component minimapComponent: null
    readonly property real minimapMaxWidth: Style.spacingXL * 4
    readonly property real scrollbarRoom: Style.scrollbarThickness + Style.scrollbarGap * 2
    // A pixel for each column of the text beside it, more would stay empty. Not from `columns`, which
    // depend on this.
    readonly property real minimapWidth: Math.min(minimapMaxWidth, Math.ceil((width - paddingX * 2 - scrollbarRoom) / (cellWidth + 1)))
    readonly property bool minimapShown: !altScreen && width >= minimapMaxWidth * 4 && (AppSettings.minimap === "always" || (AppSettings.minimap === "search" && findBar.opened))

    reservedRight: minimapShown ? minimapWidth + scrollbarRoom : 0

    Loader {
        anchors.top: parent.top
        anchors.bottom: parent.bottom
        x: pane.width - pane.reservedRight
        width: pane.minimapWidth
        active: pane.minimapShown && pane.visible
        sourceComponent: pane.minimapComponent
        onLoaded: item.terminal = pane
    }

    TerminalScrollbar {
        terminal: pane
    }

    // While another tab is in front, the line is in this one's tab instead (TabProgress).
    ProgressLine {
        anchors.top: parent.top
        anchors.left: parent.left
        anchors.right: parent.right
        progressState: pane.progressState
        percent: pane.progress
    }

    FindBar {
        id: findBar
        terminal: pane
    }

    ScrollOrigin {
        terminal: pane
    }

    LinkHint {
        terminal: pane
        insetRight: pane.reservedRight
    }

    // Below the terminal, which makes room for it: the last lines are the interesting ones.
    readonly property real endBarHeight: endBar.height

    EndBar {
        id: endBar

        anchors.top: parent.bottom
        anchors.left: parent.left
        anchors.right: parent.right
        terminal: pane
    }

    CopyHint {
        id: copyHint
        insetRight: pane.reservedRight
    }

    ZoomHint {
        id: zoomHint
        insetRight: pane.reservedRight
        zoom: pane.zoom
    }
}
