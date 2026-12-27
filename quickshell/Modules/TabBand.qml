import QtQuick
import QtQuick.Shapes
import qs.DCommon.Common
import qs.Services

// The bar behind the tabs. In a see-through window two layers on top of each other would be less
// see-through than one, so the bar leaves out the active tab, which then matches the terminal.
Item {
    id: root

    required property Item strip // the DTabStrip
    required property int currentIndex
    required property int count

    // The strip does not hand out its tabs, so the active one is looked up. Without it there is no gap.
    property Item tab: null
    readonly property Item view: strip.children.find(child => child.contentX !== undefined) ?? null
    readonly property bool cut: DmsColors.windowOpacity < 1 && tab !== null && view !== null
    // Scrolled out of view there is nothing to leave out.
    readonly property bool gap: cut && tabRight > tabLeft
    readonly property real leftFlare: tab && view && tab.x < view.contentX ? 0 : strip.filletSize
    readonly property real rightFlare: tab && view && tab.x + tab.width > view.contentX + view.width ? 0 : strip.filletSize
    // In here, and never past the part of the strip that shows.
    readonly property real tabLeft: cut ? strip.x + view.x + Math.max(0, Math.min(view.width, tab.x - view.contentX)) : 0
    readonly property real tabRight: cut ? strip.x + view.x + Math.max(0, Math.min(view.width, tab.x + tab.width - view.contentX)) : 0
    readonly property real tabTop: height - strip.tabHeight
    readonly property real corner: Math.min(strip.tabRadius, (tabRight - tabLeft) / 2)

    function findTab(item, depth) {
        for (const child of item?.children ?? []) {
            if (child.joined === true)
                return child;
            const found = depth > 0 ? findTab(child, depth - 1) : null;
            if (found)
                return found;
        }
        return null;
    }

    function update() {
        Qt.callLater(() => tab = findTab(view?.contentItem ?? null, 2));
    }

    onCurrentIndexChanged: update()
    onCountChanged: update()
    onViewChanged: update()
    Component.onCompleted: update()

    Binding {
        when: root.cut
        target: root.tab
        property: "color"
        value: DmsColors.windowBackground
    }

    Rectangle {
        anchors.fill: parent
        visible: !root.gap
        color: Style.withAlpha(DmsColors.tabBand, DmsColors.windowOpacity)
    }

    Shape {
        anchors.fill: parent
        visible: root.gap
        preferredRendererType: Shape.CurveRenderer

        ShapePath {
            strokeWidth: -1
            fillColor: Style.withAlpha(DmsColors.tabBand, DmsColors.windowOpacity)
            startX: 0
            startY: 0

            PathLine { x: root.width; y: 0 }
            PathLine { x: root.width; y: root.height }
            PathLine { x: root.tabRight + root.rightFlare; y: root.height }
            PathArc { x: root.tabRight; y: root.height - root.rightFlare; radiusX: root.rightFlare; radiusY: root.rightFlare }
            PathLine { x: root.tabRight; y: root.tabTop + root.corner }
            PathArc { x: root.tabRight - root.corner; y: root.tabTop; radiusX: root.corner; radiusY: root.corner; direction: PathArc.Counterclockwise }
            PathLine { x: root.tabLeft + root.corner; y: root.tabTop }
            PathArc { x: root.tabLeft; y: root.tabTop + root.corner; radiusX: root.corner; radiusY: root.corner; direction: PathArc.Counterclockwise }
            PathLine { x: root.tabLeft; y: root.height - root.leftFlare }
            PathArc { x: root.tabLeft - root.leftFlare; y: root.height; radiusX: root.leftFlare; radiusY: root.leftFlare }
            PathLine { x: 0; y: root.height }
            PathLine { x: 0; y: 0 }
        }
    }
}
