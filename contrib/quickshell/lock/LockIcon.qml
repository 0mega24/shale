import QtQuick
import QtQuick.Shapes
import "icons.js" as Icons

// Material Symbols path icon (lock-local copy; see ../components/Icon.qml).
Item {
    id: root
    property string name
    property real size: 20
    property color color: LockTheme.foreground
    implicitWidth: size
    implicitHeight: size
    Shape {
        preferredRendererType: Shape.CurveRenderer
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
                path: Icons.lookup(root.name)
            }
        }
    }
}
