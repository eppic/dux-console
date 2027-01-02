pragma ComponentBehavior: Bound

import QtQuick
import QtQml
import Quickshell
import qs.DCommon.Common
import qs.DCommon.Widgets
import qs.Services
import Dux.Console

FloatingWindow {
    id: window

    property int nextTabId: 1
    property int currentIndex: 0
    readonly property int tabCount: tabs.count

    readonly property bool showTabs: AppSettings.tabBar === "always" || (AppSettings.tabBar === "multiple" && tabs.count > 1)
    // Repeater.itemAt() does not notify when a delegate appears, so this is kept by hand.
    property Item currentPane: null
    // Zoom shared by the tabs when settings.json "zoomScope" is window or all, in percent of
    // fontSize. Zooming never writes the settings.
    property real zoom: 100
    // Where Ctrl+plus and Ctrl+minus go, like a browser's zoom levels.
    readonly property var zoomLevels: [30, 50, 67, 80, 90, 100, 110, 125, 150, 175, 200, 250, 300, 400]
    // ListModel.get() bindings do not notice setProperty(), so the title is refreshed by hand.
    property string currentTitle: ""
    property string currentPlace: ""
    property string currentProgram: ""
    readonly property bool focused: tabBand.Window.active
    // The tab in front rang while the window had no focus. Kept by hand like the title.
    property bool currentBell: false
    // Tabs the open close question is about.
    property var closePendingIds: []
    property int pastePendingId: -1
    // Tab ids, the most recently used first, for settings.json "tabSwitch": "recent".
    property var recentTabs: []
    // While Ctrl stays down after Ctrl+Tab: the tabs stepped through and where in them.
    property var tabCycle: null

    function refreshPane() {
        currentPane = panes.itemAt(currentIndex);
    }

    function refreshTitle() {
        currentTitle = tabTitle(currentIndex);
        currentPlace = tabs.get(currentIndex)?.place ?? "";
        currentProgram = tabs.get(currentIndex)?.program ?? "";
    }

    function refreshBell() {
        currentBell = tabs.get(currentIndex)?.bell ?? false;
    }

    onFocusedChanged: {
        if (!focused || tabs.count === 0)
            return;
        tabs.setProperty(currentIndex, "bell", false);
        refreshBell();
        Notifier.close(tabs.get(currentIndex).tabId);
    }

    // A name given by hand wins over the shell's title, which wins over the shell's folder.
    function tabTitle(index) {
        const tab = tabs.get(index);
        if (!tab)
            return "";
        return tab.customTitle || tab.title || tab.directory;
    }

    // First configured key of an action, shown at the right of a menu row.
    function hint(action) {
        return AppSettings.keybinds[action]?.[0] ?? "";
    }

    readonly property string newTabTooltip: {
        const label = I18n.tr("New Tab", "tooltip on the button opening a new tab");
        return hint("newTab") !== "" ? `${label} (${hint("newTab")})` : label;
    }

    // A menu that closes hands the keyboard back, except to a dialog it just opened.
    // settings.json "allAction": mark everything, and copy it, too (the default).
    function allAction() {
        currentPane?.selectAll();
        if (AppSettings.allAction !== "select")
            currentPane?.copyAll();
    }

    function allActionLabel() {
        if (AppSettings.allAction === "select")
            return I18n.tr("Select All", "terminal menu item");
        return I18n.tr("Select and Copy All", "terminal menu item, marks and copies the whole history");
    }

    function focusTerminal() {
        Qt.callLater(() => {
            if (!renameDialog.opened && !closeDialog.opened && !pasteDialog.opened)
                currentPane?.restoreFocus();
        });
    }

    // command: program and arguments to run instead of the shell. Returns the new tab's id.
    function addTab(cwd, command, title) {
        const id = nextTabId++;
        // settings.json "newTabPosition": next to the active tab (the default) or at the end.
        const at = AppSettings.newTabPosition === "next" && tabs.count > 0 ? currentIndex + 1 : tabs.count;
        tabs.insert(at, {
            "tabId": id,
            "title": "",
            "customTitle": title ?? "",
            "waited": false,
            "bell": false,
            "progressState": "",
            "progress": -1,
            "working": false,
            "workProgress": -1,
            "directory": "",
            "place": "",
            "program": "",
            "cwd": cwd,
            "argsJson": command?.length > 0 ? JSON.stringify(command) : ""
        });
        selectTab(at);
        return id;
    }

    // A new tab starts where the active one is, unless configured otherwise.
    function newTab(cwd, command, title) {
        if (!cwd && AppSettings.newTabDirectory === "active")
            cwd = currentPane?.currentDirectory() ?? "";
        return addTab(cwd ?? "", command, title);
    }

    // A new window starts where the active tab is, unless configured otherwise. It is a process of
    // its own: it stays when this one closes.
    function newWindow() {
        RemoteControl.openWindow(AppSettings.newWindowDirectory === "active" ? currentPane?.currentDirectory() ?? "" : "");
    }

    // ---- remote control (dconsole --new-tab / ctl) -------------------

    function tabInfo(index) {
        const tab = tabs.get(index);
        const pane = panes.itemAt(index);
        return {
            "id": tab.tabId,
            "title": tabTitle(index),
            "cwd": pane?.currentDirectory() ?? "",
            "running": pane?.runningCommands() ?? [],
            "active": index === currentIndex
        };
    }

    // Answers a request from another process; the answer goes back as JSON.
    function handleRemote(request) {
        const fail = error => ({
                "ok": false,
                "error": error
            });
        const index = request.tab !== undefined ? indexOfTab(request.tab) : -1;
        switch (request.action) {
        case "new-tab":
            {
                const id = newTab(request.cwd ?? "", request.command ?? [], request.title ?? "");
                RemoteControl.activateWindow(request.token ?? "");
                return {
                    "ok": true,
                    "tab": id
                };
            }
        case "list-tabs":
            {
                const list = [];
                for (let i = 0; i < tabs.count; i++)
                    list.push(tabInfo(i));
                return {
                    "ok": true,
                    "tabs": list
                };
            }
        case "focus-tab":
            if (index < 0)
                return fail("no tab " + request.tab);
            selectTab(index);
            RemoteControl.activateWindow(request.token ?? "");
            return {
                "ok": true
            };
        case "close-tab":
            {
                if (index < 0)
                    return fail("no tab " + request.tab);
                const id = request.tab;
                if (request.force) {
                    removeTab(index);
                    return {
                        "ok": true,
                        "closed": true
                    };
                }
                if (closeDialog.opened)
                    return fail("a close question is already open");
                let closed = false;
                confirmClose(tabs.count === 1 ? "window" : "tab", [id], () => {
                    closed = true;
                    removeTab(indexOfTab(id));
                });
                // Not closed yet: the window asks first, so it comes forward.
                if (!closed)
                    RemoteControl.activateWindow(request.token ?? "");
                return {
                    "ok": true,
                    "closed": closed
                };
            }
        case "zoom":
            // Another window zoomed with zoomScope "all".
            if (AppSettings.zoomScope === "all")
                zoomTo(Number(request.percent ?? 100), true);
            return {
                "ok": true
            };
        case "rename-tab":
            if (index < 0)
                return fail("no tab " + request.tab);
            tabs.setProperty(index, "customTitle", request.title ?? "");
            refreshTitle();
            return {
                "ok": true
            };
        }
        return fail("unknown action " + request.action);
    }

    // Sets the zoom where zoomScope says: the current tab, the window, or every window (the
    // others hear it over remote control).
    function zoomTo(percent, fromOtherWindow) {
        const value = Math.max(zoomLevels[0], Math.min(zoomLevels[zoomLevels.length - 1], percent || 100));
        if (AppSettings.zoomScope === "tab") {
            if (currentPane)
                currentPane.tabZoom = value;
        } else {
            zoom = value;
            if (AppSettings.zoomScope === "all" && !fromOtherWindow)
                RemoteControl.broadcast({
                    "action": "zoom",
                    "percent": value
                });
        }
        currentPane?.showZoom();
    }

    // Steps up (positive) or down through zoomLevels from the current zoom.
    function zoomStep(steps) {
        let value = currentPane?.zoom ?? 100;
        for (let i = 0; i < Math.abs(steps); i++) {
            if (steps > 0)
                value = zoomLevels.find(level => level > value + 0.5) ?? zoomLevels[zoomLevels.length - 1];
            else
                value = zoomLevels.slice().reverse().find(level => level < value - 0.5) ?? zoomLevels[0];
        }
        zoomTo(value, false);
    }

    function indexOfTab(id) {
        for (let i = 0; i < tabs.count; i++) {
            if (tabs.get(i).tabId === id)
                return i;
        }
        return -1;
    }

    // `cycling`: a step of Ctrl+Tab through recent tabs, which counts as used once Ctrl is up.
    function selectTab(index, cycling) {
        if (tabs.count === 0)
            return;
        currentIndex = Math.max(0, Math.min(tabs.count - 1, index));
        if (focused) {
            tabs.setProperty(currentIndex, "bell", false);
            Notifier.close(tabs.get(currentIndex).tabId);
        }
        refreshBell();
        if (!cycling) {
            tabCycle = null;
            noteRecent();
        }
        refreshPane();
        refreshTitle();
        focusTerminal();
    }

    // A program rang the bell. settings.json "bell": "visual" (the default) marks the tab until it is
    // looked at (in front, in a focused window) and an unfocused window as urgent, "sound" plays the
    // desktop's bell.
    function ringBell(id) {
        const mode = AppSettings.bell;
        if (mode === "visual" || mode === "both") {
            const index = indexOfTab(id);
            if (index >= 0 && (index !== currentIndex || !focused)) {
                tabs.setProperty(index, "bell", true);
                refreshBell();
            }
            Bell.alert();
        }
        if (mode === "sound" || mode === "both")
            Bell.play();
    }

    // Marks a tab that is not looked at like the bell does. False if it is looked at or gone.
    function markUnseen(id) {
        const index = indexOfTab(id);
        if (index < 0 || (index === currentIndex && focused))
            return false;
        tabs.setProperty(index, "bell", true);
        refreshBell();
        Bell.alert();
        return true;
    }

    function durationText(seconds) {
        const s = Math.floor(seconds);
        if (s < 60)
            return I18n.tr("%1 s", "duration in seconds").arg(s);
        if (s < 3600)
            return I18n.tr("%1 min %2 s", "duration in minutes and seconds").arg(Math.floor(s / 60)).arg(s % 60);
        return I18n.tr("%1 h %2 min", "duration in hours and minutes").arg(Math.floor(s / 3600)).arg(Math.floor(s / 60) % 60);
    }

    // settings.json "commandNotify" and "commandNotifyAfter": a command that took a while ended in a
    // tab that is not looked at. Marks the tab like the bell does and sends a notification.
    // `reported`: the program sent its own result, which programAttention() shows.
    function commandFinished(id, commandLine, exitCode, seconds, reported) {
        if (reported && AppSettings.programNotify)
            return;
        if (!AppSettings.commandNotify || seconds < AppSettings.commandNotifyAfter || !markUnseen(id))
            return;
        const time = durationText(seconds);
        const summary = exitCode > 0 ? I18n.tr("Command failed after %1 (code %2)", "notification title, a duration and an exit code").arg(time).arg(exitCode) : I18n.tr("Command finished after %1", "notification title, a duration").arg(time);
        Notifier.showCommand(id, summary, commandLine || tabTitle(indexOfTab(id)));
    }

    // settings.json "programNotify": a program asked for a notification (OSC 9, OSC 777).
    function programNotification(id, title, body) {
        if (AppSettings.programNotify && markUnseen(id))
            Notifier.showProgram(id, title || tabTitle(indexOfTab(id)) || "Console", body);
    }

    // settings.json "programNotify" too: a program reported that it waits for the user, is done or
    // failed (OSC 7501).
    function programAttention(id, state, kind, text) {
        if (!AppSettings.programNotify || !markUnseen(id))
            return;
        let summary = I18n.tr("Waiting for you", "notification title, a program cannot go on");
        if (state === "done")
            summary = I18n.tr("Finished", "notification title, a program is done");
        else if (state === "error")
            summary = I18n.tr("Failed", "notification title, a program stopped with an error");
        else if (kind === "permission")
            summary = I18n.tr("Waiting for your approval", "notification title, a program cannot go on");
        else if (kind === "question")
            summary = I18n.tr("Waiting for your answer", "notification title, a program cannot go on");
        else if (kind === "auth")
            summary = I18n.tr("Waiting for your login", "notification title, a program needs a password or the like");
        // The tab's name last: it tells which terminal says this.
        Notifier.showStatus(id, summary, [text, tabTitle(indexOfTab(id))].filter(line => line).join("\n"));
    }

    // A program asks for a password. In a tab that is not looked at this counts as a bell;
    // settings.json "passwordNotify" adds a notification, which marks the tab like all of them do.
    function passwordPrompt(id) {
        const index = indexOfTab(id);
        if (index < 0 || (index === currentIndex && focused))
            return;
        ringBell(id);
        if (AppSettings.passwordNotify && markUnseen(id))
            Notifier.showPassword(id, I18n.tr("Password needed", "notification title"), tabTitle(index));
    }

    function noteRecent() {
        const id = tabs.get(currentIndex)?.tabId;
        if (id !== undefined)
            recentTabs = [id].concat(recentTabs.filter(other => other !== id && indexOfTab(other) >= 0));
    }

    // Like Alt+Tab: Ctrl+Tab goes to the tab used before, Tab again with Ctrl still down
    // further back, Shift+Tab the other way. The tab in front when Ctrl comes up is the new last used.
    function stepRecent(delta) {
        if (!tabCycle) {
            const order = recentTabs.filter(id => indexOfTab(id) >= 0);
            for (const id of allTabIds()) {
                if (!order.includes(id))
                    order.push(id);
            }
            tabCycle = {
                "order": order,
                "pos": 0
            };
        }
        const n = tabCycle.order.length;
        tabCycle.pos = (tabCycle.pos + delta + n) % n;
        const index = indexOfTab(tabCycle.order[tabCycle.pos]);
        if (index >= 0)
            selectTab(index, true);
    }

    function endTabCycle() {
        if (!tabCycle)
            return;
        tabCycle = null;
        noteRecent();
    }

    // The keys of a tab-switching action that step through recent tabs (`recent`) or in order:
    // with "tabSwitch": "recent" only the ones with Tab go by recent use.
    function tabKeys(action, recent) {
        const keys = AppSettings.keybinds[action] ?? [];
        if (AppSettings.tabSwitch !== "recent")
            return recent ? [] : keys;
        return keys.filter(key => /tab$/i.test(key) === recent);
    }

    function stepTab(delta) {
        selectTab((currentIndex + delta + tabs.count) % tabs.count);
    }

    // Opens the settings, at a page if given; a window already open comes to the front.
    function openSettings(page) {
        settingsPart.withComponent(component => {
            if (!settingsLoader.active) {
                settingsLoader.component = component;
                settingsLoader.active = true;
            }
            settingsLoader.item.show(page);
        });
    }

    // Ends the app without asking again.
    function quit() {
        CloseGuard.armed = false;
        Qt.quit();
    }

    // Removes a tab without asking; the last one takes the window with it.
    function removeTab(index) {
        if (index < 0 || index >= tabs.count)
            return;
        Notifier.close(tabs.get(index).tabId);
        tabs.remove(index);
        if (tabs.count === 0) {
            quit();
            return;
        }
        // The question is moot once its tabs are gone (exit in the shell, a remote close).
        if (closeDialog.opened && !closePendingIds.some(id => indexOfTab(id) >= 0))
            closeDialog.item.cancel();
        if (pasteDialog.opened && indexOfTab(pastePendingId) < 0)
            pasteDialog.item.cancel();
        selectTab(index < currentIndex ? currentIndex - 1 : Math.min(currentIndex, tabs.count - 1));
    }

    function removeTabs(ids) {
        const keep = tabs.get(currentIndex)?.tabId;
        for (const id of ids)
            removeTab(indexOfTab(id));
        if (tabs.count > 0) {
            const kept = indexOfTab(keep);
            selectTab(kept >= 0 ? kept : currentIndex);
        }
    }

    // settings.json "confirmClose": "never" closes right away, "running" (the default) asks when a
    // command still runs in one of the tabs, "always" asks every time. `then` runs once it is settled.
    function confirmClose(kind, ids, then) {
        const mode = AppSettings.confirmClose;
        if (mode === "never" || ids.length === 0) {
            then();
            return;
        }
        const lines = [];
        for (const id of ids) {
            const index = indexOfTab(id);
            const commands = panes.itemAt(index)?.runningCommands() ?? [];
            if (commands.length === 0)
                continue;
            const list = commands.join(", ");
            lines.push(ids.length > 1 ? (tabTitle(index) || I18n.tr("Terminal", "tab title before the shell sets one")) + ": " + list : list);
        }
        if (mode === "running" && lines.length === 0) {
            then();
            return;
        }
        if (pasteDialog.opened)
            pasteDialog.item.cancel();
        closePendingIds = ids;
        closeDialog.use(dialog => dialog.show(kind, lines, then));
    }

    // settings.json "pasteProtection": the text could run commands on its own. It goes to the tab it
    // was meant for, whatever happens to the clipboard in the meantime.
    function confirmPaste(id, text) {
        if (pasteDialog.opened || closeDialog.opened)
            return;
        pastePendingId = id;
        pasteDialog.use(dialog => dialog.show(text, () => panes.itemAt(indexOfTab(id))?.pasteAnyway(text)));
    }

    function allTabIds() {
        const ids = [];
        for (let i = 0; i < tabs.count; i++)
            ids.push(tabs.get(i).tabId);
        return ids;
    }

    function closeTab(index) {
        const id = tabs.get(index)?.tabId;
        if (id === undefined)
            return;
        confirmClose(tabs.count === 1 ? "window" : "tab", [id], () => removeTab(indexOfTab(id)));
    }

    // Closes every tab but the one at `keep`.
    function closeOthers(keep) {
        const id = tabs.get(keep)?.tabId;
        const ids = allTabIds().filter(other => other !== id);
        confirmClose(ids.length > 1 ? "tabs" : "tab", ids, () => removeTabs(ids));
    }

    function closeToTheRight(index) {
        const ids = allTabIds().slice(index + 1);
        confirmClose(ids.length > 1 ? "tabs" : "tab", ids, () => removeTabs(ids));
    }

    function closeWindow() {
        if (closeDialog.opened)
            return;
        confirmClose("window", allTabIds(), quit);
    }

    // Below its button at the right edge of the title row; without the button in the same corner.
    function toggleWindowMenu() {
        if (windowMenu.opened) {
            windowMenu.item.close();
            return;
        }
        if (closeDialog.opened || pasteDialog.opened || renameDialog.opened || tabMenu.item?.visible || terminalMenu.item?.visible)
            return;
        const button = showTabs ? tabsMenuButton : plainMenuButton;
        const row = showTabs ? tabBand : plainHeader;
        const right = button.visible ? button.mapToItem(contentItem, button.width, 0).x : row.width - Style.spacingS;
        const bottom = button.visible ? button.mapToItem(contentItem, 0, button.height).y : row.height;
        windowMenu.use(menu => menu.openAt(Math.max(Style.spacingS, right - menu.width), bottom));
    }

    function renameTab(index) {
        const tab = tabs.get(index);
        if (!tab)
            return;
        const id = tab.tabId;
        renameDialog.use(dialog => dialog.show(tab.customTitle, tab.title, name => {
            const i = indexOfTab(id);
            if (i < 0)
                return;
            tabs.setProperty(i, "customTitle", name);
            refreshTitle();
        }));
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
    color: "transparent" // the background is drawn below, once for every part
    surfaceFormat.opaque: false

    onClosed: quit()

    // The compositor's close goes through the same question as the close button.
    Binding {
        target: CloseGuard
        property: "armed"
        value: AppSettings.confirmClose !== "never"
    }

    Binding {
        target: CloseGuard
        property: "window"
        value: tabBand.Window.window
    }

    Connections {
        target: CloseGuard
        function onCloseRequested() {
            window.closeWindow();
        }
    }
    Component.onCompleted: addTab(RemoteControl.startupDirectory, RemoteControl.startupCommand, RemoteControl.startupTitle)

    Connections {
        target: RemoteControl
        function onRequested(id, request) {
            RemoteControl.reply(id, window.handleRemote(request));
        }
    }

    Connections {
        target: Notifier
        function onActivated(tabId, token) {
            const index = window.indexOfTab(tabId);
            if (index >= 0)
                window.selectTab(index);
            RemoteControl.activateWindow(token);
        }
    }

    ListModel {
        id: tabs
    }

    FloatingWindowControls {
        id: windowControls
        targetWindow: window
    }

    // ---- window chrome ----------------------------------------------------

    // Tabs share the title row with the window buttons, like Dux Editor and Dux Files.
    // Title row and terminal; the bar with the tabs has its own.
    Rectangle {
        anchors.top: tabBand.visible ? tabBand.bottom : parent.top
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        color: DmsColors.windowBackground
    }

    WindowBlur {
        targetWindow: window
        blurWidth: window.width
        blurHeight: window.height
    }

    Item {
        id: tabBand

        readonly property real buttonsReserve: tabButtons.ownButtons ? tabButtons.rowReserve : Style.spacingM
        readonly property real trailingReserve: buttonsReserve + tabsMenuButton.width + Style.spacingS

        anchors.top: parent.top
        anchors.left: parent.left
        anchors.right: parent.right
        height: Math.max(tabRow.height, Style.windowChromeHeight)
        visible: window.showTabs

        TabBand {
            anchors.fill: parent
            strip: tabRow
            currentIndex: window.currentIndex
            count: tabs.count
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
                        // Blank until the shell sets a title or its folder is known, so "Terminal" does not flash up on every new tab.
                        "title": model.customTitle || model.title || model.directory || (model.waited ? I18n.tr("Terminal", "tab title before the shell sets one") : ""),
                        "icon": TabIcons.iconFor(model.place, model.program),
                        "marked": model.bell
                    })
            onActivated: index => window.selectTab(index)
            onCloseRequested: index => window.closeTab(index)
            addButtonVisible: AppSettings.newTabButton !== "off"
            addTooltip: window.newTabTooltip
            onAddRequested: window.newTab()
            onMoveRequested: (from, to) => window.moveTab(from, to)
            onContextMenuRequested: (index, item, at) => {
                const point = item.mapToItem(window.contentItem, at.x, at.y);
                tabMenu.use(menu => {
                    menu.tabIndex = index;
                    menu.path = panes.itemAt(index)?.currentDirectory() ?? "";
                    menu.openAt(point.x, point.y);
                });
            }
        }

        TabProgress {
            strip: tabRow
            tabs: tabs
        }

        MenuButton {
            id: tabsMenuButton

            anchors.right: parent.right
            anchors.rightMargin: tabBand.buttonsReserve
            anchors.verticalCenter: parent.verticalCenter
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
            onCloseRequested: window.closeWindow()
        }
    }

    component MenuButton: DActionButton {
        focusPolicy: Qt.TabFocus
        buttonSize: Style.windowButtonSize
        iconName: "more_vert"
        iconSize: Style.iconSizeMedium
        iconColor: Style.onSurfaceVariant
        tooltipText: I18n.tr("Menu", "tooltip on the window menu button")
        onClicked: window.toggleWindowMenu()
    }

    // The tab bar's button, for as long as there is no tab bar (settings.json "newTabButton").
    // Not without a title row: the compositor draws the title then.
    component NewTabButton: DActionButton {
        required property string side

        visible: AppSettings.newTabButton === side && !plainHeader.compositorDecorated
        focusPolicy: Qt.TabFocus
        buttonSize: side === "right" ? Style.windowButtonSize : Style.buttonHeightXS
        iconName: "add"
        iconSize: Style.iconSizeMedium
        iconColor: Style.onSurfaceVariant
        tooltipText: window.newTabTooltip
        onClicked: window.newTab()
    }

    // Without tabs the title sits centered, as in the other Dux apps.
    DWindowHeader {
        id: plainHeader

        anchors.top: parent.top
        anchors.left: parent.left
        anchors.right: parent.right
        visible: !window.showTabs
        controls: windowControls
        onCloseRequested: window.closeWindow()

        // Instead of the header's own title, which has no icon beside it.
        Row {
            id: plainTitle

            readonly property real maxWidth: Math.max(0, plainHeader.width - 2 * Math.max(plainHeader.edgeInset, plainHeader.buttonsReserve))

            parent: plainHeader
            anchors.horizontalCenter: parent.horizontalCenter
            y: plainHeader.verticalPadding + (Style.windowButtonSize - height) / 2
            spacing: Style.spacingS
            visible: !plainHeader.compositorDecorated

            DIcon {
                id: plainIcon

                anchors.verticalCenter: parent.verticalCenter
                name: TabIcons.iconFor(window.currentPlace, window.currentProgram)
                size: Style.iconSizeMedium
                color: Style.surfaceText
                visible: name !== ""
            }

            StyledText {
                anchors.verticalCenter: parent.verticalCenter
                width: Math.min(implicitWidth, Math.max(0, plainTitle.maxWidth - (plainIcon.visible ? plainIcon.width + plainTitle.spacing : 0)))
                // The same mark as on a tab.
                text: (window.currentBell ? "\u2022 " : "") + window.title
                color: Style.surfaceText
                font.pixelSize: plainHeader.titleFontSize
                font.weight: plainHeader.titleWeight
                elide: Text.ElideRight
                wrapMode: Text.NoWrap
            }
        }

        NewTabButton {
            side: "right"
        }

        MenuButton {
            id: plainMenuButton

            visible: !plainHeader.compositorDecorated
        }

        // The line the tab bar's row has there too (buttonsDivider). Drawn here because the header's
        // own one would come before these buttons.
        Item {
            anchors.verticalCenter: parent.verticalCenter
            visible: !plainHeader.compositorDecorated
            width: Style.iconSizeSmall
            height: Style.iconSizeSmall

            Rectangle {
                anchors.centerIn: parent
                width: Style.outlineWidth
                height: parent.height
                color: Style.outlineVariant
            }
        }

        // At the left, where the tabs begin.
        NewTabButton {
            parent: plainHeader
            anchors.left: parent.left
            anchors.leftMargin: Style.spacingS
            y: plainHeader.verticalPadding + (Style.windowButtonSize - height) / 2
            side: "left"
        }
    }

    ConfigBar {
        id: configBar

        anchors.top: window.showTabs ? tabBand.bottom : plainHeader.bottom
        anchors.left: parent.left
        anchors.right: parent.right
    }

    // ---- terminals --------------------------------------------------------

    Item {
        id: terminals

        anchors.top: configBar.bottom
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

                minimapComponent: minimapPart.ready ? minimapPart.component : null

                anchors.fill: parent
                anchors.bottomMargin: endBarHeight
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
                onDirectoryNameChanged: {
                    const i = window.indexOfTab(tabId);
                    if (i >= 0)
                        tabs.setProperty(i, "directory", directoryName);
                    window.refreshTitle();
                }
                onPlaceChanged: {
                    const i = window.indexOfTab(tabId);
                    if (i >= 0)
                        tabs.setProperty(i, "place", place);
                    window.refreshTitle();
                }
                onProgramChanged: {
                    const i = window.indexOfTab(tabId);
                    if (i >= 0)
                        tabs.setProperty(i, "program", program);
                    window.refreshTitle();
                }
                onExited: window.removeTab(window.indexOfTab(tabId))
                onControlReleased: window.endTabCycle()
                onBell: window.ringBell(tabId)
                onProgressChanged: {
                    const i = window.indexOfTab(tabId);
                    if (i < 0)
                        return;
                    tabs.setProperty(i, "progress", progress);
                    tabs.setProperty(i, "progressState", progressState);
                }
                onPasswordInputChanged: {
                    if (!passwordInput)
                        Notifier.closePassword(tabId);
                }

                // Not for programs that only turn the echo off for a moment.
                Timer {
                    interval: 500
                    running: passwordInput && !(statusAttention === "blocked" && AppSettings.programNotify) // says it already
                    onTriggered: window.passwordPrompt(tabId)
                }

                onPasteHeld: text => window.confirmPaste(tabId, text)
                // A program that reports its status may send the same as a notification.
                onNotificationRequested: (title, body) => {
                    if (!statusFresh)
                        window.programNotification(tabId, title, body);
                }
                onProgramStatusChanged: {
                    if (statusAttention === "")
                        Notifier.closeStatus(tabId);
                    const i = window.indexOfTab(tabId);
                    if (i < 0)
                        return;
                    tabs.setProperty(i, "workProgress", statusProgress);
                    tabs.setProperty(i, "working", statusWorking);
                }
                onAttentionRequested: (state, kind, text) => window.programAttention(tabId, state, kind, text)
                onCommandFinished: (commandLine, exitCode, seconds, reported) => window.commandFinished(tabId, commandLine, exitCode, seconds, reported)
                sharedZoom: window.zoom
                // Shown in the tab on screen, also when a program in another one copied.
                onCopied: window.currentPane?.showCopied()
                onZoomRequested: steps => window.zoomStep(steps)
                onContextMenuRequested: (x, y) => {
                    const link = linkAt(x, y);
                    const point = mapToItem(window.contentItem, x, y);
                    terminalMenu.use(menu => {
                        menu.link = link;
                        menu.linkOpenable = link !== "" && canOpenLink(link);
                        menu.openAt(point.x, point.y);
                    });
                }
            }
        }
    }

    // ---- menus, dialogs, settings: loaded after the first frame -----------------

    component Part: OnDemand {
        parent: window.contentItem
    }

    // Every terminal makes its own from this.
    Part {
        id: minimapPart

        readonly property bool ready: component?.status === Component.Ready

        source: Qt.resolvedUrl("Minimap.qml")
    }

    Part {
        id: tabMenu

        source: Qt.resolvedUrl("TabMenu.qml")
        properties: ({ "window": window })
    }

    Part {
        id: terminalMenu

        source: Qt.resolvedUrl("TerminalMenu.qml")
        properties: ({ "window": window })
    }

    Part {
        id: windowMenu

        source: Qt.resolvedUrl("WindowMenu.qml")
        properties: ({ "window": window })
    }

    Part {
        id: renameDialog

        source: Qt.resolvedUrl("RenameTabDialog.qml")
        onCreated: item => item.finished.connect(window.focusTerminal)
    }

    Part {
        id: closeDialog

        source: Qt.resolvedUrl("CloseConfirmDialog.qml")
        onCreated: item => item.finished.connect(window.focusTerminal)
    }

    Part {
        id: pasteDialog

        source: Qt.resolvedUrl("PasteConfirmDialog.qml")
        onCreated: item => item.finished.connect(window.focusTerminal)
    }

    Part {
        id: settingsPart

        source: Qt.resolvedUrl("SettingsWindow.qml")
    }

    LazyLoader {
        id: settingsLoader
    }

    Connections {
        target: settingsLoader.item
        function onCloseRequested() {
            settingsLoader.active = false;
        }
    }

    // The first frame is drawn when the event loop gets here; the rest is for slower computers.
    Timer {
        interval: 100
        running: true
        onTriggered: {
            for (const part of [minimapPart, terminalMenu, windowMenu, tabMenu, closeDialog, pasteDialog, renameDialog, settingsPart])
                part.preload();
        }
    }

    // ---- shortcuts (from settings.json "keybinds") ---------------------------

    Shortcut {
        sequences: AppSettings.keybinds.newTab ?? []
        onActivated: window.newTab()
    }

    Shortcut {
        sequences: AppSettings.keybinds.newWindow ?? []
        onActivated: window.newWindow()
    }

    Shortcut {
        sequences: AppSettings.keybinds.closeTab ?? []
        onActivated: window.closeTab(window.currentIndex)
    }

    Shortcut {
        sequences: AppSettings.keybinds.closeWindow ?? []
        onActivated: window.closeWindow()
    }

    Shortcut {
        sequences: AppSettings.keybinds.openFileManager ?? []
        onActivated: window.currentPane?.openDirectory()
    }

    // An open menu blocks the window's shortcuts, but this one has to close it again.
    Shortcut {
        sequences: AppSettings.keybinds.toggleMenu ?? []
        context: Qt.ApplicationShortcut
        enabled: window.focused // not from the settings window
        onActivated: window.toggleWindowMenu()
    }

    Shortcut {
        sequences: AppSettings.keybinds.openSettings ?? []
        onActivated: window.openSettings()
    }

    Shortcut {
        sequences: AppSettings.keybinds.openShortcuts ?? []
        onActivated: window.openSettings("shortcuts")
    }

    Shortcut {
        sequences: window.tabKeys("nextTab", false)
        onActivated: window.stepTab(1)
    }

    Shortcut {
        sequences: window.tabKeys("previousTab", false)
        onActivated: window.stepTab(-1)
    }

    Shortcut {
        sequences: window.tabKeys("nextTab", true)
        onActivated: window.stepRecent(1)
    }

    Shortcut {
        sequences: window.tabKeys("previousTab", true)
        onActivated: window.stepRecent(-1)
    }

    Shortcut {
        sequences: AppSettings.keybinds.fullscreen ?? []
        onActivated: window.fullscreen = !window.fullscreen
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
        sequences: AppSettings.keybinds.copyOutput ?? []
        onActivated: window.currentPane?.copyLastOutput()
    }

    // Full-screen programs get these keys themselves.
    Shortcut {
        sequences: AppSettings.keybinds.previousCommand ?? []
        enabled: !(window.currentPane?.altScreen ?? false)
        onActivated: window.currentPane?.jumpToPrompt(-1)
    }

    Shortcut {
        sequences: AppSettings.keybinds.nextCommand ?? []
        enabled: !(window.currentPane?.altScreen ?? false)
        onActivated: window.currentPane?.jumpToPrompt(1)
    }

    Shortcut {
        sequences: AppSettings.keybinds.clearScreen ?? []
        onActivated: window.currentPane?.clearScreen()
    }

    Shortcut {
        sequences: AppSettings.keybinds.find ?? []
        onActivated: window.currentPane?.openFind()
    }

    // Full-screen programs get F3 themselves, unless the find bar is open.
    Shortcut {
        sequences: AppSettings.keybinds.findNext ?? []
        enabled: !(window.currentPane?.altScreen ?? false) || window.currentPane.findOpened
        onActivated: window.currentPane?.stepFind(true)
    }

    Shortcut {
        sequences: AppSettings.keybinds.findPrevious ?? []
        enabled: !(window.currentPane?.altScreen ?? false) || window.currentPane.findOpened
        onActivated: window.currentPane?.stepFind(false)
    }

    Shortcut {
        sequences: AppSettings.keybinds.zoomIn ?? []
        onActivated: window.zoomStep(1)
    }

    Shortcut {
        sequences: AppSettings.keybinds.zoomOut ?? []
        onActivated: window.zoomStep(-1)
    }

    Shortcut {
        sequences: AppSettings.keybinds.zoomReset ?? []
        onActivated: window.zoomTo(100, false)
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
