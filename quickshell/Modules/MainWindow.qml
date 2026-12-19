pragma ComponentBehavior: Bound

import QtQuick
import QtQml
import Quickshell
import qs.DCommon.Common
import qs.DCommon.Widgets
import qs.Services

FloatingWindow {
    id: window

    property int nextTabId: 1
    property int currentIndex: 0

    readonly property bool showTabs: AppSettings.tabBar === "always" || (AppSettings.tabBar === "multiple" && tabs.count > 1)
    // Repeater.itemAt() does not notify when a delegate appears, so this is kept by hand.
    property Item currentPane: null
    // ListModel.get() bindings do not notice setProperty(), so the title is refreshed by hand.
    property string currentTitle: ""

    function refreshPane() {
        currentPane = panes.itemAt(currentIndex);
    }

    function refreshTitle() {
        currentTitle = tabTitle(currentIndex);
    }

    // A name given by hand wins over the shell's title.
    function tabTitle(index) {
        const tab = tabs.get(index);
        if (!tab)
            return "";
        return tab.customTitle !== "" ? tab.customTitle : tab.title;
    }

    // First configured key of an action, shown at the right of a menu row.
    function hint(action) {
        return AppSettings.keybinds[action]?.[0] ?? "";
    }

    // A menu that closes hands the keyboard back, except to a dialog it just opened.
    // settings.json "allAction": mark everything, copy everything, or both (the default).
    function allAction() {
        if (AppSettings.allAction !== "copy")
            currentPane?.selectAll();
        if (AppSettings.allAction !== "select")
            currentPane?.copyAll();
    }

    function allActionLabel() {
        switch (AppSettings.allAction) {
        case "select":
            return I18n.tr("Select All", "terminal menu item");
        case "copy":
            return I18n.tr("Copy All", "terminal menu item, copies the whole history");
        default:
            return I18n.tr("Select and Copy All", "terminal menu item, marks and copies the whole history");
        }
    }

    function focusTerminal() {
        Qt.callLater(() => {
            if (!renameDialog.opened)
                currentPane?.restoreFocus();
        });
    }

    function addTab(cwd) {
        tabs.append({
            "tabId": nextTabId++,
            "title": "",
            "customTitle": "",
            "waited": false,
            "cwd": cwd
        });
        selectTab(tabs.count - 1);
    }

    // A new tab starts where the active one is, unless configured otherwise.
    function newTab() {
        const cwd = AppSettings.newTabDirectory === "active" ? (currentPane?.currentDirectory() ?? "") : "";
        addTab(cwd);
    }

    function indexOfTab(id) {
        for (let i = 0; i < tabs.count; i++) {
            if (tabs.get(i).tabId === id)
                return i;
        }
        return -1;
    }

    function selectTab(index) {
        if (tabs.count === 0)
            return;
        currentIndex = Math.max(0, Math.min(tabs.count - 1, index));
        refreshPane();
        refreshTitle();
        focusTerminal();
    }

    function stepTab(delta) {
        selectTab((currentIndex + delta + tabs.count) % tabs.count);
    }

    function closeTab(index) {
        if (index < 0 || index >= tabs.count)
            return;
        tabs.remove(index);
        if (tabs.count === 0) {
            Qt.quit();
            return;
        }
        selectTab(index < currentIndex ? currentIndex - 1 : Math.min(currentIndex, tabs.count - 1));
    }

    // Closes every tab but the one at `keep`.
    function closeOthers(keep) {
        const id = tabs.get(keep)?.tabId;
        for (let i = tabs.count - 1; i >= 0; i--) {
            if (tabs.get(i).tabId !== id)
                tabs.remove(i);
        }
        selectTab(0);
    }

    function closeToTheRight(index) {
        const id = tabs.get(currentIndex).tabId;
        for (let i = tabs.count - 1; i > index; i--)
            tabs.remove(i);
        const kept = indexOfTab(id);
        selectTab(kept >= 0 ? kept : index);
    }

    function renameTab(index) {
        const tab = tabs.get(index);
        if (!tab)
            return;
        const id = tab.tabId;
        renameDialog.show(tab.customTitle, tab.title, name => {
            const i = indexOfTab(id);
            if (i < 0)
                return;
            tabs.setProperty(i, "customTitle", name);
            refreshTitle();
        });
    }

    function moveTab(from, to) {
        const id = tabs.get(currentIndex).tabId;
        tabs.move(from, to, 1);
        selectTab(indexOfTab(id));
    }

    title: currentTitle !== "" ? currentTitle : "Console"
    implicitWidth: 804
    implicitHeight: 520
    minimumSize: Qt.size(320, 200)
    color: DmsColors.terminalBackground

    onClosed: Qt.quit()
    Component.onCompleted: addTab("")

    ListModel {
        id: tabs
    }

    FloatingWindowControls {
        id: windowControls
        targetWindow: window
    }

    // ---- window chrome ----------------------------------------------------

    // Tabs share the title row with the window buttons, like Dux Editor and Dux Files.
    Item {
        id: tabBand

        readonly property real trailingReserve: tabButtons.ownButtons ? tabButtons.rowReserve : Style.spacingM

        anchors.top: parent.top
        anchors.left: parent.left
        anchors.right: parent.right
        height: Math.max(tabRow.height, Style.windowChromeHeight)
        visible: window.showTabs

        Rectangle {
            anchors.fill: parent
            color: DmsColors.tabBand
        }

        DWindowDragArea {
            anchors.fill: parent
            controls: tabButtons.compositorDecorated ? null : windowControls
        }

        DTabStrip {
            id: tabRow

            anchors.left: parent.left
            anchors.leftMargin: Style.spacingS
            anchors.right: parent.right
            anchors.rightMargin: tabBand.trailingReserve
            anchors.bottom: parent.bottom
            height: implicitHeight

            model: tabs
            currentIndex: window.currentIndex
            tabInfo: (index, model) => ({
                        // Stay blank until the shell sets a title, so "Terminal" does not flash up on every new tab.
                        "title": model.customTitle !== "" ? model.customTitle : model.title !== "" ? model.title : (model.waited ? I18n.tr("Terminal", "tab title before the shell sets one") : ""),
                        "icon": "terminal"
                    })
            onActivated: index => window.selectTab(index)
            onCloseRequested: index => window.closeTab(index)
            onAddRequested: window.newTab()
            onMoveRequested: (from, to) => window.moveTab(from, to)
            onContextMenuRequested: (index, item, at) => {
                const point = item.mapToItem(window.contentItem, at.x, at.y);
                tabMenu.tabIndex = index;
                tabMenu.path = panes.itemAt(index)?.currentDirectory() ?? "";
                tabMenu.openAt(point.x, point.y);
            }
        }

        DWindowHeader {
            id: tabButtons

            readonly property bool ownButtons: visible && !compositorDecorated

            anchors.top: parent.top
            anchors.right: parent.right
            height: parent.height
            buttonsOnly: true
            buttonsDivider: true
            controls: windowControls
            onCloseRequested: Qt.quit()
        }
    }

    // Without tabs the title sits centered, as in the other Dux apps.
    DWindowHeader {
        id: plainHeader

        anchors.top: parent.top
        anchors.left: parent.left
        anchors.right: parent.right
        visible: !window.showTabs
        controls: windowControls
        title: window.title
        onCloseRequested: Qt.quit()
    }

    // ---- terminals --------------------------------------------------------

    Item {
        id: terminals

        anchors.top: window.showTabs ? tabBand.bottom : plainHeader.bottom
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: parent.bottom

        Repeater {
            id: panes

            model: tabs
            onItemAdded: window.refreshPane()
            onItemRemoved: window.refreshPane()

            TerminalPane {
                required property int index

                anchors.fill: parent
                visible: index === window.currentIndex
                // The current terminal owns the keyboard from the first frame on.
                focus: index === window.currentIndex

                // A shell that never sets a title gets the placeholder after a short wait.
                Timer {
                    interval: 1500
                    running: true
                    onTriggered: {
                        const i = window.indexOfTab(tabId);
                        if (i >= 0)
                            tabs.setProperty(i, "waited", true);
                    }
                }

                onTitleChanged: {
                    const i = window.indexOfTab(tabId);
                    if (i >= 0)
                        tabs.setProperty(i, "title", title);
                    window.refreshTitle();
                }
                onExited: window.closeTab(window.indexOfTab(tabId))
                onContextMenuRequested: (x, y) => {
                    const point = mapToItem(window.contentItem, x, y);
                    terminalMenu.openAt(point.x, point.y);
                }
            }
        }
    }

    // ---- menus ------------------------------------------------------------

    DMenu {
        id: tabMenu

        property int tabIndex: -1
        // Read when the menu opens; the directory does not notify.
        property string path: ""

        parent: window.contentItem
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
            enabled: tabs.count > 1
            onClicked: {
                const index = tabMenu.tabIndex;
                tabMenu.close();
                window.closeOthers(index);
            }
        }

        DMenuItem {
            iconName: "tab_close_right"
            text: I18n.tr("Close to the Right", "tab menu item")
            enabled: tabMenu.tabIndex >= 0 && tabMenu.tabIndex < tabs.count - 1
            onClicked: {
                const index = tabMenu.tabIndex;
                tabMenu.close();
                window.closeToTheRight(index);
            }
        }
    }

    DMenu {
        id: terminalMenu

        // Read when the menu opens; the selection does not notify.
        property bool selection: false

        parent: window.contentItem
        onAboutToShow: selection = window.currentPane?.hasSelection() ?? false
        onClosed: window.focusTerminal()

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

    RenameTabDialog {
        id: renameDialog

        anchors.fill: parent
        z: 2000
        onFinished: window.focusTerminal()
    }

    // ---- shortcuts (from settings.json "keybinds") ---------------------------

    Shortcut {
        sequences: AppSettings.keybinds.newTab ?? []
        onActivated: window.newTab()
    }

    Shortcut {
        sequences: AppSettings.keybinds.closeTab ?? []
        onActivated: window.closeTab(window.currentIndex)
    }

    Shortcut {
        sequences: AppSettings.keybinds.nextTab ?? []
        onActivated: window.stepTab(1)
    }

    Shortcut {
        sequences: AppSettings.keybinds.previousTab ?? []
        onActivated: window.stepTab(-1)
    }

    Shortcut {
        sequences: AppSettings.keybinds.copy ?? []
        onActivated: window.currentPane?.copySelection()
    }

    Shortcut {
        sequences: AppSettings.keybinds.paste ?? []
        onActivated: window.currentPane?.pasteClipboard()
    }

    Shortcut {
        sequences: AppSettings.keybinds.allAction ?? []
        onActivated: window.allAction()
    }

    Shortcut {
        sequences: AppSettings.keybinds.clearScreen ?? []
        onActivated: window.currentPane?.clearScreen()
    }

    Shortcut {
        sequences: AppSettings.keybinds.find ?? []
        onActivated: window.currentPane?.openFind()
    }

    Shortcut {
        sequences: AppSettings.keybinds.findNext ?? []
        onActivated: window.currentPane?.stepFind(true)
    }

    Shortcut {
        sequences: AppSettings.keybinds.findPrevious ?? []
        onActivated: window.currentPane?.stepFind(false)
    }

    Instantiator {
        model: 9

        delegate: Shortcut {
            required property int index

            sequences: AppSettings.keybinds["gotoTab" + (index + 1)] ?? []
            onActivated: window.selectTab(index)
        }
    }
}
