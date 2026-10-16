pragma ComponentBehavior: Bound
import QtQuick
import Quickshell
import Quickshell.Wayland
import ".."

Variants {
    model: Quickshell.screens
    PanelWindow {
        id: win
        required property var modelData
        screen: modelData
        anchors {
            top: true
            bottom: true
            left: true
            right: true
        }
        exclusionMode: ExclusionMode.Ignore
        WlrLayershell.layer: WlrLayer.Background
        WlrLayershell.namespace: "quickshell-wallpaper"
        color: Colors.background
        property bool flip: false
        readonly property string source: Settings.wallpaper ? "file://" + Settings.wallpaper : ""
        onSourceChanged: {
            const next = flip ? a : b;
            next.source = source;
        }
        Component.onCompleted: a.source = source
        component Layer: Image {
            anchors.fill: parent
            fillMode: Image.PreserveAspectCrop
            asynchronous: true
            sourceSize.width: win.width
            sourceSize.height: win.height
            opacity: 0
            Behavior on opacity {
                NumberAnimation {
                    duration: 700
                    easing.type: Easing.InOutQuad
                }
            }
        }
        Layer {
            id: a
            z: win.flip ? 0 : 1
            onStatusChanged: if (status === Image.Ready) { win.flip = false; opacity = 1; b.opacity = 0; }
        }
        Layer {
            id: b
            z: win.flip ? 1 : 0
            onStatusChanged: if (status === Image.Ready) { win.flip = true; opacity = 1; a.opacity = 0; }
        }
    }
}
