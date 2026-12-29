pragma ComponentBehavior: Bound

import QtQuick
import qs.DCommon.Common
import qs.DCommon.Widgets

// Names a tab by hand. An empty name hands the tab back to the shell's title.
DDialog {
    id: root

    property var submitHandler: null

    signal finished

    // submit gets the trimmed name when the user confirms.
    function show(current, shellTitle, submit) {
        field.text = current;
        field.placeholderText = shellTitle;
        submitHandler = submit;
        opened = true;
        field.forceActiveFocus();
        field.selectAll();
    }

    function submit() {
        const submitted = submitHandler;
        opened = false;
        submitHandler = null;
        submitted?.(field.text.trim());
    }

    title: I18n.tr("Rename Tab", "dialog title")
    supportingText: I18n.tr("Leave empty to show the title the shell sets.", "rename tab dialog hint")
    anchors.fill: parent
    z: 2000
    embedded: false
    opened: false
    onAccepted: submit()
    onRejected: opened = false
    onOpenedChanged: {
        if (!opened)
            finished();
    }

    DTextField {
        id: field

        width: parent.width
        onAccepted: root.submit()
    }

    actions: [
        DButton {
            text: I18n.tr("Cancel", "dialog button to cancel")
            variant: "text"
            onClicked: root.opened = false
        },
        DButton {
            text: I18n.tr("Rename", "button that renames a tab")
            onClicked: root.submit()
        }
    ]
}
