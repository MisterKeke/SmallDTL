.pragma library

var pages = [
    { id: "dashboard", name: "Dashboard", glyph: "◫", stackIndex: 0, navigationSection: "workspace", subtitle: "Your local workspace at a glance" },
    { id: "screenshots", name: "Screenshots", glyph: "▧", stackIndex: 1, navigationSection: "workspace", subtitle: "Capture and organize clipboard images" },
    { id: "clipboard-history", name: "Clipboard History", glyph: "▤", stackIndex: 6, navigationSection: "workspace", subtitle: "Find and restore copied text, images, and file references" },
    { id: "file-shelf", name: "File Shelf", glyph: "▣", stackIndex: 7, navigationSection: "workspace", subtitle: "Keep reusable file and folder references together" },
    { id: "qr-codes", name: "QR Codes", glyph: "▦", stackIndex: 8, navigationSection: "workspace", subtitle: "Generate QR codes and inspect decoded content locally" },
    { id: "hotkeys", name: "Hotkeys", glyph: "⌘", stackIndex: 3, navigationSection: "workspace", subtitle: "" },
    { id: "profiles", name: "Profiles", glyph: "◉", stackIndex: 2, navigationSection: "workspace", subtitle: "Keep shortcuts and destinations organized" },
    { id: "actions", name: "Actions", glyph: "ϟ", stackIndex: 4, navigationSection: "workspace", subtitle: "Compose ordered actions and run them from a shortcut" },
    { id: "window-arrangements", name: "Window Arrangements", glyph: "▱", stackIndex: 9, navigationSection: "workspace", subtitle: "Arrange open windows and save reusable profile layouts" },
    { id: "settings", name: "Settings", glyph: "⚙", stackIndex: 5, navigationSection: "footer", subtitle: "Tune how the application behaves" }
]

function pageByName(name) {
    return pages.find(function(page) { return page.name === name })
}

function pageById(id) {
    return pages.find(function(page) { return page.id === id })
}
