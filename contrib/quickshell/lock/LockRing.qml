pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Shapes

// Reuse six highlights as keys are pressed. The ring does not show password length.
Item {
    id: root
    property bool hasInput: false
    property bool busy: false
    property bool failed: false
    property real thickness: 7
    readonly property real radius: width / 2 - thickness / 2 - 1
    readonly property color idle: Qt.rgba(LockTheme.surface.r, LockTheme.surface.g, LockTheme.surface.b, 0.75)
    readonly property color typing: Qt.rgba(LockTheme.accent.r, LockTheme.accent.g, LockTheme.accent.b, 0.3)
    implicitWidth: 156
    implicitHeight: 156

    property int next: 0
    function hit(kind) {
        const seg = pool.itemAt(next);
        next = (next + 1) % pool.count;
        if (!seg)
            return;
        seg.start = Math.random() * 360;
        seg.kind = kind;
        seg.flash.restart();
    }
    function fail() {
        failFlash.restart();
    }

    Shape {
        anchors.fill: parent
        preferredRendererType: Shape.CurveRenderer
        ShapePath {
            fillColor: "transparent"
            strokeColor: root.hasInput ? root.typing : root.idle
            Behavior on strokeColor {
                ColorAnimation {
                    duration: 250
                }
            }
            strokeWidth: root.thickness
            PathAngleArc {
                centerX: root.width / 2
                centerY: root.height / 2
                radiusX: root.radius
                radiusY: root.radius
                startAngle: 0
                sweepAngle: 360
            }
        }
    }

    Repeater {
        id: pool
        model: 6
        Shape {
            id: seg
            required property int index
            property real start: 0
            property string kind: "key"
            property alias flash: flashAnim
            anchors.fill: parent
            preferredRendererType: Shape.CurveRenderer
            opacity: 0
            ShapePath {
                fillColor: "transparent"
                strokeColor: seg.kind === "back" ? LockTheme.red : LockTheme.accent
                strokeWidth: root.thickness
                capStyle: ShapePath.RoundCap
                PathAngleArc {
                    centerX: root.width / 2
                    centerY: root.height / 2
                    radiusX: root.radius
                    radiusY: root.radius
                    startAngle: seg.start
                    sweepAngle: 46
                }
            }
            SequentialAnimation {
                id: flashAnim
                PropertyAction {
                    target: seg
                    property: "opacity"
                    value: 1
                }
                PauseAnimation {
                    duration: 120
                }
                NumberAnimation {
                    target: seg
                    property: "opacity"
                    to: 0
                    duration: 520
                    easing.type: Easing.OutCubic
                }
            }
        }
    }

    Shape {
        anchors.fill: parent
        preferredRendererType: Shape.CurveRenderer
        opacity: root.busy ? 1 : 0
        Behavior on opacity {
            NumberAnimation {
                duration: 200
            }
        }
        RotationAnimation on rotation {
            running: root.busy
            from: 0
            to: 360
            duration: 1000
            loops: Animation.Infinite
        }
        ShapePath {
            fillColor: "transparent"
            strokeColor: LockTheme.accent
            strokeWidth: root.thickness
            capStyle: ShapePath.RoundCap
            PathAngleArc {
                centerX: root.width / 2
                centerY: root.height / 2
                radiusX: root.radius
                radiusY: root.radius
                startAngle: 0
                sweepAngle: 290
            }
        }
    }

    Shape {
        id: failRing
        anchors.fill: parent
        preferredRendererType: Shape.CurveRenderer
        opacity: 0
        ShapePath {
            fillColor: "transparent"
            strokeColor: LockTheme.red
            strokeWidth: root.thickness
            PathAngleArc {
                centerX: root.width / 2
                centerY: root.height / 2
                radiusX: root.radius
                radiusY: root.radius
                startAngle: 0
                sweepAngle: 360
            }
        }
        SequentialAnimation {
            id: failFlash
            NumberAnimation {
                target: failRing
                property: "opacity"
                to: 1
                duration: 90
            }
            PauseAnimation {
                duration: 450
            }
            NumberAnimation {
                target: failRing
                property: "opacity"
                to: 0
                duration: 600
            }
        }
    }
}
