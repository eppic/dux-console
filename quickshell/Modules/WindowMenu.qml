import QtQuick
import Quickshell
import qs.DCommon.Common
import qs.DCommon.Widgets
import qs.Services

// The three-dot menu.
ConsoleMenu {
    id: windowMenu

    required property var window // the MainWindow

    // Read when the menu opens; none of them notifies.
    property bool selection: false
    property bool output: false
    property string path: ""

    onAboutToShow: {
        selection = window.currentPane?.hasSelection() ?? false;
        output = window.currentPane?.hasLastOutput() ?? false;
        path = window.currentPane?.currentDirectory() ?? "";
    }
    onClosed: window.focusTerminal()

    DMenuItem {
        iconName: "add"
        text: I18n.tr("New Tab", "window menu item")
        shortcutText: window.hint("newTab")
        onClicked: {
            windowMenu.close();
            window.newTab();
        }
    }

    DMenuItem {
        iconName: "open_in_new"
        text: I18n.tr("New Window", "window menu item")
        shortcutText: window.hint("newWindow")
        onClicked: {
            windowMenu.close();
            window.newWindow();
        }
    }

    DMenuItem {
        iconName: "folder_open"
        text: I18n.tr("Open in File Manager", "window menu item, shows the tab's directory")
        shortcutText: window.hint("openFileManager")
        enabled: windowMenu.path !== ""
        onClicked: {
            windowMenu.close();
            window.currentPane?.openDirectory();
        }
    }

    DMenuItem {
        iconName: "link"
        text: I18n.tr("Copy Path", "window menu item, copies the directory the tab's shell is in")
        enabled: windowMenu.path !== ""
        onClicked: {
            windowMenu.close();
            Quickshell.clipboardText = windowMenu.path;
            window.currentPane?.showCopied();
        }
    }

    DMenuDivider {}

    DMenuItem {
        iconName: "content_copy"
        text: I18n.tr("Copy", "window menu item")
        shortcutText: window.hint("copy")
        enabled: windowMenu.selection
        onClicked: {
            windowMenu.close();
            window.currentPane?.copySelection();
        }
    }

    DMenuItem {
        iconName: "terminal"
        text: I18n.tr("Copy Last Output", "window menu item, copies what the last command printed")
        shortcutText: window.hint("copyOutput")
        enabled: windowMenu.output
        onClicked: {
            windowMenu.close();
            window.currentPane?.copyLastOutput();
        }
    }

    DMenuItem {
        iconName: "content_paste"
        text: I18n.tr("Paste", "window menu item")
        shortcutText: window.hint("paste")
        onClicked: {
            windowMenu.close();
            window.currentPane?.pasteClipboard();
        }
    }

    DMenuItem {
        iconName: AppSettings.allAction === "select" ? "select_all" : "copy_all"
        text: window.allActionLabel()
        shortcutText: window.hint("allAction")
        onClicked: {
            windowMenu.close();
            window.allAction();
        }
    }

    DMenuItem {
        iconName: "search"
        text: I18n.tr("Find…", "window menu item, opens the find bar")
        shortcutText: window.hint("find")
        enabled: !(window.currentPane?.altScreen ?? false)
        onClicked: {
            windowMenu.close();
            window.currentPane?.openFind();
        }
    }

    DMenuItem {
        iconName: "clear_all"
        text: I18n.tr("Clear", "window menu item, empties the screen and the history")
        shortcutText: window.hint("clearScreen")
        enabled: !(window.currentPane?.altScreen ?? false)
        onClicked: {
            windowMenu.close();
            window.currentPane?.clearScreen();
        }
    }

    DMenuDivider {}

    // The menu stays open for these, to press them more than once.
    DMenuItem {
        iconName: "zoom_in"
        text: I18n.tr("Zoom In", "window menu item")
        shortcutText: window.hint("zoomIn")
        onClicked: {
            window.zoomStep(1);
        }
    }

    DMenuItem {
        iconName: "zoom_out"
        text: I18n.tr("Zoom Out", "window menu item")
        shortcutText: window.hint("zoomOut")
        onClicked: {
            window.zoomStep(-1);
        }
    }

    DMenuItem {
        iconName: "restart_alt"
        text: I18n.tr("Reset Zoom", "window menu item")
        shortcutText: window.hint("zoomReset")
        onClicked: {
            window.zoomTo(100, false);
        }
    }

    DMenuDivider {}

    DMenuItem {
        iconName: "fullscreen"
        text: I18n.tr("Full Screen", "window menu item")
        shortcutText: window.hint("fullscreen")
        checked: window.fullscreen
        onClicked: {
            windowMenu.close();
            window.fullscreen = !window.fullscreen;
        }
    }

    DMenuItem {
        iconName: "settings"
        text: I18n.tr("Settings", "window menu item")
        shortcutText: window.hint("openSettings")
        onClicked: {
            windowMenu.close();
            window.openSettings();
        }
    }

    DMenuItem {
        iconName: "keyboard"
        text: I18n.tr("Keyboard Shortcuts", "window menu item")
        shortcutText: window.hint("openShortcuts")
        onClicked: {
            windowMenu.close();
            window.openSettings("shortcuts");
        }
    }

    DMenuItem {
        iconName: "close"
        text: I18n.tr("Close Window", "window menu item")
        shortcutText: window.hint("closeWindow")
        onClicked: {
            windowMenu.close();
            window.closeWindow();
        }
    }
}
