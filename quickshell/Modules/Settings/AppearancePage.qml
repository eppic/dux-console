import QtQuick
import qs.DCommon.Common
import qs.DCommon.Settings
import qs.Services

SettingsPage {
    SettingsCard {
        title: I18n.tr("Text", "settings section")

        SettingsDropdownRow {
            readonly property string family: AppSettings.values.fontFamily
            // A font that is not installed, or not known as monospaced, still shows.
            readonly property var families: family === "" || AppSettings.monospaceFonts.includes(family) ? AppSettings.monospaceFonts : [family].concat(AppSettings.monospaceFonts)

            text: I18n.tr("Font", "setting name")
            settingKey: "fontFamily"
            description: I18n.tr("Automatic follows the shell's monospace font", "setting description")
            options: [I18n.tr("Automatic", "font choice")].concat(families)
            optionValues: ["auto"].concat(families)
            optionFontMap: families.reduce((map, name) => Object.assign(map, {[name]: name}), {})
            enableFuzzySearch: true
            dropdownWidth: 260
            currentValue: family === "" ? "auto" : family
            onValueChanged: value => AppSettings.set("fontFamily", value === "auto" ? "" : value)
        }

        SliderRow {
            text: I18n.tr("Font Size", "setting name")
            settingKey: "fontSize"
            keywords: I18n.tr("zoom text bigger smaller", "settings search keywords, space separated, add synonyms in your language")
            minimum: 6
            maximum: 32
            unit: "pt"
        }
    }

    SettingsCard {
        title: I18n.tr("Cursor", "settings section")

        ChoiceRow {
            text: I18n.tr("Cursor Shape", "setting name")
            settingKey: "cursorStyle"
            description: I18n.tr("Programs can choose another one", "setting description")
            model: [I18n.tr("Block", "cursor shape"), I18n.tr("Bar", "cursor shape"), I18n.tr("Underline", "cursor shape")]
            values: ["block", "bar", "underline"]
        }

        SwitchRow {
            text: I18n.tr("Blinking Cursor", "setting name")
            settingKey: "cursorBlink"
        }
    }

    SettingsCard {
        title: I18n.tr("Layout", "settings section")

        SliderRow {
            text: I18n.tr("Horizontal Padding", "setting name")
            settingKey: "paddingX"
            description: I18n.tr("Space left and right of the text", "setting description")
            minimum: 0
            maximum: 40
            unit: "px"
        }

        SliderRow {
            text: I18n.tr("Vertical Padding", "setting name")
            settingKey: "paddingY"
            description: I18n.tr("Space above and below the text", "setting description")
            minimum: 0
            maximum: 40
            unit: "px"
        }

        ChoiceRow {
            text: I18n.tr("Scrollbar", "setting name")
            settingKey: "scrollbar"
            description: I18n.tr("Automatic shows it while scrolling", "setting description")
            model: [I18n.tr("Automatic", "scrollbar choice"), I18n.tr("Always", "scrollbar choice"), I18n.tr("Never", "scrollbar choice")]
            values: ["auto", "always", "never"]
        }
    }
}
