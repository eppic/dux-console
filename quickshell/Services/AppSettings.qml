pragma Singleton

import QtQuick
import Quickshell
import Starch.Console

// Terminal settings from ~/.config/starch-console/settings.json.
// Unset values fall back to DMS (font) or built-in defaults.
Singleton {
    id: root

    readonly property string configPath: config.configPath
    readonly property string fontFamily: config.fontFamily !== "" ? config.fontFamily : DmsColors.monoFontFamily
    readonly property real fontSize: config.fontSize
    readonly property string cursorStyle: config.cursorStyle
    readonly property bool cursorBlink: config.cursorBlink
    readonly property int scrollbackLines: config.scrollbackLines
    readonly property int scrollbackMemory: config.scrollbackMemory
    readonly property int paddingX: config.paddingX
    readonly property int paddingY: config.paddingY
    readonly property string command: config.command
    readonly property string workingDirectory: config.workingDirectory
    readonly property string tabBar: config.tabBar
    readonly property string newTabButton: config.newTabButton
    readonly property bool menuButton: config.menuButton
    readonly property string newTabDirectory: config.newTabDirectory
    readonly property string newWindowDirectory: config.newWindowDirectory
    readonly property string scrollbar: config.scrollbar
    readonly property string confirmClose: config.confirmClose
    readonly property string keepTabOpen: config.keepTabOpen
    readonly property string findBarPosition: config.findBarPosition
    readonly property string allAction: config.allAction
    readonly property string linkClick: config.linkClick
    readonly property string mouseShiftCapture: config.mouseShiftCapture
    readonly property string programClipboard: config.programClipboard
    // Zooming changes only the running terminals, never the settings; 100 % is fontSize.
    readonly property string zoomScope: config.zoomScope
    readonly property bool zoomWheel: config.zoomWheel
    readonly property bool zoomHint: config.zoomHint
    readonly property string bell: config.bell
    readonly property bool copyHint: config.copyHint
    readonly property bool linkUnderlineAll: config.linkUnderlineAll
    readonly property string newTabPosition: config.newTabPosition
    readonly property string tabSwitch: config.tabSwitch
    // action name -> list of key sequence strings (empty list = turned off with "none")
    readonly property var keybinds: config.keybinds
    // What is wrong in the file, "line N: key: why"; empty when it is fine.
    readonly property var problems: config.problems

    // Fires on every reload that finds problems, also the same ones again.
    signal problemsReported

    ConsoleSettings {
        id: config

        onProblemsChanged: if (problems.length > 0) root.problemsReported()
    }
}
