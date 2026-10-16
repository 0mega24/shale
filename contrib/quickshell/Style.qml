pragma Singleton
import QtQuick

QtObject {
    readonly property string font: "Adwaita Sans"
    readonly property string iconFont: "JetBrainsMono Nerd Font Propo"
    readonly property string monoFont: "JetBrainsMono Nerd Font"

    readonly property int barHeight: 40
    readonly property int frame: Settings.frame ? Settings.frameThickness : 0
    // Rounding of the screen frame's inner corners and the drawers.
    readonly property int rounding: 20
    readonly property int radiusSmall: 10
    readonly property int radius: 14
    readonly property int radiusLarge: 20
    readonly property int windowRadius: 14
    readonly property int pad: 16

    readonly property int fontSmall: 11
    readonly property int fontNormal: 13
    readonly property int fontLarge: 16
    readonly property int fontTitle: 20

    readonly property int durSmall: 180
    readonly property int dur: 350
    readonly property int durLarge: 500

    readonly property var emphasized: [0.05, 0, 2 / 15, 0.06, 1 / 6, 0.4, 5 / 24, 0.82, 0.25, 1, 1, 1]
    readonly property var emphasizedDecel: [0.05, 0.7, 0.1, 1, 1, 1]
    readonly property var standard: [0.2, 0, 0, 1, 1, 1]
    // Slight overshoot: drawers spring open and shapes settle into place.
    readonly property var spatial: [0.38, 1.21, 0.22, 1, 1, 1]
    readonly property var spatialFast: [0.42, 1.67, 0.21, 0.9, 1, 1]
}
