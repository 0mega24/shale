pragma Singleton
import QtQuick

QtObject {
    id: root
    readonly property string theme: Settings.theme
    readonly property bool dynamic: theme === "dynamic" || theme === "dynamic-light"
    readonly property bool light: theme === "dawn" || theme === "dynamic-light"

    readonly property color seed: Settings.seedColor
    // A grey seed has no hue (hslHue is -1), so tinting it would invent one:
    // keep the whole palette neutral instead.
    readonly property bool neutral: seed.hslHue < 0 || seed.hslSaturation < 0.08
    readonly property real hue: Math.max(0, seed.hslHue)
    readonly property real sat: Math.min(0.9, Math.max(0.12, seed.hslSaturation))

    function tone(s, l) {
        return Qt.hsla(hue, neutral ? 0 : Math.min(1, s), l, 1);
    }

    readonly property var palettes: ({
            dusk: {
                background: "#1f1924",
                surface: "#2b2432",
                raised: "#382f40",
                foreground: "#eeecff",
                muted: "#aca2b8",
                accent: "#b2aac6",
                onAccent: "#1f1924",
                container: "#463d52",
                border: "#4b4056"
            },
            dawn: {
                background: "#f0edf5",
                surface: "#ffffff",
                raised: "#e7e1ef",
                foreground: "#30283b",
                muted: "#756a82",
                accent: "#7451a8",
                onAccent: "#ffffff",
                container: "#e2d4f5",
                border: "#d1c8df"
            },
            ocean: {
                background: "#141c24",
                surface: "#1d2731",
                raised: "#27333f",
                foreground: "#e4eef7",
                muted: "#9aabb9",
                accent: "#98bdd9",
                onAccent: "#10202c",
                container: "#2c4255",
                border: "#334252"
            }
        })
    readonly property var current: {
        if (theme === "dynamic")
            return {
                background: tone(sat * 0.35, 0.085),
                surface: tone(sat * 0.3, 0.125),
                raised: tone(sat * 0.28, 0.17),
                foreground: tone(sat * 0.25, 0.92),
                muted: tone(sat * 0.18, 0.7),
                accent: tone(Math.max(0.45, sat), 0.78),
                onAccent: tone(0.5, 0.15),
                container: tone(sat * 0.55, 0.26),
                border: tone(sat * 0.2, 0.24)
            };
        if (theme === "dynamic-light")
            return {
                background: tone(sat * 0.5, 0.955),
                surface: tone(sat * 0.4, 0.99),
                raised: tone(sat * 0.45, 0.905),
                foreground: tone(sat * 0.4, 0.14),
                muted: tone(sat * 0.2, 0.42),
                accent: tone(Math.max(0.45, sat), 0.4),
                onAccent: "#ffffff",
                container: tone(Math.max(0.5, sat), 0.86),
                border: tone(sat * 0.3, 0.84)
            };
        return palettes[theme] || palettes.dusk;
    }

    property color background: current.background
    property color surface: current.surface
    property color raised: current.raised
    property color foreground: current.foreground
    property color muted: current.muted
    property color accent: current.accent
    property color onAccent: current.onAccent
    property color container: current.container
    property color border: current.border
    readonly property color red: light ? "#a52c50" : "#ffa0b6"
    readonly property color green: light ? "#416c51" : "#b4c6a7"
    readonly property color yellow: light ? "#8a6a1a" : "#ecd39a"
    readonly property color shadow: Qt.rgba(0, 0, 0, light ? 0.25 : 0.55)
    readonly property color transparent: "transparent"
    // Kept for the old API and the lock.
    readonly property color white: foreground
    readonly property string font: Style.font

    function alpha(c, a) {
        return Qt.rgba(c.r, c.g, c.b, a);
    }
    function mix(a, b, t) {
        return Qt.rgba(a.r * (1 - t) + b.r * t, a.g * (1 - t) + b.g * t, a.b * (1 - t) + b.b * t, 1);
    }
}
