pragma ComponentBehavior: Bound

import QtQuick
import qs.DCommon.Common
import qs.DCommon.Settings
import qs.DCommon.Widgets
import qs.Services

// Every shortcut with its keys, filtered while typing. A click on a key changes it.
SettingsPage {
    id: root

    readonly property string query: search.text.trim().toLowerCase()
    readonly property var sections: Shortcuts.groups.map(group => ({
                "label": group.label,
                "entries": group.entries.filter(entry => matches(entry, group.label))
            })).filter(section => section.entries.length > 0)

    function matches(entry, group) {
        return query === "" || `${group} ${entry[1]} ${Shortcuts.keysOf(entry[0]).join(" ")}`.toLowerCase().includes(query);
    }

    // Asks for a new key in place of the one at `index`, or for another one (-1).
    signal recordRequested(string action, int index)
    signal focusRequested(string action, int index)

    // The rows are made anew after a change, so the focus has to be put back.
    function focusKey(action, index) {
        Qt.callLater(() => {
            focusRequested(action, index);
            if (!root.Window.activeFocusItem?.visible || root.sections.length === 0)
                search.forceActiveFocus();
        });
    }

    function remove(action, index) {
        Shortcuts.remove(action, index);
        focusKey(action, Math.max(0, index - 1));
    }

    DSearchField {
        id: search

        width: parent.width
        placeholderText: I18n.tr("Search shortcuts", "placeholder of the shortcut search field")
    }

    StyledText {
        width: parent.width
        visible: root.sections.length === 0
        text: I18n.tr("No shortcuts match.", "empty state of the shortcut search")
        color: Style.surfaceVariantText
        font.pixelSize: Style.fontSizeMedium
        horizontalAlignment: Text.AlignHCenter
    }

    Repeater {
        model: root.sections

        SettingsCard {
            id: card

            required property var modelData

            title: modelData.label

            Repeater {
                model: card.modelData.entries

                SettingsRow {
                    id: row

                    required property var modelData
                    readonly property string action: modelData[0]
                    readonly property var sequences: Shortcuts.keysOf(action)
                    readonly property var others: {
                        const found = [];
                        for (const sequence of sequences)
                            found.push(...Shortcuts.othersWith(sequence, action).filter(other => !found.includes(other)));
                        return found;
                    }

                    title: modelData[1]
                    subtitle: others.length > 0 ? I18n.tr("Does nothing: %1 has the same key", "shortcut that clashes with another one, %1 is the other shortcut's name").arg(others.map(other => Shortcuts.nameOf(other)).join(", ")) : ""
                    subtitleColor: Style.error
                    keywords: `${sequences.join(" ")} ${card.modelData.label}`
                    paddingV: Style.spacingS
                    minHeight: Style.buttonHeightS + Style.spacingS
                    resetStore: Shortcuts
                    resetKeys: [action]

                    Connections {
                        target: root

                        function onFocusRequested(action, index) {
                            if (action === row.action)
                                (keys.itemAt(index)?.button ?? addButton).forceActiveFocus(Qt.TabFocusReason);
                        }
                    }

                    StyledText {
                        anchors.verticalCenter: parent.verticalCenter
                        visible: row.sequences.length === 0
                        text: I18n.tr("Not set", "shortcut without a key")
                        color: Style.surfaceVariantText
                        font.pixelSize: Style.fontSizeSmall
                    }

                    Repeater {
                        id: keys

                        model: row.sequences

                        KeyChip {
                            required property string modelData
                            required property int index

                            anchors.verticalCenter: parent?.verticalCenter // none while it is removed
                            sequence: modelData
                            actionName: row.title
                            onEditRequested: root.recordRequested(row.action, index)
                            onRemoveRequested: root.remove(row.action, index)
                        }
                    }

                    DActionButton {
                        id: addButton

                        anchors.verticalCenter: parent.verticalCenter
                        iconName: "add"
                        iconSize: Style.iconSizeSmall
                        buttonSize: Style.buttonHeightXXS
                        tooltipText: I18n.tr("Add a Key", "tooltip of the button that gives a shortcut another key")
                        Accessible.name: `${tooltipText}, ${row.title}`
                        onClicked: root.recordRequested(row.action, -1)
                    }
                }
            }
        }
    }
}
