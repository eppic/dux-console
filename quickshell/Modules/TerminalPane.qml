import QtQuick
import Starch.Console
import qs.Services

// One terminal with the app's settings and DMS colors applied.
TerminalView {
    id: pane

    required property int tabId
    // Directory this tab was opened in; empty uses the configured default.
    required property string cwd

    fontFamily: AppSettings.fontFamily
    fontSize: AppSettings.fontSize
    cursorStyle: AppSettings.cursorStyle
    cursorBlink: AppSettings.cursorBlink
    scrollbackLines: AppSettings.scrollbackLines
    paddingX: AppSettings.paddingX
    paddingY: AppSettings.paddingY
    command: AppSettings.command
    workingDirectory: cwd !== "" ? cwd : AppSettings.workingDirectory

    background: DmsColors.terminalBackground
    foreground: DmsColors.terminalForeground
    cursorColor: DmsColors.terminalCursor
    selectionColor: DmsColors.terminalSelection
    selectionTextColor: DmsColors.terminalSelectionText
    palette: DmsColors.ansi

    TerminalScrollbar {
        terminal: pane
    }
}
