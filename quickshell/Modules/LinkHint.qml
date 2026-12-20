import QtQuick
import Starch.Console
import qs.DCommon.Common
import qs.DCommon.Widgets

// Where the link under the pointer leads, shown at the bottom left of the terminal while the keys
// that open it are held, like a browser's status line. A program's hyperlink can show any text, so
// this is the place to see its real target. It moves out of the way of the link itself.
Rectangle {
    id: root

    required property TerminalView terminal

    readonly property string link: terminal.hoveredLink
    readonly property real margin: Style.spacingS
    readonly property rect linkRect: terminal.hoveredLinkRect

    function covers(atX, atY) {
        return linkRect.x < atX + width && linkRect.x + linkRect.width > atX && linkRect.y < atY + height && linkRect.y + linkRect.height > atY;
    }

    // Bottom left, else bottom right (clear of the scrollbar), else top left.
    readonly property real leftX: margin
    readonly property real rightX: parent.width - width - Style.spacingL
    readonly property real bottomY: parent.height - height - margin
    readonly property int place: !covers(leftX, bottomY) ? 0 : !covers(rightX, bottomY) ? 1 : 2

    x: place === 1 ? rightX : leftX
    y: place === 2 ? margin : bottomY
    width: Math.min(label.implicitWidth + Style.spacingS * 2, parent.width - margin - Style.spacingL)
    height: label.implicitHeight + Style.spacingXS * 2
    radius: Style.cornerRadiusXS
    color: Style.tooltipSurface
    visible: link !== ""
    z: 20

    StyledText {
        id: label

        anchors.fill: parent
        anchors.leftMargin: Style.spacingS
        anchors.rightMargin: Style.spacingS
        verticalAlignment: Text.AlignVCenter
        text: root.terminal.hoveredLinkOpenable ? root.link : I18n.tr("%1 (cannot be opened)", "link hint for a link whose kind the terminal does not open, such as ssh:").arg(root.link)
        color: Style.tooltipText
        font.pixelSize: Style.fontSizeSmall
        elide: Text.ElideMiddle
        wrapMode: Text.NoWrap
    }
}
