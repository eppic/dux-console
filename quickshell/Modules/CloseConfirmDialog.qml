pragma ComponentBehavior: Bound

import QtQuick
import qs.DCommon.Common
import qs.DCommon.Widgets

// Asks before tabs or the window close. Lists what is still running; with nothing running
// (confirmClose "always") it only says what closing does.
DDialog {
    id: root

    property var confirmHandler: null
    property var lines: []

    signal finished

    // kind: "tab", "tabs" or "window". lines: what is running, one entry per line.
    function show(kind, runningLines, confirm) {
        const running = runningLines.length > 0;
        lines = runningLines;
        confirmHandler = confirm;
        if (kind === "window") {
            title = I18n.tr("Close Window?", "close confirmation title");
            supportingText = running ? I18n.tr("Some commands are still running. Closing this window will stop them.", "close confirmation") : I18n.tr("All terminal sessions in this window will end.", "close confirmation");
        } else if (kind === "tabs") {
            title = I18n.tr("Close Tabs?", "close confirmation title");
            supportingText = running ? I18n.tr("Some commands are still running. Closing these tabs will stop them.", "close confirmation") : I18n.tr("All terminal sessions in these tabs will end.", "close confirmation");
        } else {
            title = I18n.tr("Close Tab?", "close confirmation title");
            supportingText = running ? I18n.tr("Some commands are still running. Closing this tab will stop them.", "close confirmation") : I18n.tr("The terminal session in this tab will end.", "close confirmation");
        }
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
            KeyNavigation.right: closeButton
            KeyNavigation.tab: closeButton
            onClicked: root.cancel()
        },
        DButton {
            id: closeButton

            width: (root.actionWidth - Style.spacingS) / 2
            maximumWidth: width
            text: I18n.tr("Close", "button that closes tabs or the window")
            variant: "tonal"
            danger: true
            KeyNavigation.left: cancelButton
            KeyNavigation.backtab: cancelButton
            onClicked: root.confirm()
        }
    ]
}
