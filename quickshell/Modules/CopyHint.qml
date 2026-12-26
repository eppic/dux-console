import QtQuick
import qs.DCommon.Common
import qs.Services

// Says at the bottom center of the terminal that something went to the clipboard, also when a
// program put it there. settings.json "copyHint": false turns it off.
HintPill {
    id: root

    function show() {
        if (AppSettings.copyHint)
            hideTimer.restart();
    }

    x: centerX
    y: bottomY
    visible: hideTimer.running
    text: I18n.tr("Copied to clipboard", "copy hint")

    Timer {
        id: hideTimer
        interval: 1500
    }
}
