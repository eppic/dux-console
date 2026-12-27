pragma ComponentBehavior: Bound

import QtQuick
import qs.DCommon.Common
import qs.DCommon.Widgets
import qs.Services

// One key combination of a shortcut: a click changes it, the "×" (or Delete) takes it away.
// The outline holds both together, apart from the row's "+".
Rectangle {
    id: root

    required property string sequence
    property string actionName: ""
    readonly property Item button: keyButton

    signal editRequested
    signal removeRequested

    implicitWidth: content.implicitWidth + Style.spacingXXS * 2
    implicitHeight: content.implicitHeight + Style.spacingXXS * 2
    radius: Style.cornerRadiusM
    color: "transparent"
    border.width: 1
    border.color: Style.withAlpha(Style.outline, 0.5)

    Row {
        id: content

        anchors.centerIn: parent

        StyledButton {
            id: keyButton

            anchors.verticalCenter: parent.verticalCenter
            implicitWidth: caps.implicitWidth + Style.spacingXS * 2
            implicitHeight: caps.implicitHeight + Style.spacingXS * 2
            focusPolicy: Qt.StrongFocus
            Accessible.name: `${root.actionName}, ${root.sequence}`
            Keys.onDeletePressed: root.removeRequested()
            onClicked: root.editRequested()

            HoverHandler {
                cursorShape: Qt.PointingHandCursor
            }

            background: Rectangle {
                radius: Style.cornerRadiusS
                color: Style.withAlpha(Style.surfaceText, keyButton.down ? Style.stateLayerPressed : keyButton.hovered ? Style.stateLayerHover : 0)
                border.width: keyButton.visualFocus ? Style.focusRingWidth : 0
                border.color: Style.focusRingColor
            }

            contentItem: Item {
                Row {
                    id: caps

                    anchors.centerIn: parent
                    spacing: Style.spacingXXS

                    Repeater {
                        model: Shortcuts.caps(root.sequence)

                        DKeycap {
                            required property string modelData

                            text: modelData
                        }
                    }
                }
            }
        }

        DActionButton {
            anchors.verticalCenter: parent.verticalCenter
            iconName: "close"
            iconSize: Style.iconSizeSmall - 2
            buttonSize: Style.buttonHeightXXS
            tooltipText: I18n.tr("Remove", "tooltip of the button that takes a key away from a shortcut")
            Accessible.name: `${tooltipText}, ${root.actionName}, ${root.sequence}`
            onClicked: root.removeRequested()
        }
    }
}
