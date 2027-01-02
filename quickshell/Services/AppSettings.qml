pragma Singleton

import QtQuick
import Quickshell
import Dux.Console

// Terminal settings from ~/.config/dux/console/settings.json.
// Unset values fall back to DMS (font) or built-in defaults.
Singleton {
    id: root

    readonly property string configPath: config.configPath
    readonly property string theme: config.theme
    readonly property string colorSource: config.colorSource
    readonly property string preset: config.preset
    readonly property bool alwaysBlack: config.alwaysBlack
    readonly property string minimumContrast: config.minimumContrast
    readonly property int opacity: config.opacity
    readonly property bool backgroundBlur: config.backgroundBlur
    readonly property string motionDuration: config.motionDuration
    readonly property bool reduceMotion: config.reduceMotion
    readonly property string fontFamily: config.fontFamily !== "" ? config.fontFamily : DmsColors.monoFontFamily
    readonly property real fontSize: config.fontSize
    readonly property string cursorStyle: config.cursorStyle
    readonly property bool cursorBlink: config.cursorBlink
    readonly property int scrollbackLines: config.scrollbackLines
    readonly property int scrollbackMemory: config.scrollbackMemory
    readonly property int imageMemory: config.imageMemory
    readonly property int paddingX: config.paddingX
    readonly property int paddingY: config.paddingY
    readonly property string command: config.command
    readonly property bool shellIntegration: config.shellIntegration
    readonly property string workingDirectory: config.workingDirectory
    readonly property string tabBar: config.tabBar
    readonly property string newTabButton: config.newTabButton
    readonly property string newTabDirectory: config.newTabDirectory
    readonly property string newWindowDirectory: config.newWindowDirectory
    readonly property string scrollbar: config.scrollbar
    readonly property string minimap: config.minimap
    readonly property string confirmClose: config.confirmClose
    readonly property string keepTabOpen: config.keepTabOpen
    readonly property string findBarPosition: config.findBarPosition
    readonly property string allAction: config.allAction
    readonly property string linkClick: config.linkClick
    readonly property string middleClick: config.middleClick
    readonly property string mouseShiftCapture: config.mouseShiftCapture
    readonly property string programClipboard: config.programClipboard
    // Zooming changes only the running terminals, never the settings; 100 % is fontSize.
    readonly property string zoomScope: config.zoomScope
    readonly property bool zoomWheel: config.zoomWheel
    readonly property bool zoomHint: config.zoomHint
    readonly property string bell: config.bell
    readonly property bool programNotify: config.programNotify
    readonly property bool progressBar: config.progressBar
    readonly property bool drawBoxCharacters: config.drawBoxCharacters
    readonly property bool ligatures: config.ligatures
    readonly property bool passwordLock: config.passwordLock
    readonly property bool passwordNotify: config.passwordNotify
    readonly property bool pasteProtection: config.pasteProtection
    readonly property bool commandNotify: config.commandNotify
    readonly property int commandNotifyAfter: config.commandNotifyAfter
    readonly property bool copyHint: config.copyHint
    readonly property bool linkUnderlineAll: config.linkUnderlineAll
    readonly property string newTabPosition: config.newTabPosition
    readonly property string tabSwitch: config.tabSwitch
    readonly property bool folderIcons: config.folderIcons
    readonly property bool programIcons: config.programIcons
    // action name -> list of key sequence strings (empty list = turned off with "none")
    readonly property var keybinds: config.keybinds
    // What is wrong in the file, "line N: key: why"; empty when it is fine.
    readonly property var problems: config.problems

    // For the settings window: the settings as they are in the file (key -> value, unset ones with
    // their default), and changing them.
    readonly property var values: config.values
    readonly property string fileError: config.fileError
    readonly property string writeError: config.writeError
    readonly property var monospaceFonts: config.monospaceFonts()

    function set(key, value) {
        return config.set(key, value);
    }

    readonly property var defaultKeys: config.defaultKeys

    // Changes the keys of one or more actions: { action: [sequences] }.
    function setKeybinds(keys) {
        return config.setKeybinds(keys);
    }

    function keyText(key, modifiers) {
        return config.keyText(key, modifiers);
    }

    function isTypingKey(key, modifiers) {
        return config.isTypingKey(key, modifiers);
    }

    function resetAll() {
        return config.resetAll();
    }

    function openFile() {
        return config.openFile();
    }

    // What the reset buttons of the settings rows ask (Style.settings).
    function hasSetting(key) {
        return config.defaults[key] !== undefined;
    }

    function isDefault(keys) {
        return keys.every(key => config.values[key] === config.defaults[key]);
    }

    function resetToDefault(keys) {
        keys.forEach(key => config.set(key, config.defaults[key]));
    }

    // Fires on every reload that finds problems, also the same ones again.
    signal problemsReported

    ConsoleSettings {
        id: config

        onProblemsChanged: if (problems.length > 0) root.problemsReported()
    }
}
