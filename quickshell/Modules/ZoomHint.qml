import QtQuick
import qs.DCommon.Common
import qs.Services

// The zoom level at the bottom right of the terminal for a moment after it changed, looking like
// the link hint. settings.json "zoomHint": false turns it off.
HintPill {
    id: root

    required property real zoom

    function show() {
        if (AppSettings.zoomHint)
            hideTimer.restart();
    }

    x: rightX
    y: bottomY
    visible: hideTimer.running
    text: I18n.tr("Zoom %1 %", "zoom hint: the zoom level in percent of the configured font size").arg(Math.round(zoom))

    Timer {
        id: hideTimer
        interval: 1500
    }
}
