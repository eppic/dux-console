pragma ComponentBehavior: Bound

import QtQuick
import qs.DCommon.Common
import qs.DCommon.Settings
import qs.DCommon.Widgets
import qs.Services

// Every shortcut with its keys, filtered while typing.
SettingsPage {
    id: root

    readonly property string query: search.text.trim().toLowerCase()
    readonly property var sections: Shortcuts.groups.map(group => ({
                "label": group.label,
                "entries": group.entries.filter(entry => matches(entry, group.label))
            })).filter(section => section.entries.length > 0)

    function matches(entry, group) {
        return query === "" || `${group} ${entry[1]} ${keysOf(entry[0]).join(" ")}`.toLowerCase().includes(query);
    }

    function keysOf(action) {
        return AppSettings.keybinds[action] ?? [];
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
                    readonly property var sequences: root.keysOf(modelData[0])

                    title: modelData[1]
                    keywords: `${sequences.join(" ")} ${card.modelData.label}`
                    paddingV: Style.spacingS
                    minHeight: Style.buttonHeightS + Style.spacingS

                    StyledText {
                        anchors.verticalCenter: parent.verticalCenter
                        visible: row.sequences.length === 0
                        text: I18n.tr("Not set", "shortcut without a key")
                        color: Style.surfaceVariantText
                        font.pixelSize: Style.fontSizeSmall
                    }

                    Repeater {
                        model: row.sequences

                        Row {
                            id: sequence

                            required property string modelData
                            required property int index

                            spacing: Style.spacingXXS

                            StyledText {
                                anchors.verticalCenter: parent.verticalCenter
                                visible: sequence.index > 0
                                text: "/"
                                color: Style.surfaceVariantText
                                font.pixelSize: Style.fontSizeSmall
                                rightPadding: Style.spacingXS
                            }

                            Repeater {
                                model: Shortcuts.caps(sequence.modelData)

                                DKeycap {
                                    required property string modelData

                                    text: modelData
                                }
                            }
                        }
                    }
                }
            }
        }
    }
}
