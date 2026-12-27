# Dux Console

A minimal terminal emulator in the look of the Dux apps, for Linux and Wayland.

> **Unofficial:** this is an independent project. It is not made or endorsed by [Dux Labs](https://duxlabs.dev).
>
> **AI-generated:** a large part of the code was written with AI tools.

<picture>
  <source media="(prefers-color-scheme: light)" srcset="assets/screenshot-light.png">
  <img src="assets/screenshot-dark.png" alt="Dux Console with two tabs, showing a file list, a Git log and source code">
</picture>

With 50 % opacity and background blur:

![The same window, see-through, with a blurred wallpaper behind the text](assets/screenshot-transparent.png)

The terminal itself is [libghostty-vt](https://github.com/ghostty-org/ghostty), the engine of Ghostty. The interface is QML on [dux-qt-runtime](https://github.com/duxlabs-dev/dux-qt-runtime) with the widgets of [dux-qml-common](https://github.com/duxlabs-dev/dux-qml-common).

## Features

- Tabs that can be renamed and reordered, with a dot when a program in one rings the bell
- Search through the whole history, with regular expressions
- Colors from DankMaterialShell, or ten presets if you do not use it; light and dark
- See-through background, with blur if the compositor supports it
- Clickable links, and copying from programs over SSH (OSC 52)
- Tabs stay open when their program fails, with a button to restart it
- A settings window for every option, including the keyboard shortcuts
- Remote control from scripts

## Installation

Dux Console is developed and tested on Arch Linux with niri. There are no releases or ready-made packages yet.

### Arch Linux

`dux-qt-runtime` comes from the AUR, the rest from the official repositories:

```sh
paru -S dux-qt-runtime-git
git clone --recurse-submodules https://github.com/eppic/dux-console.git
cd dux-console/packaging/arch
makepkg -si
```

### From source

You need a C++20 compiler, CMake 3.21 or newer, pkg-config, Qt 6 (Base and Declarative), dux-qt-runtime, libghostty-vt 1.1.0 or newer, libcanberra and the Wayland client library.

```sh
git clone --recurse-submodules https://github.com/eppic/dux-console.git
cd dux-console
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
./build/starch-console
```

Started this way, it loads the interface from `quickshell/` in the checkout.

## Usage

```sh
starch-console                                  # open a window
starch-console --working-directory ~/projects   # start in a folder
starch-console -e htop                          # run a program instead of the shell
starch-console --new-tab -e htop                # the same as a tab in the last used window
```

Everything after `-e` belongs to the program. `starch-console --help` lists all options.

### Remote control

`starch-console ctl` controls an open window and answers in JSON:

```sh
starch-console ctl list-tabs
starch-console ctl new-tab --title Logs -e journalctl -f
starch-console ctl focus-tab 2
starch-console ctl rename-tab 2 Server
starch-console ctl close-tab 2
```

It talks to the window you used last. `--window PID` picks another one.

## Keyboard shortcuts

| Action | Default |
|---|---|
| New tab / new window | Ctrl+Shift+T / Ctrl+Shift+N |
| Close tab / close window | Ctrl+Shift+W / Ctrl+Shift+Q |
| Next / previous tab | Ctrl+Tab / Ctrl+Shift+Tab |
| Go to tab 1 to 9 | Alt+1 to Alt+9 |
| Copy / paste | Ctrl+Shift+C / Ctrl+Shift+V |
| Find | Ctrl+Shift+F |
| Zoom in / out / reset | Ctrl++ / Ctrl+- / Ctrl+0 |
| Full screen | F11 or Ctrl+Return |
| Settings | Ctrl+, |

To change them, open **Keyboard Shortcuts** in the ⋮ menu.

## Settings

Press Ctrl+, to open the settings. Changes apply right away and are saved in `~/.config/starch-console/settings.json`. You can also edit that file by hand; open windows pick up the changes.

## Development

Run the tests after building:

```sh
QT_QPA_PLATFORM=offscreen ctest --test-dir build --output-on-failure
```

## License

[MIT](LICENSE). dux-qml-common is included as a submodule and has its own [MIT license](https://github.com/duxlabs-dev/dux-qml-common/blob/master/LICENSE).
