import QtQuick
import qs.DCommon.Common
import qs.DCommon.Widgets

// A small tooltip-styled label at the edge of the terminal (link target, zoom level, copied).
Rectangle {
    id: root

    property alias text: label.text
    readonly property real margin: Style.spacingS
    // What the minimap takes at the right edge.
    property real insetRight: 0
    // The scrollbar runs along the right edge; hints there keep clear of it.
    readonly property real leftX: margin
    readonly property real rightX: parent.width - insetRight - width - Style.spacingL
    readonly property real centerX: Math.round((parent.width - insetRight - width) / 2)
    readonly property real bottomY: parent.height - height - margin

    width: Math.min(label.implicitWidth + Style.spacingS * 2, parent.width - insetRight - margin - Style.spacingL)
    height: label.implicitHeight + Style.spacingXS * 2
    radius: Style.cornerRadiusXS
    color: Style.tooltipSurface
    z: 20

    StyledText {
        id: label

        anchors.fill: parent
        anchors.leftMargin: Style.spacingS
        anchors.rightMargin: Style.spacingS
        verticalAlignment: Text.AlignVCenter
        color: Style.tooltipText
        font.pixelSize: Style.fontSizeSmall
        elide: Text.ElideMiddle
        wrapMode: Text.NoWrap
    }
}
