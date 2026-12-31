pragma Singleton

import Quickshell

// The icon of a tab: what runs in it, else where it is.
Singleton {
    // The kinds in `TerminalView.program`.
    readonly property var programs: ({
            "chatbot": "smart_toy",
            "editor": "edit_note",
            "remote": "dns",
            "monitor": "monitoring",
            "files": "folder_open",
            "fullscreen": "web_asset"
        })

    // The kinds in `TerminalView.place`, the same as in the library's file browser where it has them.
    readonly property var places: ({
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

    // Empty for none, as set in the settings.
    function iconFor(place, program) {
        if (AppSettings.programIcons && program)
            return programs[program] ?? "";
        return AppSettings.folderIcons ? places[place] ?? "terminal" : "";
    }
}
