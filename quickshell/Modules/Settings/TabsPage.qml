import QtQuick
import qs.DCommon.Common
import qs.DCommon.Settings

SettingsPage {
    SettingsCard {
        title: I18n.tr("Tabs", "settings section")

        ChoiceRow {
            text: I18n.tr("Tab Bar", "setting name")
            settingKey: "tabBar"
            model: [I18n.tr("From Two Tabs", "tab bar choice"), I18n.tr("Always", "tab bar choice")]
            values: ["multiple", "always"]
        }

        ChoiceRow {
            text: I18n.tr("New Tabs Start In", "setting name")
            settingKey: "newTabDirectory"
            keywords: I18n.tr("directory", "settings search keywords, space separated, add synonyms in your language")
            model: [I18n.tr("Current Folder", "start folder choice"), I18n.tr("Start Folder", "start folder choice")]
            values: ["active", "home"]
        }

        ChoiceRow {
            text: I18n.tr("New Tab Position", "setting name")
            settingKey: "newTabPosition"
            model: [I18n.tr("After Current", "new tab position"), I18n.tr("At the End", "new tab position")]
            values: ["next", "end"]
        }

        ChoiceRow {
            text: I18n.tr("Ctrl+Tab Order", "setting name")
            settingKey: "tabSwitch"
            model: [I18n.tr("Tab Bar", "ctrl+tab order"), I18n.tr("Last Used", "ctrl+tab order")]
            values: ["order", "recent"]
        }

        SwitchRow {
            text: I18n.tr("Folder Icons", "setting name")
            settingKey: "folderIcons"
            description: I18n.tr("Tabs and the window title show an icon for the home folder, downloads, projects and more", "setting description")
            keywords: I18n.tr("directory git xdg", "settings search keywords, space separated, add synonyms in your language")
        }

        SwitchRow {
            text: I18n.tr("Program Icons", "setting name")
            settingKey: "programIcons"
            description: I18n.tr("Show an icon for the running program instead: editors, SSH, system monitors, file managers, AI chatbots and full-screen programs", "setting description")
            keywords: I18n.tr("vim claude htop command", "settings search keywords, space separated, add synonyms in your language")
        }
    }

    SettingsCard {
        title: I18n.tr("Windows", "settings section")

        ChoiceRow {
            text: I18n.tr("New Windows Start In", "setting name")
            settingKey: "newWindowDirectory"
            keywords: I18n.tr("directory", "settings search keywords, space separated, add synonyms in your language")
            model: [I18n.tr("Current Folder", "start folder choice"), I18n.tr("Start Folder", "start folder choice")]
            values: ["active", "home"]
        }

        ChoiceRow {
            text: I18n.tr("Ask Before Closing", "setting name")
            settingKey: "confirmClose"
            description: I18n.tr("Tabs and windows", "setting description")
            keywords: I18n.tr("confirm quit", "settings search keywords, space separated, add synonyms in your language")
            model: [I18n.tr("If Running", "ask before closing choice, only while a command runs"), I18n.tr("Always", "ask before closing choice"), I18n.tr("Never", "ask before closing choice")]
            values: ["running", "always", "never"]
        }
    }

    SettingsCard {
        title: I18n.tr("Title Row", "settings section")

        ChoiceRow {
            text: I18n.tr("New Tab Button", "setting name")
            settingKey: "newTabButton"
            description: I18n.tr("Its side while there is no tab bar", "setting description")
            model: [I18n.tr("Left", "button position"), I18n.tr("Right", "button position"), I18n.tr("Off", "button position")]
            values: ["left", "right", "off"]
        }
    }
}
