pragma Singleton

import QtQuick
import Quickshell
import Quickshell.Io
import qs.DCommon.Common
import Starch.Console
import "../DCommon/Common/Contrast.js" as Contrast
import "../DCommon/Common/StockTheme.js" as StockTheme
import "../DCommon/Common/Tonal.js" as Tonal

// Live view of the colors and fonts DankMaterialShell generates, or a preset palette of the Dux library.
// Doubles as the `theme` handed to the shared Dux widgets (see shell.qml);
// anything not set here falls back to the widget library's stock values.
Singleton {
    id: root

    readonly property string cacheDir: Quickshell.env("XDG_CACHE_HOME") || (Quickshell.env("HOME") + "/.cache")

    // ---- raw data -------------------------------------------------------
    property var data: ({})
    property var typography: ({})

    readonly property bool fromDms: AppSettings.colorSource === "auto" && data.colors !== undefined
    // Without DMS the system's setting decides.
    readonly property bool dark: {
        switch (AppSettings.theme) {
        case "light":
            return false;
        case "dark":
            return true;
        default:
            return data.mode !== undefined ? data.mode !== "light" : !SystemTheme.light;
        }
    }
    readonly property bool black: dark && AppSettings.alwaysBlack
    readonly property string modeKey: dark ? "dark" : "light"
    readonly property var preset: StockTheme.getPreset(AppSettings.preset, !dark)
    // Material roles by the names DMS uses.
    readonly property var roles: (fromDms ? data.colors[modeKey] : undefined) ?? presetRoles(preset)

    // A preset has only the main roles; the others are mixed the way the other Dux apps do it.
    function presetRoles(p) {
        const on = color => Contrast.readableOn(color, [Qt.color(p.surfaceText), Qt.color(p.surface), Qt.color("#ffffff"), Qt.color("#000000")]);
        const container = color => Contrast.mix(Qt.color(p.surfaceContainerHigh), Qt.color(color), 0.35);
        return {
            "background": p.background,
            "on_background": p.backgroundText,
            "surface": p.surface,
            "on_surface": p.surfaceText,
            "surface_variant": p.surfaceVariant,
            "on_surface_variant": p.surfaceVariantText,
            "surface_dim": dark ? p.background : p.surfaceContainer,
            "surface_bright": dark ? p.surfaceContainerHighest : p.surface,
            "surface_container_lowest": p.surface,
            "surface_container_low": Contrast.mix(Qt.color(p.surface), Qt.color(p.surfaceContainer), 0.5),
            "surface_container": p.surfaceContainer,
            "surface_container_high": p.surfaceContainerHigh,
            "surface_container_highest": p.surfaceContainerHighest,
            "surface_tint": p.surfaceTint,
            "primary": p.primary,
            "on_primary": p.primaryText,
            "primary_container": p.primaryContainer,
            "on_primary_container": on(Qt.color(p.primaryContainer)),
            "secondary": p.secondary,
            "secondary_container": container(p.secondary),
            "on_secondary_container": on(container(p.secondary)),
            "tertiary": p.secondary,
            "tertiary_container": container(p.secondary),
            "on_tertiary_container": on(container(p.secondary)),
            "error": p.error,
            "error_container": container(p.error),
            "on_error_container": on(container(p.error)),
            "outline": p.outline,
            "outline_variant": p.surfaceVariant,
            "inverse_surface": p.surfaceText,
            "inverse_on_surface": p.surface
        };
    }

    // ---- motion ---------------------------------------------------------
    // The same steps as in the other Dux apps. The springs are stretched along with the durations.
    readonly property bool motionOff: AppSettings.motionDuration === "off"
    readonly property bool reduceMotion: motionOff || AppSettings.reduceMotion
    readonly property real motionScale: ({
            "off": 0,
            "shorter": 0.5,
            "short": 0.75,
            "long": 1.5,
            "longer": 2
        })[AppSettings.motionDuration] ?? 1
    readonly property int shorterDuration: motionMs(100)
    readonly property int shortDuration: motionMs(150)
    readonly property int mediumDuration: motionMs(300)
    readonly property var expressiveDurations: ({
            "expressiveFastSpatial": motionMs(350),
            "expressiveDefaultSpatial": motionMs(500),
            "expressiveSlowSpatial": motionMs(650),
            "expressiveFastEffects": motionMs(150),
            "expressiveEffects": motionMs(200),
            "expressiveSlowEffects": motionMs(300)
        })

    function motionMs(ms) {
        return Math.round(ms * motionScale);
    }

    // Style calls the theme's springPreset() once a theme is set.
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
        const scale = motionOff ? 1 : motionScale;
        return {
            "stiffness": spec[0] / (scale * scale),
            "damping": spec[1] / scale,
            "mass": 1
        };
    }

    function role(name, fallback) {
        return roles[name] ?? fallback;
    }

    // ---- terminal colors ------------------------------------------------
    readonly property color terminalBackground: black ? "#000000" : role("background", dark ? "#0a0f10" : "#f3f7f8")
    // The windows can be see-through; panels, menus and dialogs in them stay solid.
    readonly property real windowOpacity: AppSettings.opacity / 100
    readonly property color windowBackground: Style.withAlpha(terminalBackground, windowOpacity)
    readonly property bool blurLayersActive: AppSettings.backgroundBlur && windowOpacity < 1 // asked by WindowBlur
    readonly property color terminalForeground: role("on_background", dark ? "#ebeef0" : "#202323")
    readonly property color terminalCursor: role("primary", "#7ad6ee")
    readonly property color terminalSelection: fromDms ? role("primary_container", "#4eadc3") : Contrast.mix(terminalBackground, primary, 0.35)
    readonly property color terminalSelectionText: fromDms ? role("on_primary_container", terminalForeground) : Contrast.readableOn(terminalSelection, [terminalForeground, contrastLight, contrastDark])
    // Search matches in tertiary, apart from the selection: the current one in full, the others
    // as a tint over the background, so the current one is easy to spot.
    readonly property color terminalCurrentMatch: fromDms ? role("tertiary_container", "#633b48") : preset.warning
    readonly property color terminalCurrentMatchText: fromDms ? role("on_tertiary_container", "#ffd8e4") : contrastDark
    readonly property color terminalMatch: Qt.tint(terminalBackground, Qt.alpha(terminalCurrentMatch, 0.35))
    readonly property color terminalMatchText: terminalForeground
    // 16 ANSI colors from dank16; the presets share one set, so red stays red.
    readonly property var ansi: {
        const d16 = (fromDms ? data.dank16 : undefined) ?? ({});
        const out = [];
        for (let i = 0; i < 16; i++) {
            const c = d16["color" + i];
            out.push(c ? (c[modeKey] ?? c["default"]) : root.presetAnsi[modeKey][i]);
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
    readonly property color contrastLight: "#ffffff"
    readonly property color contrastDark: "#000000"
    readonly property color surface: black ? "#000000" : role("surface", "#141218")
    readonly property color background: black ? "#000000" : role("background", "#141218")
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

    // Older versions of DMS have the folder under its long name.
    component DmsFile: FileView {
        id: file

        required property string name
        property bool oldFolder: false
        property bool found: false

        signal read(string content)

        path: `${root.cacheDir}/${oldFolder ? "DankMaterialShell" : "dms"}/${name}`
        watchChanges: true
        printErrors: false
        onFileChanged: reload()
        onLoaded: {
            found = true;
            read(text());
        }
        onLoadFailed: {
            if (!found)
                oldFolder = true;
        }
    }

    DmsFile {
        name: "dms-colors.json"
        onRead: content => root.data = root.parse(content, root.data)
    }

    DmsFile {
        name: "dms-typography.json"
        onRead: content => root.typography = root.parse(content, root.typography)
    }

    // Readable on the background of every preset, black included.
    readonly property var presetAnsi: ({
            "dark": ["#3c4048", "#ff6b70", "#7fd07f", "#e6c35c", "#6cb0ff", "#d493f0", "#5fd0d4", "#d5d8de", "#8a9099", "#ff9194", "#a2e5a0", "#f7da85", "#98c9ff", "#e5b6fa", "#8fe5e8", "#ffffff"],
            "light": ["#24272d", "#c01c28", "#1f7a33", "#8a5a00", "#1a5fb4", "#8a3aa8", "#00707c", "#5f656e", "#6d737c", "#d0242f", "#237f39", "#8f5e00", "#246bc4", "#9a45b8", "#007783", "#14161a"]
        })
}
