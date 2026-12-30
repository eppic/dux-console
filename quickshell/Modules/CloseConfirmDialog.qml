import qs.DCommon.Common

// Asks before tabs or the window close. Lists what is still running; with nothing running
// (confirmClose "always") it only says what closing does.
ConfirmDialog {
    confirmText: I18n.tr("Close", "button that closes tabs or the window")
    danger: true

    // kind: "tab", "tabs" or "window". lines: what is running, one entry per line.
    function show(kind, runningLines, confirm) {
        const running = runningLines.length > 0;
        lines = runningLines;
        if (kind === "window") {
            title = I18n.tr("Close Window?", "close confirmation title");
            supportingText = running ? I18n.tr("Some commands are still running. Closing this window will stop them.", "close confirmation") : I18n.tr("All terminal sessions in this window will end.", "close confirmation");
        } else if (kind === "tabs") {
            title = I18n.tr("Close Tabs?", "close confirmation title");
            supportingText = running ? I18n.tr("Some commands are still running. Closing these tabs will stop them.", "close confirmation") : I18n.tr("All terminal sessions in these tabs will end.", "close confirmation");
        } else {
            title = I18n.tr("Close Tab?", "close confirmation title");
            supportingText = running ? I18n.tr("Some commands are still running. Closing this tab will stop them.", "close confirmation") : I18n.tr("The terminal session in this tab will end.", "close confirmation");
        }
        ask(confirm);
    }
}
