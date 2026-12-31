pragma Singleton

import Quickshell

// Icons for the kinds of places in `TerminalView.place`, the same as in the library's file browser
// where it has them.
Singleton {
    readonly property var icons: ({
            "home": "home",
            "repository": "code",
            "desktop": "desktop_windows",
            "documents": "description",
            "downloads": "download",
            "music": "music_note",
            "pictures": "image",
            "videos": "movie",
            "templates": "file_copy",
            "public": "folder_shared",
            "projects": "design_services",
            "drive": "hard_drive",
            "system": "settings"
        })

    function iconFor(place) {
        return icons[place] ?? "terminal";
    }
}
