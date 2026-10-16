import QtQuick
import QtQuick.Shapes
import ".."
import "icons.js" as Icons

// Use name: "wifi" for an SVG icon, or text for a Nerd Font character.
// Characters without an SVG mapping use the icon font.
Item {
    id: root
    property string text
    property string name
    property real size: 18
    property color color: Colors.foreground
    property bool outline: false
    readonly property string path: Icons.lookup(name || text, outline)
    implicitWidth: size
    implicitHeight: size

    Behavior on color {
        ColorAnimation {
            duration: Style.durSmall
        }
    }
    Shape {
        visible: root.path.length > 0
        preferredRendererType: Shape.CurveRenderer
        // Paths use a 0 -960 960 960 viewBox: scale to size, then shift down.
        transform: [
            Scale {
                xScale: root.size / 960
                yScale: root.size / 960
            },
            Translate {
                y: root.size
            }
        ]
        ShapePath {
            fillColor: root.color
            strokeWidth: -1
            strokeColor: "transparent"
            PathSvg {
                path: root.path
            }
        }
    }
    Text {
        anchors.centerIn: parent
        visible: root.path.length === 0
        text: root.name ? "" : root.text
        color: root.color
        font.family: Style.iconFont
        font.pixelSize: root.size
        textFormat: Text.PlainText
        renderType: Text.NativeRendering
    }
}
