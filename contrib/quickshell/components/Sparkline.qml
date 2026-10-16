import QtQuick
import QtQuick.Shapes
import ".."

// Scrolling line graph of the last `capacity` samples. New samples slide in
// from the right over one sample interval instead of jumping, and the
// vertical scale is fixed at `max` (it only grows if a sample exceeds it),
// so the line never rescales between updates.
Item {
    id: root
    property var values: []
    property real max: 100
    property int capacity: 30
    property int interval: 2000          // sampling period, for the scroll
    property color color: Colors.accent
    property real scaleMax: max
    readonly property real step: width / Math.max(1, capacity - 2)
    property real offset: 0
    clip: true

    onValuesChanged: {
        const peak = Math.max(...values, 0);
        if (peak > scaleMax)
            scaleMax = Math.ceil(peak * 1.1);
        // Start one step to the right and glide into place.
        scroll.stop();
        offset = step;
        scroll.start();
    }
    NumberAnimation {
        id: scroll
        target: root
        property: "offset"
        to: 0
        duration: root.interval
    }

    function valueY(v) {
        return height - 2 - (height - 4) * Math.min(1, v / scaleMax);
    }
    // Newest sample sits at the right edge (plus the scroll offset).
    readonly property string line: {
        const v = values, n = v.length;
        if (n < 2)
            return "";
        const right = width + offset;
        let p = "";
        for (let i = 0; i < n; i++) {
            const x = right - (n - 1 - i) * step;
            p += (i === 0 ? "M " : " L ") + x + " " + valueY(v[i]);
        }
        return p;
    }
    readonly property real firstX: width + offset - (values.length - 1) * step

    Shape {
        anchors.fill: parent
        preferredRendererType: Shape.CurveRenderer
        visible: root.values.length > 1
        ShapePath {
            strokeWidth: -1
            strokeColor: "transparent"
            fillGradient: LinearGradient {
                y1: 0
                y2: root.height
                GradientStop {
                    position: 0
                    color: Colors.alpha(root.color, 0.35)
                }
                GradientStop {
                    position: 1
                    color: Colors.alpha(root.color, 0)
                }
            }
            PathSvg {
                path: root.line ? `M ${root.firstX} ${root.height} L ${root.line.slice(2)} L ${root.width + root.offset} ${root.height} Z` : ""
            }
        }
        ShapePath {
            strokeColor: root.color
            strokeWidth: 2
            fillColor: "transparent"
            joinStyle: ShapePath.RoundJoin
            capStyle: ShapePath.RoundCap
            PathSvg {
                path: root.line
            }
        }
    }
}
