import QtQuick
import qs.DCommon.Common
import qs.DCommon.Widgets
import qs.Services

// The Dux menu in the color of the tab bar. Its own color is the one of the active tab, which here is
// the terminal background, so it would not stand out from the terminal.
DMenu {
    id: root

    // As in DMenu, but for the color (and without its segmented style).
    background: ElevationShadow {
        level: Style.elevationLevel2
        fallbackOffset: Style.spacingXS
        targetColor: DmsColors.tabBand
        targetRadius: root.containerRadius
        borderColor: Style.outlineMedium
        borderWidth: Style.layerOutlineWidth
        shadowEnabled: Style.elevationEnabled && Style.popoutElevationEnabled
    }
}
