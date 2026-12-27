pragma ComponentBehavior: Bound

import QtQuick
import qs.DCommon.Common
import qs.DCommon.Widgets
import qs.Services

// Waits for a key combination and gives it to an action. Saves at once, unless another action has
// the key or programs need it: then it asks first.
DDialog {
    id: root

    property string action: ""
    property int index: -1
    property string sequence: "" // pressed, waiting for an answer
    property string held: ""     // modifiers that are down
    property string refused: ""  // a key that cannot be used
    readonly property bool asking: sequence !== ""
    property var others: []      // actions that have the pressed key; stays while the dialog fades out

    signal finished

    function show(forAction, atIndex) {
        action = forAction;
        index = atIndex;
        listen();
        opened = true;
        // After the key or click that opened the dialog is through.
        Qt.callLater(() => recorder.forceActiveFocus());
    }

    function listen() {
        sequence = "";
        others = [];
        held = "";
        refused = "";
    }

    function save() {
        Shortcuts.assign(action, index, sequence);
        opened = false;
    }

    function press(key, modifiers) {
        const text = AppSettings.keyText(key, modifiers);
        if (text === "")
            return;
        if (AppSettings.isTypingKey(key, modifiers)) {
            refused = text;
            return;
        }
        others = Shortcuts.othersWith(text, action);
        sequence = text;
        if (others.length > 0 || needsWarning(text))
            Qt.callLater(() => cancelButton.forceActiveFocus(Qt.TabFocusReason));
        else
            save();
    }

    // Shells and programs live from Ctrl and a letter: Ctrl+C, Ctrl+D, Ctrl+R ...
    function needsWarning(text) {
        return /^Ctrl\+[A-Z]$/.test(text) && !Shortcuts.keysOf(action).includes(text);
    }

    function heldText(key, modifiers, down) {
        const names = [[Qt.ControlModifier, Qt.Key_Control, "Ctrl"], [Qt.AltModifier, Qt.Key_Alt, "Alt"], [Qt.ShiftModifier, Qt.Key_Shift, "Shift"], [Qt.MetaModifier, Qt.Key_Meta, "Meta"]];
        return names.filter(name => key === name[1] ? down : (modifiers & name[0]) !== 0).map(name => name[2]).join("+");
    }

    embedded: false
    opened: false
    acceptEnabled: false
    title: Shortcuts.nameOf(action)
    supportingText: {
        if (others.length > 0)
            return I18n.tr("%1 already has this key. Replacing it takes the key away there.", "shortcut dialog, %1 is the name of another shortcut").arg(others.map(other => Shortcuts.nameOf(other)).join(", "));
        if (asking)
            return I18n.tr("Shells and programs use Ctrl with a letter, for example Ctrl+C to stop a command. They will no longer get this key.", "shortcut dialog");
        if (refused !== "")
            return I18n.tr("%1 is needed for typing. Add Ctrl or Alt, or use a function key.", "shortcut dialog, %1 is a key").arg(refused);
        return I18n.tr("Press the new key combination. Esc cancels.", "shortcut dialog");
    }
    onRejected: opened = false
    onOpenedChanged: {
        if (!opened)
            finished();
    }

    Rectangle {
        id: recorder

        width: parent.width
        height: Style.buttonHeightM + Style.spacingL * 2
        radius: Style.cornerRadiusM
        color: Style.surfaceContainerHigh
        border.width: activeFocus ? Style.focusRingWidth : 0
        border.color: Style.focusRingColor

        // Before the window's own shortcuts, and before Tab moves the focus.
        Keys.onShortcutOverride: event => event.accepted = true
        Keys.onPressed: event => {
            event.accepted = true;
            if (event.isAutoRepeat || root.asking)
                return;
            if (event.key === Qt.Key_Escape && event.modifiers === Qt.NoModifier) {
                root.opened = false;
                return;
            }
            root.held = root.heldText(event.key, event.modifiers, true);
            root.press(event.key, event.modifiers);
        }
        Keys.onReleased: event => {
            event.accepted = true;
            root.held = root.heldText(event.key, event.modifiers, false);
        }
        onActiveFocusChanged: root.held = ""

        TapHandler {
            onTapped: {
                root.listen();
                recorder.forceActiveFocus();
            }
        }

        Row {
            anchors.centerIn: parent
            spacing: Style.spacingXS

            Repeater {
                model: root.asking ? Shortcuts.caps(root.sequence) : root.held === "" ? [] : root.held.split("+").concat("…")

                DKeycap {
                    required property string modelData

                    text: modelData
                }
            }

            StyledText {
                visible: !root.asking && root.held === ""
                text: I18n.tr("Waiting for a key…", "shortcut dialog")
                color: Style.surfaceVariantText
            }
        }
    }

    actions: [
        DButton {
            id: cancelButton

            text: I18n.tr("Cancel", "dialog button to cancel")
            variant: "text"
            KeyNavigation.right: confirmButton
            onClicked: root.opened = false
        },
        DButton {
            id: confirmButton

            visible: root.asking
            text: root.others.length > 0 ? I18n.tr("Replace", "dialog button, takes a key from another shortcut") : I18n.tr("Use Anyway", "dialog button, takes a key that programs use")
            variant: "tonal"
            KeyNavigation.left: cancelButton
            onClicked: root.save()
        }
    ]
}
