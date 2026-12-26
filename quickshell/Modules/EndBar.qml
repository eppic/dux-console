import QtQuick
import qs.DCommon.Common
import qs.DCommon.Widgets

// Shown under a terminal whose program ended while the tab stays open (settings.json
// "keepTabOpen"): what happened, and running it again or closing the tab. The terminal keeps the
// keyboard, where Enter closes, too; Tab and the arrow keys walk through the buttons, Escape,
// Up and Down go back.
Rectangle {
    id: root

    required property var terminal

    readonly property bool failed: terminal.endReason !== "success"
    readonly property color textColor: failed ? Style.onErrorContainer : Style.surfaceText

    visible: terminal.ended
    height: visible ? buttons.implicitHeight + Style.spacingS * 2 : 0
    color: failed ? Style.errorContainer : Style.surfaceContainerHigh

    function focusButton(button) {
        button.forceActiveFocus(Qt.TabFocusReason);
    }

    Connections {
        target: root.terminal
        function onEndActionsRequested(direction) { root.focusButton(direction > 0 ? restartButton : closeButton); }
    }

    Keys.onPressed: event => {
        switch (event.key) {
        case Qt.Key_Tab:
        case Qt.Key_Backtab:
        case Qt.Key_Left:
        case Qt.Key_Right:
            if (event.modifiers & (Qt.ControlModifier | Qt.AltModifier | Qt.MetaModifier))
                return;
            focusButton(restartButton.activeFocus ? closeButton : restartButton);
            break;
        case Qt.Key_Escape:
        case Qt.Key_Up:
        case Qt.Key_Down:
            terminal.forceActiveFocus();
            break;
        default:
            return;
        }
        event.accepted = true;
    }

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
            id: restartButton
            variant: "text"
            textColor: root.textColor
            focusRingColor: root.textColor
            text: I18n.tr("Restart", "program end bar")
            onClicked: {
                root.terminal.restart();
                root.terminal.forceActiveFocus();
            }
        }

        DButton {
            id: closeButton
            variant: "text"
            textColor: root.textColor
            focusRingColor: root.textColor
            text: I18n.tr("Close", "program end bar")
            onClicked: root.terminal.dismiss()
        }
    }
}
