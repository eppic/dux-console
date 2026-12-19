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
    readonly property var currentPane: panes.itemAt(currentIndex)
    // ListModel.get() bindings do not notice setProperty(), so the title is refreshed by hand.
    property string currentTitle: ""

    function refreshTitle() {
        currentTitle = tabs.get(currentIndex)?.title ?? "";
    }

    function addTab(cwd) {
        tabs.append({
            "tabId": nextTabId++,
            "title": "",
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
        refreshTitle();
        Qt.callLater(() => currentPane?.forceActiveFocus());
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
                        "title": model.title !== "" ? model.title : (model.waited ? "Terminal" : ""),
                        "icon": "terminal"
                    })
            onActivated: index => window.selectTab(index)
            onCloseRequested: index => window.closeTab(index)
            onAddRequested: window.newTab()
            onMoveRequested: (from, to) => window.moveTab(from, to)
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
            }
        }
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

    Instantiator {
        model: 9

        delegate: Shortcut {
            required property int index

            sequences: AppSettings.keybinds["gotoTab" + (index + 1)] ?? []
            onActivated: window.selectTab(index)
        }
    }
}
