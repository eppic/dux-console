import qs.DCommon.Common

// Asks before text is pasted that could run commands on its own, and shows how it starts.
ConfirmDialog {
    readonly property int shownLines: 8

    // Control characters as their symbols, and no marks that turn the reading direction around:
    // what is hidden in the text has to be seen here.
    function visibleText(line) {
        return line.slice(0, 300).replace(/\t/g, "    ").replace(/[\u0000-\u001f]/g, c => String.fromCharCode(0x2400 + c.charCodeAt(0))).replace(/[\u007f-\u009f\u200b-\u200f\u202a-\u202e\u2066-\u2069]/g, "\ufffd");
    }

    function show(text, confirm) {
        const all = text.replace(/(\r\n|\r|\n)$/, "").split(/\r\n|\r|\n/);
        const list = all.slice(0, shownLines).map(visibleText);
        if (all.length > shownLines)
            list.push("… " + I18n.tr("Lines in total: %1", "paste confirmation, below the first lines of the text").arg(all.length));
        lines = list;
        ask(confirm);
    }

    title: I18n.tr("Paste This Text?", "paste confirmation title")
    supportingText: I18n.tr("It could run commands right away, before you press Enter.", "paste confirmation")
    confirmText: I18n.tr("Paste", "button that pastes the text after all")
}
