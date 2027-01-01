import QtQuick
import qs.DCommon.Common
import qs.DCommon.Settings

SettingsPage {
    SettingsCard {
        title: I18n.tr("Startup", "settings section")

        InputRow {
            title: I18n.tr("Command", "setting name")
            settingKey: "command"
            subtitle: I18n.tr("Runs in new tabs instead of your shell", "setting description")
            keywords: "shell bash fish zsh"
            placeholderText: I18n.tr("Your shell", "placeholder, used while the command setting is empty")
        }

        InputRow {
            title: I18n.tr("Start Folder", "setting name")
            settingKey: "workingDirectory"
            subtitle: I18n.tr("Full path, for the first tab and wherever Start Folder is chosen", "setting description")
            keywords: I18n.tr("directory path home", "settings search keywords, space separated, add synonyms in your language")
            placeholderText: I18n.tr("Home folder", "placeholder, used while the start folder setting is empty")
        }

        SwitchRow {
            text: I18n.tr("Shell Integration", "setting name")
            settingKey: "shellIntegration"
            description: I18n.tr("Lets bash and zsh mark their commands, to jump between them and copy the last output. For new tabs", "setting description")
            keywords: I18n.tr("prompt command output jump", "settings search keywords, space separated, add synonyms in your language")
        }
    }

    SettingsCard {
        title: I18n.tr("History", "settings section")

        InputRow {
            title: I18n.tr("History Lines", "setting name")
            settingKey: "scrollbackLines"
            subtitle: I18n.tr("Lines kept per tab, up to 1000000", "setting description")
            keywords: I18n.tr("scrollback buffer", "settings search keywords, space separated, add synonyms in your language")
            numeric: true
            maximum: 1000000
        }

        InputRow {
            title: I18n.tr("History Memory", "setting name")
            settingKey: "scrollbackMemory"
            subtitle: I18n.tr("Per tab, 0 for no limit. The limit reached first counts", "setting description")
            keywords: I18n.tr("scrollback buffer ram", "settings search keywords, space separated, add synonyms in your language")
            numeric: true
            maximum: 1000000
            unit: "MB"
        }
    }

    SettingsCard {
        title: I18n.tr("Finished Commands", "settings section")

        SwitchRow {
            text: I18n.tr("Notify When Finished", "setting name")
            settingKey: "commandNotify"
            description: I18n.tr("When a long command ends in a tab you are not looking at. bash and zsh need Shell Integration", "setting description")
            keywords: I18n.tr("notification command done build long running", "settings search keywords, space separated, add synonyms in your language")
        }

        InputRow {
            title: I18n.tr("Notify After", "setting name")
            settingKey: "commandNotifyAfter"
            subtitle: I18n.tr("How long a command has to run at least", "setting description")
            keywords: I18n.tr("notification finished command duration time", "settings search keywords, space separated, add synonyms in your language")
            numeric: true
            minimum: 1
            maximum: 86400
            unit: I18n.tr("seconds", "unit after a number field")
        }
    }

    SettingsCard {
        title: I18n.tr("Programs", "settings section")

        ListRow {
            text: I18n.tr("Bell", "setting name")
            settingKey: "bell"
            description: I18n.tr("When a program asks for attention", "setting description")
            keywords: I18n.tr("sound alert urgent", "settings search keywords, space separated, add synonyms in your language")
            options: [I18n.tr("Mark the tab", "bell choice"), I18n.tr("Play a sound", "bell choice"), I18n.tr("Mark and sound", "bell choice"), I18n.tr("Nothing", "bell choice")]
            optionValues: ["visual", "sound", "both", "off"]
        }

        SwitchRow {
            text: I18n.tr("Program Notifications", "setting name")
            settingKey: "programNotify"
            description: I18n.tr("Messages that programs send, also over SSH, and when one waits for you, is done or failed, from a tab you are not looking at", "setting description")
            keywords: I18n.tr("notification message desktop osc", "settings search keywords, space separated, add synonyms in your language")
        }

        SwitchRow {
            text: I18n.tr("Progress Bar", "setting name")
            settingKey: "progressBar"
            description: I18n.tr("When a program reports its progress: at the top of the terminal, or in the tab while you look at another one", "setting description")
            keywords: I18n.tr("percent loading busy osc", "settings search keywords, space separated, add synonyms in your language")
        }

        SwitchRow {
            text: I18n.tr("Password Notifications", "setting name")
            settingKey: "passwordNotify"
            description: I18n.tr("When a program asks for a password in a tab you are not looking at. When off, only Bell applies", "setting description")
            keywords: I18n.tr("notification prompt sudo secret", "settings search keywords, space separated, add synonyms in your language")
        }

        SwitchRow {
            text: I18n.tr("Ask Before Risky Paste", "setting name")
            settingKey: "pasteProtection"
            description: I18n.tr("When pasted or dropped text could run commands at once, such as several lines in a simple program", "setting description")
            keywords: I18n.tr("clipboard insert protection warning confirm multiline", "settings search keywords, space separated, add synonyms in your language")
        }

        SwitchRow {
            text: I18n.tr("Draw Box Characters", "setting name")
            settingKey: "drawBoxCharacters"
            description: I18n.tr("Lines, blocks and dot patterns of programs join without gaps. When off, they come from the font", "setting description")
            keywords: I18n.tr("border frame table braille graph glyph", "settings search keywords, space separated, add synonyms in your language")
        }

        InputRow {
            title: I18n.tr("Image Memory", "setting name")
            settingKey: "imageMemory"
            subtitle: I18n.tr("For images that programs show, per tab. 0 for no images", "setting description")
            keywords: I18n.tr("picture photo graphics kitty preview ram", "settings search keywords, space separated, add synonyms in your language")
            numeric: true
            maximum: 4000
            unit: "MB"
        }

        ChoiceRow {
            text: I18n.tr("Keep Tab Open", "setting name")
            settingKey: "keepTabOpen"
            description: I18n.tr("After its program ended", "setting description")
            keywords: I18n.tr("exit close failed", "settings search keywords, space separated, add synonyms in your language")
            model: [I18n.tr("On Error", "keep tab open choice"), I18n.tr("Always", "keep tab open choice"), I18n.tr("Never", "keep tab open choice")]
            values: ["error", "always", "never"]
        }
    }
}
