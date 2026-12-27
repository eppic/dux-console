pragma Singleton

import QtQuick
import Quickshell
import Quickshell.Io
import qs.DCommon.Common
import "../DCommon/Common/Contrast.js" as Contrast
import "../DCommon/Common/Tonal.js" as Tonal

// Live view of the colors and fonts DankMaterialShell generates.
// Doubles as the `theme` handed to the shared Dux widgets (see shell.qml);
// anything not set here falls back to the widget library's stock values.
Singleton {
    id: root

    readonly property string cacheDir: (Quickshell.env("XDG_CACHE_HOME") || (Quickshell.env("HOME") + "/.cache")) + "/DankMaterialShell"

    // ---- raw data -------------------------------------------------------
    property var data: ({})
    property var typography: ({})

    readonly property bool dark: (data.mode ?? "dark") !== "light"
    readonly property string modeKey: dark ? "dark" : "light"
    readonly property var roles: (data.colors ?? {})[modeKey] ?? ({})

    // Style calls the theme's springPreset() once a theme is set; same values as the Dux default.
    function springPreset(name) {
        const specs = {
            "fastSpatial": [800, 33.9],
            "defaultSpatial": [380, 31.2],
            "slowSpatial": [200, 22.6],
            "fastEffects": [3800, 123.3],
            "defaultEffects": [1600, 80],
            "slowEffects": [800, 56.6]
        };
        const spec = specs[name] ?? specs.defaultSpatial;
        return {
            "stiffness": spec[0],
            "damping": spec[1],
            "mass": 1
        };
    }

    function role(name, fallback) {
        return roles[name] ?? fallback;
    }

    // ---- terminal colors ------------------------------------------------
    readonly property color terminalBackground: role("background", dark ? "#0a0f10" : "#f3f7f8")
    readonly property color terminalForeground: role("on_background", dark ? "#ebeef0" : "#202323")
    readonly property color terminalCursor: role("primary", "#7ad6ee")
    readonly property color terminalSelection: role("primary_container", "#4eadc3")
    readonly property color terminalSelectionText: role("on_primary_container", terminalForeground)
    // Search matches in tertiary, apart from the selection: the current one in full, the others
    // as a tint over the background, so the current one is easy to spot.
    readonly property color terminalCurrentMatch: role("tertiary_container", "#633b48")
    readonly property color terminalCurrentMatchText: role("on_tertiary_container", "#ffd8e4")
    readonly property color terminalMatch: Qt.tint(terminalBackground, Qt.alpha(terminalCurrentMatch, 0.35))
    readonly property color terminalMatchText: terminalForeground
    // 16 ANSI colors from dank16
    readonly property var ansi: {
        const d16 = data.dank16 ?? ({});
        const out = [];
        for (let i = 0; i < 16; i++) {
            const c = d16["color" + i];
            out.push(c ? (c[modeKey] ?? c["default"]) : root._fallback[i]);
        }
        return out;
    }

    // ---- fonts ----------------------------------------------------------
    readonly property string monoFontFamily: typography.monoFontFamily ?? "monospace"
    readonly property string fontFamily: (typography.fontFamily ?? "") !== "" ? typography.fontFamily : Fonts.sans
    readonly property real fontScale: typography.fontScale ?? 1

    // ---- theme for the shared widgets (Style.theme) ---------------------
    // Note: on<Role> properties cannot get a value where they are declared: QML parses that as a
    // signal handler, and they read back as black. Style derives most of them from surfaceText,
    // primaryText, ...; the ones it cannot derive are set by the Bindings.
    property color onPrimaryContainer
    property color onSecondaryContainer
    property color onTertiaryContainer
    property color onErrorContainer
    readonly property list<QtObject> roleBindings: [
        Binding {
            target: root
            property: "onPrimaryContainer"
            value: Contrast.readableOn(root.primaryContainer, [Qt.color(root.role("on_primary_container", "#eaddff")), root.surfaceText, root.surface])
        },
        Binding {
            target: root
            property: "onSecondaryContainer"
            value: root.role("on_secondary_container", root.dark ? "#e8def8" : "#4a4458")
        },
        Binding {
            target: root
            property: "onTertiaryContainer"
            value: root.role("on_tertiary_container", root.dark ? "#ffd8e4" : "#633b48")
        },
        Binding {
            target: root
            property: "onErrorContainer"
            value: root.role("on_error_container", root.dark ? "#f9dedc" : "#8c1d18")
        }
    ]
    readonly property color surface: role("surface", "#141218")
    readonly property color background: role("background", "#141218")
    readonly property color surfaceText: role("on_surface", "#e6e0e9")
    readonly property color surfaceVariant: role("surface_variant", "#49454f")
    readonly property color surfaceVariantText: role("on_surface_variant", "#cac4d0")
    readonly property color surfaceDim: role("surface_dim", surface)
    readonly property color surfaceBright: role("surface_bright", surface)
    readonly property color surfaceContainer: role("surface_container", surface)
    readonly property color surfaceContainerLow: role("surface_container_low", surface)
    readonly property color surfaceContainerLowest: role("surface_container_lowest", surface)
    readonly property color surfaceContainerHigh: role("surface_container_high", surface)
    readonly property color surfaceContainerHighest: role("surface_container_highest", surface)
    readonly property color surfaceTint: role("surface_tint", primary)
    readonly property color primary: role("primary", "#d0bcff")
    readonly property color primaryText: role("on_primary", "#381e72")
    // Softer than the shell's own, as in the other Dux apps.
    readonly property color primaryContainer: Tonal.softContainer(primary, surfaceContainer, Tonal.defaultTint(surfaceContainer))
    readonly property color secondary: role("secondary", "#ccc2dc")
    readonly property color secondaryContainer: role("secondary_container", "#4a4458")
    readonly property color tertiary: role("tertiary", "#efb8c8")
    readonly property color tertiaryContainer: role("tertiary_container", "#633b48")
    readonly property color error: role("error", "#f2b8b5")
    readonly property color errorContainer: role("error_container", "#8c1d18")
    readonly property color outline: role("outline", "#938f99")
    readonly property color outlineVariant: role("outline_variant", "#49454f")
    readonly property color inverseSurface: role("inverse_surface", "#e6e0e9")
    readonly property color inverseOnSurface: role("inverse_on_surface", "#322f35")
    // The active tab is drawn in the card color; making that the terminal background lets
    // the tab run into the terminal without a seam. Opaque, so it matches exactly.
    readonly property color cardSurface: terminalBackground
    readonly property real floatingWindowForegroundAlpha: 1
    // Tab row behind the tabs: a step lighter than the terminal.
    readonly property color tabBand: role("surface_container", Qt.lighter(terminalBackground, 1.3))
    readonly property bool isLightMode: !dark
    readonly property bool lightSurfaces: !dark
    readonly property string monoFont: monoFontFamily

    // ---- loading --------------------------------------------------------
    function parse(text, fallback) {
        try {
            return JSON.parse(text);
        } catch (e) {
            return fallback;
        }
    }

    FileView {
        path: root.cacheDir + "/dms-colors.json"
        watchChanges: true
        onFileChanged: reload()
        onLoaded: root.data = root.parse(text(), root.data)
    }

    FileView {
        path: root.cacheDir + "/dms-typography.json"
        watchChanges: true
        onFileChanged: reload()
        onLoaded: root.typography = root.parse(text(), root.typography)
    }

    // Plain xterm-ish palette, only used when dank16 is missing.
    readonly property var _fallback: ["#000000", "#cd3131", "#0dbc79", "#e5e510", "#2472c8", "#bc3fbc", "#11a8cd", "#e5e5e5", "#666666", "#f14c4c", "#23d18b", "#f5f543", "#3b8eea", "#d670d6", "#29b8db", "#ffffff"]
}
