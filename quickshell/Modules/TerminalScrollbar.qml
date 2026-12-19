import QtQuick
import Starch.Console
import qs.DCommon.Widgets
import qs.Services

// The Dux scrollbar for a terminal's history. DScrollbar reads its scroll state from its parent
// as if it were a Flickable, so this item plays that part: its content is the history plus the
// screen, scaled to the item's height.
Item {
    id: root

    required property TerminalView terminal

    readonly property string mode: AppSettings.scrollbar
    readonly property int history: terminal.scrollbackCount
    readonly property int total: history + terminal.rows
    // There is nothing to scroll without history, and full-screen apps have none.
    readonly property bool scrollable: history > 0 && !terminal.altScreen

    // What DScrollbar asks of a flickable.
    readonly property real contentHeight: scrollable ? height * total / Math.max(1, terminal.rows) : 0
    readonly property bool moving: false
    readonly property bool flicking: false
    readonly property bool isMomentumActive: false

    anchors.fill: parent

    DScrollbar {
        id: bar

        allowed: root.mode !== "never"
        anchors.top: parent.top
        anchors.bottom: parent.bottom
        anchors.right: parent.right
        orientation: Qt.Vertical
        size: root.terminal.rows / Math.max(root.terminal.rows, root.total)

        // Dragging moves the thumb itself, so the binding only runs while it is not held.
        // RestoreNone: by default a Binding that turns off puts back the value from before it
        // first applied (a stale position), which made the press jump the view.
        Binding on position {
            when: !bar.pressed
            restoreMode: Binding.RestoreNone
            value: (root.history - root.terminal.scrollOffset) / Math.max(1, root.total)
        }

        onPositionChanged: {
            if (pressed)
                root.terminal.scrollOffset = root.history - Math.round(position * root.total);
        }

        // "always" keeps it up; otherwise Dux decides: hover, drag, and a moment after scrolling.
        Binding {
            target: bar
            property: "_scrollBarActive"
            value: true
            when: root.mode === "always"
        }
    }

    Connections {
        target: root.terminal

        function onScrolledByUser() {
            if (root.mode !== "auto")
                return;
            bar._scrollBarActive = true;
            bar.hideTimer.restart();
        }
    }
}
