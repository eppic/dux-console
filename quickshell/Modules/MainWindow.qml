pragma ComponentBehavior: Bound

import QtQuick
import Quickshell
import qs.DCommon.Common
import qs.DCommon.Widgets

FloatingWindow {
    id: window

    title: "Console"
    implicitWidth: 804
    implicitHeight: 520
    minimumSize: Qt.size(320, 200)
    color: Style.surface

    onClosed: Qt.quit()

    FloatingWindowControls {
        id: windowControls
        targetWindow: window
    }

    DWindowHeader {
        id: header

        anchors.top: parent.top
        anchors.left: parent.left
        anchors.right: parent.right
        controls: windowControls
        title: window.title
        onCloseRequested: Qt.quit()
    }
}
