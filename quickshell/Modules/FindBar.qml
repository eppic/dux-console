pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Layouts
import Dux.Console
import qs.DCommon.Common
import qs.DCommon.Widgets
import qs.Services

// Find in a terminal's history and screen, floating at its top right like the Dux Edit find bar.
// The terminal does the matching; this keeps the query and the options.
Item {
    id: root

    required property TerminalView terminal

    property bool opened: false
    // The field had the keyboard last, not the terminal: a closing menu gives it back there.
    property bool fieldFocused: false

    function focusField() {
        findField.forceActiveFocus();
    }

    readonly property string counterText: {
        if (findField.text === "" || terminal.searchInvalid)
            return "";
        if (terminal.searchMatchCount === 0)
            return I18n.tr("No matches", "find bar, the query matches nothing");
        return I18n.tr("%1/%2", "find bar counter, current match and total").arg(terminal.searchCurrent).arg(terminal.searchMatchCount);
    }

    // `prefill` replaces the query when not empty.
    function open(prefill) {
        if (terminal.altScreen)
            return;
        opened = true;
        if (prefill !== "")
            findField.text = prefill;
        findField.forceActiveFocus();
        findField.selectAll();
        query();
    }

    function close() {
        if (!opened)
            return;
        queryTimer.stop();
        terminal.endSearch(); // first: the text may get wider now, and would be searched again
        opened = false;
        fieldFocused = false;
        terminal.scrollOffset = 0;
        if (terminal.visible)
            terminal.forceActiveFocus();
    }

    // The Dux buttons do not check themselves.
    function toggle(button) {
        button.checked = !button.checked;
        findField.forceActiveFocus();
        query();
    }

    function query() {
        queryTimer.stop();
        if (opened)
            terminal.search(findField.text, caseButton.checked, wordButton.checked, regexButton.checked);
    }

    // To the next (older) or previous (newer) match. Without any the bar shakes.
    function step(older) {
        if (queryTimer.running) // what was typed just now counts
            query();
        if (findField.text === "")
            return;
        if (terminal.searchInvalid || terminal.searchMatchCount === 0)
            shake.shake();
        else if (older)
            terminal.findNext();
        else
            terminal.findPrevious();
    }

    // settings.json "findBarPosition": a corner, or the middle of the top or bottom edge.
    readonly property string position: AppSettings.findBarPosition
    readonly property bool atBottom: position.startsWith("bottom")
    readonly property real margin: Style.spacingS

    // The minimap and the scrollbar are at the right edge; the bar keeps clear of them there.
    readonly property real room: parent.width - terminal.reservedRight
    x: position.endsWith("Left") ? margin : position.endsWith("Center") ? (room - width) / 2 : room - width - Style.spacingL
    y: atBottom ? parent.height - height - margin : margin
    width: Math.min(room - Style.spacingL * 2, 560)
    height: pill.height
    visible: opened
    z: 10

    // Everything typed here stays here; app shortcuts still work, they are handled first.
    Keys.onPressed: event => {
        switch (event.key) {
        case Qt.Key_Escape:
            root.close();
            break;
        case Qt.Key_Return:
        case Qt.Key_Enter:
            root.step(!(event.modifiers & Qt.ShiftModifier));
            break;
        }
        event.accepted = true;
    }

    Connections {
        target: root.terminal

        function onActiveFocusChanged() {
            if (root.terminal.activeFocus)
                root.fieldFocused = false;
        }

        // Full-screen apps have no history to search.
        function onAltScreenChanged() {
            if (root.terminal.altScreen)
                root.close();
        }
    }

    Timer {
        id: queryTimer
        interval: 60
        onTriggered: root.query()
    }

    Rectangle {
        id: pill

        width: root.width
        height: Style.buttonHeightS + Style.spacingXS * 2
        radius: Style.fullRadius(width, height)
        color: Style.foregroundColor(Style.chipSurface, true)
        transform: DShake {
            id: shake
        }

        Loader {
            anchors.fill: parent
            z: -1
            active: Style.elevationEnabled
            sourceComponent: ElevationShadow {
                level: Style.elevationLevel2
                targetColor: pill.color
                targetRadius: pill.radius
            }
        }

        // Clicks and the wheel on the bar do not reach the terminal below.
        MouseArea {
            anchors.fill: parent
            acceptedButtons: Qt.AllButtons
            hoverEnabled: true
            cursorShape: Qt.ArrowCursor
            onWheel: wheel => wheel.accepted = true
        }

        RowLayout {
            anchors.fill: parent
            anchors.margins: Style.spacingXS
            spacing: 0

            DTextField {
                id: findField

                Layout.fillWidth: true
                fieldHeight: Style.buttonHeightS
                cornerRadius: Style.fullRadius(width, height)
                backgroundColor: Style.chipSurfaceNested
                leftIconName: "search"
                placeholderText: I18n.tr("Find", "find bar placeholder")
                isError: root.terminal.searchInvalid
                onTextEdited: queryTimer.restart()
                onFocusStateChanged: hasFocus => {
                    if (hasFocus)
                        root.fieldFocused = true;
                }
            }

            StyledText {
                Layout.leftMargin: Style.spacingS
                Layout.rightMargin: Style.spacingXS
                Layout.maximumWidth: root.width / 3
                visible: text !== ""
                text: root.terminal.searchInvalid ? I18n.tr("Invalid regular expression", "find bar error") : root.counterText
                color: root.terminal.searchInvalid ? Style.error : Style.onSurfaceVariant
                font.pixelSize: Style.fontSizeSmall
                elide: Text.ElideRight
                wrapMode: Text.NoWrap
            }

            DIconButton {
                id: caseButton
                iconName: "match_case"
                checkable: true
                tooltipText: I18n.tr("Match case", "find bar toggle")
                onClicked: root.toggle(caseButton)
            }

            DIconButton {
                id: wordButton
                iconName: "match_word"
                checkable: true
                tooltipText: I18n.tr("Whole word", "find bar toggle")
                onClicked: root.toggle(wordButton)
            }

            DIconButton {
                id: regexButton
                iconName: "regular_expression"
                checkable: true
                tooltipText: I18n.tr("Regular expression", "find bar toggle")
                onClicked: root.toggle(regexButton)
            }

            DIconButton {
                iconName: "keyboard_arrow_up"
                enabled: root.terminal.searchMatchCount > 0
                tooltipText: I18n.tr("Older match", "find bar button, goes up to earlier output")
                onClicked: {
                    root.terminal.findNext();
                    findField.forceActiveFocus();
                }
            }

            DIconButton {
                iconName: "keyboard_arrow_down"
                enabled: root.terminal.searchMatchCount > 0
                tooltipText: I18n.tr("Newer match", "find bar button, goes down to later output")
                onClicked: {
                    root.terminal.findPrevious();
                    findField.forceActiveFocus();
                }
            }

            DIconButton {
                iconName: "close"
                tooltipText: I18n.tr("Close", "find bar button")
                onClicked: root.close()
            }
        }
    }
}
