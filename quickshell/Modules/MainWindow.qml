pragma ComponentBehavior: Bound

import QtQuick
import Quickshell
import Starch.Console
import qs.DCommon.Common
import qs.DCommon.Widgets
import qs.Services

FloatingWindow {
    id: window

    title: terminal.title !== "" ? terminal.title : "Console"
    implicitWidth: 804
    implicitHeight: 520
    minimumSize: Qt.size(320, 200)
    color: DmsColors.terminalBackground

    onClosed: Qt.quit()

    FloatingWindowControls {
        id: windowControls
        targetWindow: window
    }

    DWindowHeader {
        id: header

        anchors.top: parent.top
        anchors.left: parent.left
        anchors.right: parent.right
        controls: windowControls
        title: window.title
        onCloseRequested: Qt.quit()
    }

    TerminalView {
        id: terminal

        anchors.top: header.bottom
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        focus: true

        fontFamily: AppSettings.fontFamily
        fontSize: AppSettings.fontSize
        cursorStyle: AppSettings.cursorStyle
        cursorBlink: AppSettings.cursorBlink
        scrollbackLines: AppSettings.scrollbackLines
        paddingX: AppSettings.paddingX
        paddingY: AppSettings.paddingY
        command: AppSettings.command
        workingDirectory: AppSettings.workingDirectory

        background: DmsColors.terminalBackground
        foreground: DmsColors.terminalForeground
        cursorColor: DmsColors.terminalCursor
        selectionColor: DmsColors.terminalSelection
        selectionTextColor: DmsColors.terminalSelectionText
        palette: DmsColors.ansi

        onExited: Qt.quit()
        Component.onCompleted: forceActiveFocus()
    }
}
