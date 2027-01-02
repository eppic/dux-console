<h1><img src="data/icons/hicolor/scalable/apps/io.github.eppic.dux-console.svg" alt="" width="48" align="absmiddle"> Dux Console</h1>

A minimal terminal emulator in the look of the Dux apps, for Linux and Wayland.

<br>

> **Unofficial:** this is an independent project. It is not made or endorsed by [Dux Labs](https://duxlabs.dev).
>
> **AI-generated:** a majority of the code was written with AI tools.

<br>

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
- A minimap of the history with the matches in it, while searching or always (can be turned off)
- Images, animated ones too, from programs that use the Kitty graphics protocol, such as yazi and mpv
- Ligatures such as `->` and `!=` with fonts that have them, taken apart at the cursor (can be turned off)
- Lines, blocks and Braille graphs join without gaps in every font and at every scale
- Colors from DankMaterialShell, or ten presets if you do not use it; light and dark
- See-through background, with blur if the compositor supports it
- Drop text, files and links into the terminal
- Clickable links and file names, and copying from programs over SSH (OSC 52)
- A question before pasting text that could run commands on its own
- A lock in place of the cursor while a program asks for a password, and a notification if you look elsewhere
- Tells you when a program in another tab waits for you, is done or failed (OSC 7501)
- The progress that programs report (OSC 9;4), as a bar in the terminal or in the tab
- Jump between commands and copy the output of the last one, in bash, zsh and fish
- A notification when a long command ends while you look elsewhere, and those that programs send (OSC 9, OSC 777), also over SSH
- Tabs stay open when their program fails, with a button to restart it
- A settings window for every option, including the keyboard shortcuts
- Remote control from scripts

## Installation

Dux Console is developed and tested on Arch Linux with niri.

### Arch Linux

There is no AUR package yet. Build and install a package from the repository:

```sh
git clone --recurse-submodules https://github.com/eppic/dux-console.git
cd dux-console/packaging/arch
makepkg -si
```

To update, run this in the same folder:

```sh
git restore PKGBUILD   # makepkg writes the version into it
git pull --recurse-submodules
makepkg -si
```

### From source

Take `dux-console-<version>.tar.gz` from the [releases](https://github.com/eppic/dux-console/releases) or clone the repository. GitHub's own "Source code" archives lack a submodule and do not build.

You need a C++20 compiler, CMake 3.21 or newer, pkg-config, Qt 6 (Base and Declarative), dux-qt-runtime 0.4.90 or newer, libghostty-vt 1.1.0 or newer, libcanberra and the Wayland client library. `notify-send` (libnotify) shows a notification when the app fails to start.

```sh
git clone --recurse-submodules https://github.com/eppic/dux-console.git
cd dux-console
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
./build/dconsole
```

Started this way, it loads the interface from `quickshell/` in the checkout.

## Usage

```sh
dconsole                                  # open a window
dconsole --working-directory ~/projects   # start in a folder
dconsole -e htop                          # run a program instead of the shell
dconsole --new-tab -e htop                # the same as a tab in the last used window
```

Everything after `-e` belongs to the program. `dconsole --help` lists all options.

### Remote control

`dconsole ctl` controls an open window and answers in JSON:

```sh
dconsole ctl list-tabs
dconsole ctl new-tab --title Logs -e journalctl -f
dconsole ctl focus-tab 2
dconsole ctl rename-tab 2 Server
dconsole ctl close-tab 2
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
| Copy the output of the last command | Ctrl+Shift+L |
| Previous / next command | Ctrl+Shift+Up / Ctrl+Shift+Down |
| Find | Ctrl+Shift+F |
| Zoom in / out / reset | Ctrl++ / Ctrl+- / Ctrl+0 |
| Full screen | F11 or Ctrl+Return |
| Settings | Ctrl+, |

To change them, open **Keyboard Shortcuts** in the ⋮ menu.

## Settings

Press Ctrl+, to open the settings. Changes apply right away and are saved in `~/.config/dux/console/settings.json`. You can also edit that file by hand; open windows pick up the changes.

### Shell integration

Jumping between commands and copying the last output need marks that the shell sets around its prompts. fish 4 does this by itself. For bash and zsh, Dux Console loads a small script when it starts the shell. It does not change any of your files. This works for a shell started without options of its own; turn it off under **Terminal > Shell Integration**.

Over SSH it works if the shell on the server sets the marks itself.

## Troubleshooting

**Dux Console does not start after a system update:** a notification shows the reason. You can also run `dconsole` in another terminal to see it. If a library is missing or the interface fails to load, update Dux Console or build the package again. Your settings are kept.

## Development

Reload the interface whenever one of its files changes. This ends the programs in all tabs:

```sh
DUX_CONSOLE_ENABLE_HOTRELOAD=1 ./build/dconsole
```

Run the tests after building:

```sh
QT_QPA_PLATFORM=offscreen ctest --test-dir build --output-on-failure
```

## License

[MIT](LICENSE). dux-qml-common is included as a submodule and has its own [MIT license](https://github.com/duxlabs-dev/dux-qml-common/blob/master/LICENSE).
