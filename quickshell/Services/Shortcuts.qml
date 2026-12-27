pragma Singleton

import QtQuick
import Quickshell
import qs.DCommon.Common

// The names of the actions in settings.json "keybinds", in groups, for the settings window.
Singleton {
    readonly property var groups: [
        {
            "label": I18n.tr("Tabs and Windows", "shortcut group"),
            "entries": [["newTab", I18n.tr("New Tab", "shortcut name")], ["closeTab", I18n.tr("Close Tab", "shortcut name")], ["nextTab", I18n.tr("Next Tab", "shortcut name")], ["previousTab", I18n.tr("Previous Tab", "shortcut name")], ["newWindow", I18n.tr("New Window", "shortcut name")], ["closeWindow", I18n.tr("Close Window", "shortcut name")], ["fullscreen", I18n.tr("Full Screen", "shortcut name")]]
        },
        {
            "label": I18n.tr("Text", "shortcut group"),
            "entries": [["copy", I18n.tr("Copy", "shortcut name")], ["paste", I18n.tr("Paste", "shortcut name")], ["allAction", I18n.tr("Select All", "shortcut name")], ["clearScreen", I18n.tr("Clear", "shortcut name")]]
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

    // The keys of a sequence like "Ctrl+Shift++".
    function caps(sequence) {
        if (sequence.endsWith("++"))
            return sequence.slice(0, -2).split("+").concat("+");
        return sequence.split("+");
    }
}
