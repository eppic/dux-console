import QtQuick
import Starch.Console
import qs.DCommon.Common

// Where the link under the pointer leads, shown at the bottom left of the terminal while the keys
// that open it are held, like a browser's status line. A program's hyperlink can show any text, so
// this is the place to see its real target. It moves out of the way of the link itself.
HintPill {
    id: root

    required property TerminalView terminal

    readonly property string link: terminal.hoveredLink
    readonly property rect linkRect: terminal.hoveredLinkRect

    function covers(atX, atY) {
        return linkRect.x < atX + width && linkRect.x + linkRect.width > atX && linkRect.y < atY + height && linkRect.y + linkRect.height > atY;
    }

    // Bottom left, else bottom right, else top left.
    readonly property int place: !covers(leftX, bottomY) ? 0 : !covers(rightX, bottomY) ? 1 : 2

    x: place === 1 ? rightX : leftX
    y: place === 2 ? margin : bottomY
    visible: link !== ""
    text: terminal.hoveredLinkOpenable ? link : I18n.tr("%1 (cannot be opened)", "link hint for a link whose kind the terminal does not open, such as ssh:").arg(link)
}
