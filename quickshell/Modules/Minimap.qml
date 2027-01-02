import QtQuick
import Dux.Console
import qs.DCommon.Common

// A terminal's history in small, like the minimap of Dux Edit. The box stands for what the terminal
// shows; click or drag to go elsewhere. The wheel goes on to the terminal.
Item {
    id: root

    property TerminalView terminal: null

    TerminalMinimap {
        id: minimap

        anchors.fill: parent
        terminal: root.terminal
    }

    Rectangle {
        y: minimap.sliderY
        width: parent.width
        height: Math.min(minimap.sliderHeight, parent.height - y)
        visible: root.terminal !== null
        color: pointer.pressed || pointer.containsMouse ? Style.onSurfaceVariant_30 : Style.onSurface_12
    }

    MouseArea {
        id: pointer

        // Where the box was grabbed, so that place stays under the pointer.
        property real grab: 0

        anchors.fill: parent
        hoverEnabled: true
        preventStealing: true
        cursorShape: Qt.ArrowCursor
        onPressed: mouse => {
            if (mouse.y < minimap.sliderY || mouse.y >= minimap.sliderY + minimap.sliderHeight)
                root.terminal.scrollOffset = minimap.offsetAt(mouse.y);
            grab = mouse.y - minimap.sliderY;
        }
        onPositionChanged: mouse => {
            if (pressed)
                root.terminal.scrollOffset = minimap.offsetForSlider(mouse.y - grab);
        }
    }
}
