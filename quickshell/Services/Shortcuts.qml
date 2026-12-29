pragma Singleton

import QtQuick
import Quickshell
import qs.DCommon.Common
import qs.Services

// The names of the actions in settings.json "keybinds", in groups, for the settings window.
Singleton {
    readonly property var groups: [
        {
            "label": I18n.tr("Tabs and Windows", "shortcut group"),
            "entries": [["newTab", I18n.tr("New Tab", "shortcut name")], ["closeTab", I18n.tr("Close Tab", "shortcut name")], ["nextTab", I18n.tr("Next Tab", "shortcut name")], ["previousTab", I18n.tr("Previous Tab", "shortcut name")], ["newWindow", I18n.tr("New Window", "shortcut name")], ["closeWindow", I18n.tr("Close Window", "shortcut name")], ["fullscreen", I18n.tr("Full Screen", "shortcut name")]]
        },
        {
            "label": I18n.tr("Text", "shortcut group"),
            "entries": [["copy", I18n.tr("Copy", "shortcut name")], ["paste", I18n.tr("Paste", "shortcut name")], ["allAction", I18n.tr("Select All", "shortcut name")], ["copyOutput", I18n.tr("Copy Last Output", "shortcut name, the output of the last command")], ["previousCommand", I18n.tr("Previous Command", "shortcut name, scrolls up to the prompt before")], ["nextCommand", I18n.tr("Next Command", "shortcut name, scrolls down to the next prompt")], ["clearScreen", I18n.tr("Clear", "shortcut name")]]
        },
        {
            "label": I18n.tr("Search", "shortcut group"),
            "entries": [["find", I18n.tr("Find", "shortcut name")], ["findNext", I18n.tr("Next Match", "shortcut name, goes up to older output")], ["findPrevious", I18n.tr("Previous Match", "shortcut name, goes down to newer output")]]
        },
        {
            "label": I18n.tr("Zoom", "shortcut group"),
            "entries": [["zoomIn", I18n.tr("Zoom In", "shortcut name")], ["zoomOut", I18n.tr("Zoom Out", "shortcut name")], ["zoomReset", I18n.tr("Reset Zoom", "shortcut name")]]
        },
        {
            "label": I18n.tr("App", "shortcut group"),
            "entries": [["toggleMenu", I18n.tr("Open Menu", "shortcut name")], ["openSettings", I18n.tr("Settings", "shortcut name")], ["openShortcuts", I18n.tr("Keyboard Shortcuts", "shortcut name")], ["openFileManager", I18n.tr("Open in File Manager", "shortcut name")]]
        },
        {
            "label": I18n.tr("Go to Tab", "shortcut group"),
            "entries": [1, 2, 3, 4, 5, 6, 7, 8, 9].map(number => [`gotoTab${number}`, I18n.tr("Tab %1", "shortcut name, goes to the tab with this number").arg(number)])
        }
    ]

    function nameOf(action) {
        for (const group of groups) {
            const entry = group.entries.find(entry => entry[0] === action);
            if (entry)
                return entry[1];
        }
        return action;
    }

    function keysOf(action) {
        return AppSettings.keybinds[action] ?? [];
    }

    // Shift is part of how a symbol is typed on some layouts: "Ctrl+Shift++" is the same as "Ctrl++".
    function comparable(sequence) {
        const last = caps(sequence).pop();
        if (last.length === 1 && last.toLowerCase() === last.toUpperCase() && !/[0-9]/.test(last))
            return sequence.replace("Shift+", "");
        return sequence;
    }

    // The other actions that have this key, too. Qt then runs neither of them.
    function othersWith(sequence, action) {
        const wanted = comparable(sequence);
        return Object.keys(AppSettings.keybinds).filter(other => other !== action && keysOf(other).some(key => comparable(key) === wanted));
    }

    // Gives the action this key in place of the one at `index` (at the end for -1) and takes it
    // away from every other action.
    function assign(action, index, sequence) {
        const wanted = comparable(sequence);
        const changes = {};
        for (const other of othersWith(sequence, action))
            changes[other] = keysOf(other).filter(key => comparable(key) !== wanted);
        const keys = Array.from(keysOf(action));
        if (index >= 0 && index < keys.length)
            keys[index] = sequence;
        else
            keys.push(sequence);
        changes[action] = keys.filter((key, i) => keys.findIndex(first => comparable(first) === comparable(key)) === i);
        return AppSettings.setKeybinds(changes);
    }

    function remove(action, index) {
        return AppSettings.setKeybinds({
            [action]: Array.from(keysOf(action)).filter((key, i) => i !== index)
        });
    }

    // What the reset button of a row asks; its keys are the names of the actions.
    function isDefault(actions) {
        return actions.every(action => Array.from(keysOf(action)).join("\n") === Array.from(AppSettings.defaultKeys[action] ?? []).join("\n"));
    }

    function resetToDefault(actions) {
        const changes = {};
        for (const action of actions)
            changes[action] = AppSettings.defaultKeys[action] ?? [];
        AppSettings.setKeybinds(changes);
    }

    // The keys of a sequence like "Ctrl+Shift++".
    function caps(sequence) {
        if (sequence.endsWith("++"))
            return sequence.slice(0, -2).split("+").concat("+");
        return sequence.split("+");
    }
}
