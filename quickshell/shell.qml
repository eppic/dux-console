//@ pragma Env QT_WAYLAND_DISABLE_WINDOWDECORATION=1
//@ pragma Env QSG_RENDER_LOOP=threaded
//@ pragma Env QT_QUICK_CONTROLS_STYLE=Material
//@ pragma UseQApplication
//@ pragma AppId io.github.eppic.dux-console
//@ pragma RenderControl
//@ pragma DiskCache

import QtQuick
import Quickshell
import qs.DCommon.Common
import qs.Modules
import qs.Services

ShellRoot {
    Component.onCompleted: {
        // A reload ends every program in the tabs, and a package update would trigger one.
        const hotReload = Quickshell.env("DUX_CONSOLE_ENABLE_HOTRELOAD");
        Quickshell.watchFiles = hotReload === "1" || hotReload === "true";
        Style.theme = DmsColors;
        Style.settings = AppSettings;
    }

    MainWindow {}
}
