import QtQuick
import qs.DCommon.Common
import qs.DCommon.Widgets
import qs.Services

// Shows what is wrong in settings.json: where, and why. Comes back on every
// reload that still finds problems; disappears once the file is fine.
Rectangle {
    id: root

    property bool dismissed: false
    readonly property var problems: AppSettings.problems
    readonly property int shown: 3

    visible: problems.length > 0 && !dismissed
    height: visible ? content.implicitHeight + Style.spacingS * 2 : 0
    color: Style.errorContainer

    Connections {
        target: AppSettings
        function onProblemsReported() { root.dismissed = false; }
    }

    Column {
        id: content

        anchors.left: parent.left
        anchors.right: buttons.left
        anchors.verticalCenter: parent.verticalCenter
        anchors.leftMargin: Style.spacingL
        anchors.rightMargin: Style.spacingS
        spacing: Style.spacingXS

        StyledText {
            width: parent.width
            text: I18n.tr("Problem in %1", "config error bar").arg(AppSettings.configPath)
            color: Style.onErrorContainer
            font.weight: Font.Medium
            elide: Text.ElideMiddle
        }

        Repeater {
            model: root.problems.slice(0, root.shown)

            StyledText {
                required property string modelData

                width: parent.width
                text: modelData
                color: Style.onErrorContainer
                wrapMode: Text.Wrap
            }
        }

        StyledText {
            visible: root.problems.length > root.shown
            text: I18n.tr("and %1 more", "config error bar").arg(root.problems.length - root.shown)
            color: Style.onErrorContainer
        }
    }

    Row {
        id: buttons

        anchors.right: parent.right
        anchors.verticalCenter: parent.verticalCenter
        anchors.rightMargin: Style.spacingS
        spacing: Style.spacingXS

        DIconButton {
            iconName: "close"
            iconColor: Style.onErrorContainer
            tooltipText: I18n.tr("Dismiss", "config error bar")
            anchors.verticalCenter: parent.verticalCenter
            onClicked: root.dismissed = true
        }
    }
}
