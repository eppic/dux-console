import QtQuick
import qs.DCommon.Common
import qs.DCommon.Widgets
import qs.Services

// The progress a program reports (see TerminalView.progressState). settings.json "progressBar": false
// turns it off.
DLinearProgress {
    id: root

    required property string progressState
    required property int percent

    readonly property bool shown: AppSettings.progressBar && progressState !== ""
    readonly property bool busy: progressState === "busy"

    visible: shown
    // Without motion a full line stands for "busy", and for a state that came without a percentage.
    indeterminate: busy && !Style.motionOff
    value: percent < 0 ? 1 : percent / 100
    // The accent color is for work that goes on as planned.
    color: progressState === "normal" ? Style.primary : Style.withAlpha(Style.primary, 0.55)
    trackColor: Style.withAlpha(Style.primary, 0.15) // clearly fainter than both
    thickness: 3
    gapSize: Style.spacingXXS
    showStopIndicator: false
}
