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
    readonly property int paddingX: config.paddingX
    readonly property int paddingY: config.paddingY
    readonly property string command: config.command
    readonly property string workingDirectory: config.workingDirectory
    readonly property string tabBar: config.tabBar
    readonly property string newTabDirectory: config.newTabDirectory
    readonly property string scrollbar: config.scrollbar
    readonly property string confirmClose: config.confirmClose
    readonly property string findBarPosition: config.findBarPosition
    readonly property string allAction: config.allAction
    readonly property string linkClick: config.linkClick
    // action name -> list of key sequence strings (empty list = disabled)
    readonly property var keybinds: config.keybinds

    ConsoleSettings {
        id: config
    }
}
