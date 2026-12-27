//@ pragma Env QT_WAYLAND_DISABLE_WINDOWDECORATION=1
//@ pragma Env QSG_RENDER_LOOP=threaded
//@ pragma Env QT_QUICK_CONTROLS_STYLE=Material
//@ pragma UseQApplication
//@ pragma AppId io.github.eppic.starch-console
//@ pragma RenderControl

import QtQuick
import Quickshell
import qs.DCommon.Common
import qs.Modules
import qs.Services

ShellRoot {
    Component.onCompleted: {
        Style.theme = DmsColors;
        Style.settings = AppSettings;
    }

    MainWindow {}
}
