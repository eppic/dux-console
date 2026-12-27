pragma ComponentBehavior: Bound

import QtQuick
import Quickshell
import qs.DCommon.Common
import qs.DCommon.Settings
import qs.DCommon.Widgets
import qs.Modules.Settings
import qs.Services
import "../DCommon/Common/WindowFit.js" as WindowFit

// The settings in a window of their own, so changes show in the terminal beside it: categories and
// a search at the left, the page at the right. Everything is saved to settings.json at once.
FloatingWindow {
    id: settingsWindow

    signal closeRequested

    property string page: "appearance"

    readonly property var pages: [
        {
            "id": "appearance",
            "component": appearancePage,
            "icon": "palette",
            "accent": "purple",
            "title": I18n.tr("Appearance", "settings category"),
            "hint": I18n.tr("Theme, font and motion", "settings category description")
        },
        {
            "id": "terminal",
            "component": terminalPage,
            "icon": "terminal",
            "accent": "green",
            "title": I18n.tr("Terminal", "settings category"),
            "hint": I18n.tr("Command, history and bell", "settings category description")
        },
        {
            "id": "tabs",
            "component": tabsPage,
            "icon": "tab",
            "accent": "blue",
            "title": I18n.tr("Tabs & Windows", "settings category"),
            "hint": I18n.tr("Tab bar, new tabs and closing", "settings category description")
        },
        {
            "id": "mouse",
            "component": mousePage,
            "icon": "mouse",
            "accent": "teal",
            "title": I18n.tr("Mouse & Clipboard", "settings category"),
            "hint": I18n.tr("Links, copying and zoom", "settings category description")
        },
        {
            "id": "shortcuts",
            "component": shortcutsPage,
            "icon": "keyboard",
            "accent": "red",
            "title": I18n.tr("Keyboard Shortcuts", "settings category"),
            "hint": I18n.tr("Every shortcut, searchable", "settings category description")
        },
        {
            "id": "about",
            "component": aboutPage,
            "icon": "info",
            "accent": "blue",
            "title": I18n.tr("About", "settings category"),
            "hint": I18n.tr("Version, file and reset", "settings category description")
        }
    ]

    function show(id) {
        if (id)
            page = id;
        content.Window.window?.requestActivate();
    }

    title: I18n.tr("Console Settings", "settings window title")
    implicitWidth: WindowFit.width(settingsWindow, 1000)
    implicitHeight: WindowFit.height(settingsWindow, 740)
    minimumSize: Qt.size(720, 400)
    color: Style.withAlpha(Style.hostSurface, DmsColors.windowOpacity)
    surfaceFormat.opaque: false
    onClosed: settingsWindow.closeRequested()

    Shortcut {
        enabled: !resetDialog.opened && !keyDialog.opened
        sequences: AppSettings.keybinds.openSettings ?? []
        onActivated: settingsWindow.closeRequested()
    }

    Component {
        id: appearancePage
        AppearancePage {}
    }
    Component {
        id: terminalPage
        TerminalPage {}
    }
    Component {
        id: tabsPage
        TabsPage {}
    }
    Component {
        id: mousePage
        MousePage {}
    }
    Component {
        id: shortcutsPage
        ShortcutsPage {
            id: shortcuts

            onRecordRequested: (action, index) => keyDialog.show(action, index)

            Connections {
                target: keyDialog

                function onFinished() {
                    const count = Shortcuts.keysOf(keyDialog.action).length;
                    shortcuts.focusKey(keyDialog.action, keyDialog.index < 0 ? count - 1 : Math.min(keyDialog.index, count - 1));
                }
            }
        }
    }
    Component {
        id: aboutPage
        AboutPage {
            onResetAllRequested: {
                resetDialog.opened = true;
                resetDialog.forceActiveFocus();
            }
        }
    }

    FocusScope {
        id: content

        anchors.fill: parent
        focus: true
        Keys.onEscapePressed: settingsWindow.closeRequested()
        Component.onCompleted: sidebar.focusSearch()

        DWindowDragArea {
            anchors.left: parent.left
            anchors.right: parent.right
            height: header.height
            controls: buttons.compositorDecorated ? null : windowControls
        }

        SettingsSidebar {
            id: sidebar

            anchors.left: parent.left
            anchors.top: parent.top
            anchors.bottom: parent.bottom
            width: implicitWidth
            groups: [settingsWindow.pages.slice(0, -1), settingsWindow.pages.slice(-1)]
            currentPage: settingsWindow.page
            results: stack.results
            onPageRequested: id => settingsWindow.page = id
            onResultRequested: (result, keyboard) => {
                settingsWindow.page = result.page;
                stack.showResult(result, keyboard);
            }
        }

        Item {
            id: header

            anchors.left: sidebar.right
            anchors.right: parent.right
            anchors.top: parent.top
            height: Style.fieldHeightLarge + Style.spacingS * 2

            StyledText {
                anchors.left: parent.left
                anchors.leftMargin: Style.spacingL
                anchors.right: buttons.left
                anchors.verticalCenter: parent.verticalCenter
                text: settingsWindow.pages.find(entry => entry.id === settingsWindow.page)?.title ?? ""
                color: Style.surfaceText
                font.pixelSize: Style.fontSizeXXLarge
                elide: Text.ElideRight
            }

            DWindowHeader {
                id: buttons

                anchors.right: parent.right
                anchors.top: parent.top
                height: parent.height
                buttonsOnly: true
                controls: windowControls
                onCloseRequested: settingsWindow.closeRequested()
            }
        }

        // Nothing can be changed while the file has a mistake: saving could lose what is in it.
        Rectangle {
            id: errorBar

            readonly property bool broken: AppSettings.fileError !== ""

            anchors.left: header.left
            anchors.right: header.right
            anchors.top: header.bottom
            anchors.leftMargin: Style.spacingL
            anchors.rightMargin: Style.spacingL
            visible: broken || AppSettings.writeError !== ""
            height: visible ? Math.max(errorText.implicitHeight, openButton.implicitHeight) + Style.spacingM * 2 : 0
            radius: Style.cornerRadiusM
            color: Style.errorContainer

            StyledText {
                id: errorText

                anchors.left: parent.left
                anchors.right: openButton.left
                anchors.verticalCenter: parent.verticalCenter
                anchors.leftMargin: Style.spacingL
                anchors.rightMargin: Style.spacingM
                text: errorBar.broken ? I18n.tr("settings.json has a mistake, so nothing can be changed here: %1", "settings window error").arg(AppSettings.fileError) : I18n.tr("The change could not be saved: %1", "settings window error").arg(AppSettings.writeError)
                color: Style.onErrorContainer
                wrapMode: Text.Wrap
            }

            DButton {
                id: openButton

                anchors.right: parent.right
                anchors.rightMargin: Style.spacingM
                anchors.verticalCenter: parent.verticalCenter
                variant: "text"
                textColor: Style.onErrorContainer
                focusRingColor: Style.onErrorContainer
                text: I18n.tr("Open File", "button that opens settings.json")
                onClicked: AppSettings.openFile()
            }
        }

        SettingsPageStack {
            id: stack

            anchors.left: header.left
            anchors.right: header.right
            anchors.top: errorBar.bottom
            anchors.bottom: parent.bottom
            anchors.leftMargin: Style.spacingL
            anchors.rightMargin: Style.spacingL
            anchors.topMargin: errorBar.visible ? Style.spacingM : Style.spacingXS
            enabled: !errorBar.broken
            pages: settingsWindow.pages
            currentPage: settingsWindow.page
            query: sidebar.query
        }

        KeyDialog {
            id: keyDialog

            anchors.fill: parent
            z: 2000
        }

        DDialog {
            id: resetDialog

            anchors.fill: parent
            z: 2000
            embedded: false
            opened: false
            title: I18n.tr("Reset All Settings?", "dialog title")
            supportingText: I18n.tr("Every setting and shortcut in settings.json goes back to its default.", "dialog message")
            // Enter acts on the focused button.
            acceptEnabled: false
            onRejected: opened = false
            onOpenedChanged: {
                if (opened)
                    Qt.callLater(() => cancelButton.forceActiveFocus(Qt.TabFocusReason));
                else
                    sidebar.focusSearch();
            }

            actions: [
                DButton {
                    id: cancelButton

                    text: I18n.tr("Cancel", "dialog button to cancel")
                    variant: "text"
                    onClicked: resetDialog.opened = false
                },
                DButton {
                    text: I18n.tr("Reset All", "button that resets every setting")
                    variant: "tonal"
                    danger: true
                    onClicked: {
                        AppSettings.resetAll();
                        resetDialog.opened = false;
                    }
                }
            ]
        }
    }

    WindowBlur {
        targetWindow: settingsWindow
        blurWidth: settingsWindow.width
        blurHeight: settingsWindow.height
    }

    // After the content, so the resize edges win over the header.
    FloatingWindowControls {
        id: windowControls

        targetWindow: settingsWindow
    }
}
