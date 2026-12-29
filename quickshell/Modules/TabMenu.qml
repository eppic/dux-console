import QtQuick
import Quickshell
import qs.DCommon.Common
import qs.DCommon.Widgets

// The menu of a tab in the tab bar.
ConsoleMenu {
    id: tabMenu

    required property var window // the MainWindow

    property int tabIndex: -1
    // Read when the menu opens; the directory does not notify.
    property string path: ""

    onClosed: window.focusTerminal()

    DMenuItem {
        iconName: "add"
        text: I18n.tr("New Tab", "tab menu item")
        shortcutText: window.hint("newTab")
        onClicked: {
            tabMenu.close();
            window.newTab();
        }
    }

    DMenuItem {
        iconName: "open_in_new"
        text: I18n.tr("New Window", "tab menu item")
        shortcutText: window.hint("newWindow")
        onClicked: {
            tabMenu.close();
            window.newWindow();
        }
    }

    DMenuItem {
        iconName: "edit"
        text: I18n.tr("Rename…", "tab menu item that names a tab by hand")
        onClicked: {
            const index = tabMenu.tabIndex;
            tabMenu.close();
            window.renameTab(index);
        }
    }

    DMenuItem {
        iconName: "content_copy"
        text: I18n.tr("Copy Path", "tab menu item, copies the directory the tab's shell is in")
        enabled: tabMenu.path !== ""
        onClicked: {
            const path = tabMenu.path;
            tabMenu.close();
            Quickshell.clipboardText = path;
            window.currentPane?.showCopied();
        }
    }

    DMenuDivider {}

    DMenuItem {
        iconName: "close"
        text: I18n.tr("Close", "tab menu item")
        shortcutText: window.hint("closeTab")
        onClicked: {
            const index = tabMenu.tabIndex;
            tabMenu.close();
            window.closeTab(index);
        }
    }

    DMenuItem {
        iconName: "tab_close"
        text: I18n.tr("Close Others", "tab menu item")
        enabled: window.tabCount > 1
        onClicked: {
            const index = tabMenu.tabIndex;
            tabMenu.close();
            window.closeOthers(index);
        }
    }

    DMenuItem {
        iconName: "tab_close_right"
        text: I18n.tr("Close to the Right", "tab menu item")
        enabled: tabMenu.tabIndex >= 0 && tabMenu.tabIndex < window.tabCount - 1
        onClicked: {
            const index = tabMenu.tabIndex;
            tabMenu.close();
            window.closeToTheRight(index);
        }
    }
}
