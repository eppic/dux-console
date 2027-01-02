import QtQuick
import qs.DCommon.Common
import qs.DCommon.Settings
import qs.Services
import Dux.Console
import "../../DCommon/Common/StockTheme.js" as StockTheme

SettingsPage {
    SettingsCard {
        title: I18n.tr("Theme", "settings section")

        ChoiceRow {
            text: I18n.tr("Theme", "setting name, light or dark")
            settingKey: "theme"
            keywords: I18n.tr("dark light mode", "settings search keywords, space separated, add synonyms in your language")
            model: [I18n.tr("Auto", "theme choice"), I18n.tr("Light", "theme choice"), I18n.tr("Dark", "theme choice")]
            values: ["auto", "light", "dark"]
        }

        ChoiceRow {
            text: I18n.tr("Color Source", "setting name")
            settingKey: "colorSource"
            keywords: I18n.tr("palette preset dms", "settings search keywords, space separated, add synonyms in your language")
            description: value !== "auto" ? "" : DmsColors.fromDms ? I18n.tr("Using %1 colors", "color source status, %1 is Dux Shell").arg("Dux Shell") : I18n.tr("%1 not detected, using the preset", "color source status, %1 is Dux Shell").arg("Dux Shell")
            model: [I18n.tr("Auto", "color source choice"), I18n.tr("Preset", "color source choice")]
            values: ["auto", "preset"]
        }

        ListRow {
            enabled: !DmsColors.fromDms
            text: I18n.tr("Preset", "setting name, a color palette")
            settingKey: "preset"
            options: StockTheme.presetNames().map(name => StockTheme.presetLabel(name))
            optionValues: StockTheme.presetNames()
        }

        SwitchRow {
            enabled: DmsColors.dark
            text: I18n.tr("Always Black", "setting name")
            settingKey: "alwaysBlack"
            description: I18n.tr("Pure black background in the dark theme", "setting description")
            keywords: "amoled oled"
        }
    }

    SettingsCard {
        title: I18n.tr("Transparency", "settings section")

        SliderRow {
            text: I18n.tr("Opacity", "window opacity setting name")
            settingKey: "opacity"
            description: I18n.tr("Of the background, text stays solid", "setting description")
            keywords: I18n.tr("transparent translucent see-through", "settings search keywords, space separated, add synonyms in your language")
            minimum: 0
            maximum: 100
            unit: "%"
        }

        SwitchRow {
            visible: Compositor.canBlur
            text: I18n.tr("Background Blur", "setting name")
            settingKey: "backgroundBlur"
            description: I18n.tr("Requires opacity below 100%", "setting description")
        }
    }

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

        SwitchRow {
            text: I18n.tr("Ligatures", "setting name, joined characters of a font")
            settingKey: "ligatures"
            description: I18n.tr("Joins characters such as -> and !=, if the font has shapes for them", "setting description")
            keywords: I18n.tr("arrows symbols joined font features", "settings search keywords, space separated, add synonyms in your language")
        }

        ChoiceRow {
            text: I18n.tr("Minimum Contrast", "setting name")
            settingKey: "minimumContrast"
            description: I18n.tr("Adjusts hard-to-read text colors in these themes", "setting description")
            keywords: I18n.tr("readable legibility accessibility colors", "settings search keywords, space separated, add synonyms in your language")
            model: [I18n.tr("Off", "minimum contrast choice"), I18n.tr("Light", "minimum contrast choice, in the light theme"), I18n.tr("Dark", "minimum contrast choice, in the dark theme"), I18n.tr("Both", "minimum contrast choice, in the light and the dark theme")]
            values: ["off", "light", "dark", "both"]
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

        SwitchRow {
            text: I18n.tr("Lock for Passwords", "setting name")
            settingKey: "passwordLock"
            description: I18n.tr("Shows a lock instead of the cursor while a program asks for a password", "setting description")
            keywords: I18n.tr("password secret icon sudo", "settings search keywords, space separated, add synonyms in your language")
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

        ChoiceRow {
            text: I18n.tr("Minimap", "setting name")
            settingKey: "minimap"
            description: I18n.tr("The history in small beside the text. Full-screen programs have none", "setting description")
            keywords: I18n.tr("overview search find", "settings search keywords, space separated, add synonyms in your language")
            model: [I18n.tr("Always", "minimap choice"), I18n.tr("While Searching", "minimap choice"), I18n.tr("Never", "minimap choice")]
            values: ["always", "search", "never"]
        }
    }

    SettingsCard {
        title: I18n.tr("Motion", "settings section")

        ListRow {
            text: I18n.tr("Duration", "animation duration setting name")
            settingKey: "motionDuration"
            keywords: I18n.tr("animation speed", "settings search keywords, space separated, add synonyms in your language")
            options: [I18n.tr("Off", "animation duration option"), I18n.tr("Shorter", "animation duration option"), I18n.tr("Short", "animation duration option"), I18n.tr("Medium", "animation duration option"), I18n.tr("Long", "animation duration option"), I18n.tr("Longer", "animation duration option")]
            optionValues: ["off", "shorter", "short", "medium", "long", "longer"]
        }

        SwitchRow {
            text: I18n.tr("Reduce Motion", "setting name")
            settingKey: "reduceMotion"
            keywords: I18n.tr("accessibility animation", "settings search keywords, space separated, add synonyms in your language")
        }
    }
}
