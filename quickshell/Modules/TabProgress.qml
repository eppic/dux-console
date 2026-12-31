pragma ComponentBehavior: Bound

import QtQuick
import qs.DCommon.Common

// Progress lines inside the tabs that are not in front; the one in front has its line in the terminal.
Item {
    id: root

    required property Item strip // the DTabStrip
    required property var tabs   // its model, with the roles progressState and progress (OSC 9;4),
                                 // working and workProgress (OSC 7501)

    readonly property Item view: strip.children.find(child => child.contentX !== undefined) ?? null

    // The strip does not hand out its tabs, so they are looked up.
    function findTab(item, index, depth) {
        for (const child of item?.children ?? []) {
            if (child.joined !== undefined && child.index === index)
                return child;
            const found = depth > 0 ? findTab(child, index, depth - 1) : null;
            if (found)
                return found;
        }
        return null;
    }

    Repeater {
        model: root.tabs

        Item {
            id: slot

            required property int index
            required property string progressState
            required property int progress
            required property bool working
            required property int workProgress
            readonly property bool own: progressState !== ""
            // Stays the same when tabs are moved.
            property Item tab: null

            function attach() {
                if (!tab)
                    tab = root.findTab(root.view?.contentItem ?? null, index, 2);
            }

            onProgressStateChanged: attach()
            onWorkingChanged: attach()
            Component.onCompleted: attach()

            ProgressLine {
                parent: slot.tab ?? slot
                x: Style.spacingM
                y: root.strip.contentHeight - height - Style.spacingXXS
                width: Math.max(0, parent.width - Style.spacingM * 2)
                visible: shown && slot.tab !== null && !slot.tab.current
                progressState: slot.own ? slot.progressState : !slot.working ? "" : slot.workProgress < 0 ? "busy" : "normal"
                percent: slot.own ? slot.progress : slot.workProgress
            }
        }
    }
}
