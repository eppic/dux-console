import QtQuick
import qs.DCommon.Common
import qs.DCommon.Settings
import qs.DCommon.Widgets
import qs.Services

// A setting to type in: a text, or a whole number with `numeric`. Saved with Enter and on leaving the field.
SettingsRow {
    id: root

    property alias placeholderText: field.placeholderText
    property bool numeric: false
    property int minimum: 0
    property int maximum: 0
    property string unit: ""

    readonly property string saved: String(AppSettings.values[settingKey] ?? "")

    function commit() {
        const text = field.text.trim();
        if (text === saved)
            return;
        const value = numeric ? Math.max(minimum, Math.min(maximum, parseInt(text))) : text;
        if (!Number.isNaN(value))
            AppSettings.set(settingKey, value);
        field.text = saved;
    }

    onSavedChanged: field.text = saved
    // The page goes away with the window or another category.
    Component.onDestruction: commit()

    DTextField {
        id: field

        anchors.verticalCenter: parent.verticalCenter
        width: root.numeric ? Style.spacingXL * 5 : Math.min(Style.spacingXL * 13, root.width - root.paddingH * 2)
        backgroundColor: SettingsMetrics.controlSurface
        text: root.saved
        validator: root.numeric ? digits : null
        Accessible.name: root.title
        Accessible.description: root.subtitle
        onEditingFinished: root.commit()
    }

    StyledText {
        anchors.verticalCenter: parent.verticalCenter
        visible: root.unit !== ""
        text: root.unit
        color: Style.surfaceVariantText
        font.pixelSize: Style.fontSizeSmall
    }

    RegularExpressionValidator {
        id: digits

        regularExpression: /\d*/
    }
}
