pragma Singleton
import QtQuick
import Quickshell
import Quickshell.Io

QtObject {
    id: root
    property var settings: ({})
    readonly property bool light: (settings.theme || "").includes("dawn") || (settings.theme || "").includes("light")
    // The main shell writes its resolved colors (including wallpaper-derived
    // ones) to settings.palette; fall back to the static dusk/dawn values.
    readonly property var palette: settings.palette || ({})
    readonly property color background: palette.background || (light ? "#f0edf5" : "#1f1924")
    readonly property color foreground: palette.foreground || (light ? "#30283b" : "#eeecff")
    readonly property color muted: palette.muted || (light ? "#756a82" : "#aca2b8")
    readonly property color accent: palette.accent || (settings.theme === "ocean" ? "#98bdd9" : light ? "#7451a8" : "#b2aac6")
    readonly property color border: palette.border || (light ? "#d1c8df" : "#4b4056")
    readonly property color surface: palette.surface || (light ? "#ffffff" : "#2b2432")
    readonly property color onAccent: palette.onAccent || (light ? "#ffffff" : "#1f1924")
    readonly property color red: palette.red || (light ? "#a52c50" : "#ffa0b6")
    readonly property string font: "Adwaita Sans"
    readonly property string monoFont: "JetBrainsMono Nerd Font"
    readonly property bool use24Hour: settings.use24Hour !== false
    readonly property string wallpaper: settings.wallpaper || Quickshell.env("HOME") + "/.config/assets/skyline.jpg"
    readonly property string suspendCommand: settings.suspendCommand || "loginctl suspend"
    // Read shared preferences as data. Importing QML outside this lock config
    // root can be replaced with qs-blackhole by Quickshell's config scanner.
    property FileView preferences: FileView {
        path: Qt.resolvedUrl("../settings.json").toString().replace("file://", "")
        printErrors: false
        onLoaded: {
            try {
                root.settings = JSON.parse(text());
            } catch (e) {
                console.warn("Invalid lock preferences:", e);
            }
        }
    }
}
