import QtQuick
import Quickshell
import qs.DCommon.Common
import qs.DCommon.Widgets
import qs.Services

// The menu of a right click in the terminal.
ConsoleMenu {
    id: terminalMenu

    required property var window // the MainWindow

    // Read when the menu opens; neither notifies.
    property bool selection: false
    property bool output: false
    // The link the menu was opened on, empty if none.
    property string link: ""
    property bool linkOpenable: false

    onAboutToShow: {
        selection = window.currentPane?.hasSelection() ?? false;
        output = window.currentPane?.hasLastOutput() ?? false;
    }
    onClosed: window.focusTerminal()

    DMenuItem {
        iconName: "open_in_new"
        text: I18n.tr("Open Link", "terminal menu item, opens the link that was right-clicked")
        visible: terminalMenu.link !== ""
        enabled: terminalMenu.linkOpenable
        onClicked: {
            const link = terminalMenu.link;
            terminalMenu.close();
            window.currentPane?.openLink(link);
        }
    }

    DMenuItem {
        iconName: "link"
        text: I18n.tr("Copy Link", "terminal menu item, copies the address of the link that was right-clicked")
        visible: terminalMenu.link !== ""
        onClicked: {
            const link = terminalMenu.link;
            terminalMenu.close();
            Quickshell.clipboardText = link;
            window.currentPane?.showCopied();
        }
    }

    DMenuDivider {
        visible: terminalMenu.link !== ""
    }

    DMenuItem {
        iconName: "content_copy"
        text: I18n.tr("Copy", "terminal menu item")
        shortcutText: window.hint("copy")
        enabled: terminalMenu.selection
        onClicked: {
            terminalMenu.close();
            window.currentPane?.copySelection();
        }
    }

    DMenuItem {
        iconName: "terminal"
        text: I18n.tr("Copy Last Output", "terminal menu item, copies what the last command printed")
        shortcutText: window.hint("copyOutput")
        enabled: terminalMenu.output
        onClicked: {
            terminalMenu.close();
            window.currentPane?.copyLastOutput();
        }
    }

    DMenuItem {
        iconName: "content_paste"
        text: I18n.tr("Paste", "terminal menu item")
        shortcutText: window.hint("paste")
        onClicked: {
            terminalMenu.close();
            window.currentPane?.pasteClipboard();
        }
    }

    DMenuItem {
        iconName: AppSettings.allAction === "select" ? "select_all" : "copy_all"
        text: window.allActionLabel()
        shortcutText: window.hint("allAction")
        onClicked: {
            terminalMenu.close();
            window.allAction();
        }
    }

    DMenuItem {
        iconName: "search"
        text: I18n.tr("Find…", "terminal menu item, opens the find bar")
        shortcutText: window.hint("find")
        enabled: !(window.currentPane?.altScreen ?? false)
        onClicked: {
            terminalMenu.close();
            window.currentPane?.openFind();
        }
    }

    DMenuDivider {}

    DMenuItem {
        iconName: "clear_all"
        text: I18n.tr("Clear", "terminal menu item, empties the screen and the history")
        shortcutText: window.hint("clearScreen")
        enabled: !(window.currentPane?.altScreen ?? false)
        onClicked: {
            terminalMenu.close();
            window.currentPane?.clearScreen();
        }
    }

    DMenuItem {
        iconName: "add"
        text: I18n.tr("New Tab", "terminal menu item")
        shortcutText: window.hint("newTab")
        onClicked: {
            terminalMenu.close();
            window.newTab();
        }
    }
}
