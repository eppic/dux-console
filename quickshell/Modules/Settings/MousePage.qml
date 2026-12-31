import QtQuick
import qs.DCommon.Common
import qs.DCommon.Settings

SettingsPage {
    SettingsCard {
        title: I18n.tr("Mouse", "settings section")

        ChoiceRow {
            text: I18n.tr("Open Links With", "setting name")
            settingKey: "linkClick"
            keywords: I18n.tr("url file path", "settings search keywords, space separated, add synonyms in your language")
            model: [I18n.tr("Ctrl+Click", "link choice"), I18n.tr("Click", "link choice"), I18n.tr("Off", "link choice")]
            values: ["ctrl", "click", "off"]
        }

        ChoiceRow {
            text: I18n.tr("Middle Click", "setting name")
            settingKey: "middleClick"
            description: I18n.tr("Scrolls and opens links as in a browser. Full-screen programs always paste", "setting description")
            keywords: I18n.tr("wheel button autoscroll primary selection links", "settings search keywords, space separated, add synonyms in your language")
            model: [I18n.tr("Paste", "middle click choice"), I18n.tr("Scroll", "middle click choice")]
            values: ["paste", "scroll"]
        }

        SwitchRow {
            text: I18n.tr("Underline All Links", "setting name")
            settingKey: "linkUnderlineAll"
            description: I18n.tr("While Ctrl is held; otherwise only the one under the pointer", "setting description")
            keywords: I18n.tr("url file path", "settings search keywords, space separated, add synonyms in your language")
        }

        ChoiceRow {
            text: I18n.tr("Shift+Mouse", "setting name")
            settingKey: "mouseShiftCapture"
            description: I18n.tr("Selects text in programs that use the mouse, unless they ask for Shift", "setting description")
            model: [I18n.tr("Programs May Ask", "shift+mouse choice"), I18n.tr("Always Selects", "shift+mouse choice")]
            values: ["app", "never"]
        }
    }

    SettingsCard {
        title: I18n.tr("Clipboard", "settings section")

        ChoiceRow {
            text: I18n.tr("Clipboard Access", "setting name, what programs may do with the clipboard")
            settingKey: "programClipboard"
            description: I18n.tr("What programs may do, also over SSH. Reading shows them what you copied", "setting description")
            keywords: I18n.tr("clipboard osc 52 tmux", "settings search keywords, space separated, add synonyms in your language")
            model: [I18n.tr("Copy", "clipboard choice"), I18n.tr("Copy and Read", "clipboard choice"), I18n.tr("Neither", "clipboard choice")]
            values: ["write", "readWrite", "off"]
        }

        ChoiceRow {
            text: I18n.tr("Select All", "setting name")
            description: I18n.tr("Whether the menu entry and its shortcut also copy", "setting description")
            settingKey: "allAction"
            model: [I18n.tr("Select and Copy", "select all choice"), I18n.tr("Only Select", "select all choice")]
            values: ["selectAndCopy", "select"]
        }

        SwitchRow {
            text: I18n.tr("Show When Copied", "setting name")
            settingKey: "copyHint"
            description: I18n.tr("A short note at the bottom of the window", "setting description")
        }
    }

    SettingsCard {
        title: I18n.tr("Zoom", "settings section")

        ChoiceRow {
            text: I18n.tr("Zoom Applies To", "setting name")
            settingKey: "zoomScope"
            model: [I18n.tr("This Tab", "zoom choice"), I18n.tr("This Window", "zoom choice"), I18n.tr("All Windows", "zoom choice")]
            values: ["tab", "window", "all"]
        }

        SwitchRow {
            text: I18n.tr("Zoom With Ctrl+Wheel", "setting name")
            settingKey: "zoomWheel"
        }

        SwitchRow {
            text: I18n.tr("Show Zoom Level", "setting name")
            settingKey: "zoomHint"
            description: I18n.tr("For a moment after it changed", "setting description")
        }
    }

    SettingsCard {
        title: I18n.tr("Search", "settings section")

        ListRow {
            text: I18n.tr("Find Bar Position", "setting name")
            settingKey: "findBarPosition"
            options: [I18n.tr("Top left", "find bar position"), I18n.tr("Top center", "find bar position"), I18n.tr("Top right", "find bar position"), I18n.tr("Bottom left", "find bar position"), I18n.tr("Bottom center", "find bar position"), I18n.tr("Bottom right", "find bar position")]
            optionValues: ["topLeft", "topCenter", "topRight", "bottomLeft", "bottomCenter", "bottomRight"]
        }
    }
}
