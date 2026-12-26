import QtQuick
import qs.DCommon.Common
import qs.DCommon.Widgets

// Shown under a terminal whose program ended while the tab stays open (settings.json
// "keepTabOpen"): what happened, and running it again or closing the tab. Enter closes, too.
Rectangle {
    id: root

    required property var terminal

    readonly property bool failed: terminal.endReason !== "success"
    readonly property color textColor: failed ? Style.onErrorContainer : Style.surfaceText

    visible: terminal.ended
    height: visible ? buttons.implicitHeight + Style.spacingS * 2 : 0
    color: failed ? Style.errorContainer : Style.surfaceContainerHigh

    function message() {
        const name = terminal.endedProgram;
        switch (terminal.endReason) {
        case "success":
            return I18n.tr("%1 finished", "program end bar").arg(name);
        case "notFound":
            return I18n.tr("%1 was not found", "program end bar").arg(name);
        case "crash":
            return I18n.tr("%1 crashed (signal %2)", "program end bar").arg(name).arg(terminal.endNumber);
        case "signal":
            return I18n.tr("%1 was stopped (signal %2)", "program end bar").arg(name).arg(terminal.endNumber);
        default:
            return I18n.tr("%1 failed (code %2)", "program end bar").arg(name).arg(terminal.endNumber);
        }
    }

    StyledText {
        anchors.left: parent.left
        anchors.right: buttons.left
        anchors.verticalCenter: parent.verticalCenter
        anchors.leftMargin: Style.spacingL
        anchors.rightMargin: Style.spacingS
        text: root.visible ? root.message() : ""
        color: root.textColor
        font.weight: Font.Medium
        elide: Text.ElideMiddle
    }

    Row {
        id: buttons

        anchors.right: parent.right
        anchors.verticalCenter: parent.verticalCenter
        anchors.rightMargin: Style.spacingS
        spacing: Style.spacingXS

        DButton {
            variant: "text"
            textColor: root.textColor
            text: I18n.tr("Restart", "program end bar")
            onClicked: {
                root.terminal.restart();
                root.terminal.forceActiveFocus();
            }
        }

        DButton {
            variant: "text"
            textColor: root.textColor
            text: I18n.tr("Close", "program end bar")
            onClicked: root.terminal.dismiss()
        }
    }
}
