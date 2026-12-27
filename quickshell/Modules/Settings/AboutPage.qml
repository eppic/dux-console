import QtQuick
import Quickshell
import qs.DCommon.Common
import qs.DCommon.Settings
import qs.DCommon.Widgets
import qs.Services
import Starch.Console

SettingsPage {
    id: root

    signal resetAllRequested

    DHeroCard {
        brand: "Console"
        caption: `starch-console ${RemoteControl.version()}`
    }

    SettingsCard {
        title: I18n.tr("Settings", "settings section")

        SettingsRow {
            title: I18n.tr("Settings File", "about page row")
            subtitle: AppSettings.configPath
            keywords: "json config"

            DButton {
                anchors.verticalCenter: parent.verticalCenter
                text: I18n.tr("Open File", "button that opens settings.json")
                variant: "tonal"
                onClicked: AppSettings.openFile()
            }
        }

        SettingsRow {
            title: I18n.tr("Reset All Settings", "about page row")
            subtitle: I18n.tr("Keyboard shortcuts included", "setting description")
            keywords: I18n.tr("default", "settings search keywords, space separated, add synonyms in your language")

            DButton {
                anchors.verticalCenter: parent.verticalCenter
                text: I18n.tr("Reset All…", "button that asks before resetting every setting")
                variant: "tonal"
                danger: true
                onClicked: root.resetAllRequested()
            }
        }
    }

    SettingsCard {
        title: I18n.tr("Runtime", "about page section")

        SettingsRow {
            title: "dux-qt-runtime"
            trailingBadge: Quickshell.env("QTRUNTIME_VERSION") || Qt.application.version
        }
    }
}
