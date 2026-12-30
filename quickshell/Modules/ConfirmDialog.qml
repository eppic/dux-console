pragma ComponentBehavior: Bound

import QtQuick
import qs.DCommon.Common
import qs.DCommon.Widgets

// Asks before something is done, with a list of what it is about. Cancel has the keyboard at first.
DDialog {
    id: root

    property var confirmHandler: null
    property var lines: []
    property string confirmText
    property bool danger: false

    signal finished

    function ask(confirm) {
        confirmHandler = confirm;
        opened = true;
        cancelButton.forceActiveFocus(Qt.TabFocusReason);
    }

    function confirm() {
        const handler = confirmHandler;
        cancel();
        handler?.();
    }

    function cancel() {
        confirmHandler = null;
        opened = false;
    }

    anchors.fill: parent
    z: 2000
    embedded: false
    opened: false
    // Enter acts on the focused button, which starts out as Cancel.
    acceptEnabled: false
    onRejected: cancel()
    onOpenedChanged: {
        if (!opened)
            finished();
    }

    Rectangle {
        width: parent.width
        height: commandList.implicitHeight + Style.spacingM * 2
        visible: root.lines.length > 0
        radius: Style.cornerRadiusM
        color: Style.surfaceContainerHigh

        Column {
            id: commandList

            anchors.left: parent.left
            anchors.right: parent.right
            anchors.top: parent.top
            anchors.margins: Style.spacingM
            spacing: Style.spacingXS

            Repeater {
                model: root.lines

                StyledText {
                    required property string modelData

                    width: commandList.width
                    text: modelData
                    textFormat: Text.PlainText
                    elide: Text.ElideRight
                    font.family: Style.monoFontFamily
                    font.pixelSize: Style.fontSizeMedium
                    color: Style.onSurface
                }
            }
        }
    }

    actions: [
        DButton {
            id: cancelButton

            width: (root.actionWidth - Style.spacingS) / 2
            maximumWidth: width
            text: I18n.tr("Cancel", "dialog button to cancel")
            variant: "tonal"
            KeyNavigation.right: confirmButton
            KeyNavigation.tab: confirmButton
            onClicked: root.cancel()
        },
        DButton {
            id: confirmButton

            width: (root.actionWidth - Style.spacingS) / 2
            maximumWidth: width
            text: root.confirmText
            variant: "tonal"
            danger: root.danger
            KeyNavigation.left: cancelButton
            KeyNavigation.backtab: cancelButton
            onClicked: root.confirm()
        }
    ]
}
