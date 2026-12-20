import QtQuick
import Starch.Console
import qs.DCommon.Common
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

    // Marks where the find bar's matches are. They stay while there are matches, also when the
    // scrollbar hides itself or is turned off; all matches are on screen without history.
    readonly property bool showMarks: terminal.searchMatchCount > 0 && scrollable
    readonly property real trackTop: bar.topPadding
    readonly property real trackHeight: height - bar.topPadding - bar.bottomPadding
    // A click this close to a mark picks it.
    readonly property real markReach: 4

    function nearestMark(y) {
        let best = -1;
        let bestDistance = markReach + 1;
        for (const mark of terminal.searchMarks) {
            const distance = Math.abs(trackTop + mark * trackHeight - y);
            if (distance < bestDistance) {
                best = mark;
                bestDistance = distance;
            }
        }
        return best;
    }

    anchors.fill: parent

    // Under the scrollbar, so its thumb stays on top.
    Canvas {
        id: marks

        x: bar.x + bar.leftPadding
        y: root.trackTop
        width: Style.scrollbarThickness
        height: root.trackHeight
        visible: root.showMarks

        onWidthChanged: requestPaint()
        onHeightChanged: requestPaint()
        onVisibleChanged: requestPaint()

        onPaint: {
            const ctx = getContext("2d");
            ctx.reset();
            if (!root.showMarks)
                return;
            const color = root.terminal.currentMatchColor;
            ctx.fillStyle = Qt.rgba(color.r, color.g, color.b, 0.55);
            for (const mark of root.terminal.searchMarks)
                ctx.fillRect(0, Math.min(height - 2, Math.max(0, mark * height - 1)), width, 2);
            const current = root.terminal.searchCurrentMark;
            if (current >= 0) {
                ctx.fillStyle = color;
                ctx.fillRect(0, Math.min(height - 4, Math.max(0, current * height - 2)), width, 4);
            }
        }

        Connections {
            target: root.terminal

            function onSearchChanged() {
                marks.requestPaint();
            }

            function onColorsChanged() {
                marks.requestPaint();
            }
        }
    }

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

    // A press on a mark makes its match current; anything else goes on to the scrollbar.
    MouseArea {
        x: bar.x
        width: bar.width
        height: root.height
        enabled: root.showMarks
        acceptedButtons: Qt.LeftButton

        onPressed: mouse => {
            const onThumb = bar.visible && bar.shouldShow && bar.contentItem.contains(mapToItem(bar.contentItem, mouse.x, mouse.y));
            const mark = onThumb ? -1 : root.nearestMark(mouse.y);
            if (mark < 0) {
                mouse.accepted = false;
                return;
            }
            root.terminal.selectMatchAt(mark);
        }
    }
}
