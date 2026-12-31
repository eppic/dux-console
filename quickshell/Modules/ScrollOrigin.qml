import QtQuick
import qs.DCommon.Common
import qs.DCommon.Widgets

// Where scrolling with the middle button started: the view stands still while the pointer is on it.
Rectangle {
    id: root

    required property var terminal

    x: Math.round(terminal.scrollOrigin.x - width / 2)
    y: Math.round(terminal.scrollOrigin.y - height / 2)
    width: 28
    height: width
    radius: width / 2
    visible: terminal.middleScrolling
    color: Style.tooltipSurface
    z: 20

    DIcon {
        anchors.centerIn: parent
        name: "unfold_more"
        size: 20
        color: Style.tooltipText
    }
}
