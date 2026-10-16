import QtQuick
import QtQuick.Shapes
import QtQuick.Effects
import ".."

// Draw the bar, frame and panels together to avoid seams.
// The outer path runs counterclockwise; the inner cutout runs clockwise.
Item {
    id: root
    property var drawers: []
    readonly property real barHeight: Style.barHeight
    readonly property real frame: Style.frame
    readonly property real rounding: Style.rounding

    function roundCoordinate(v) {
        return Math.round(v * 100) / 100;
    }
    // Convert distance along the edge (u) and into the screen (v) to screen coordinates.
    function toScreenPoint(edge, u, v) {
        switch (edge) {
        case "top":
            return [u, barHeight + v];
        case "bottom":
            return [u, height - frame - v];
        case "right":
            return [width - frame - v, u];
        default:
            return [frame + v, u];
        }
    }
    function drawerPath(drawer) {
        const depth = drawer.depth, start = drawer.start, end = drawer.start + drawer.drawerLength;
        if (depth < 0.5 || drawer.drawerLength < 1)
            return "";
        const radius = Math.min(rounding, depth / 2, drawer.drawerLength / 2);
        const attachedRadius = Math.min(rounding, depth);
        // Points in edge space. `arc` describes the segment that ends at the point.
        const points = [];
        const addPoint = (u, v, arc) => points.push({
                u,
                v,
                arc
            });
        if (drawer.touchesStart) {
            addPoint(start, -1, null);
            addPoint(start, depth + attachedRadius, null);
            addPoint(start + attachedRadius, depth, {
                radius: attachedRadius,
                sweep: 1
            });
        } else {
            addPoint(start - radius, -1, null);
            addPoint(start - radius, 0, null);
            addPoint(start, radius, {
                radius,
                sweep: 1
            });
            addPoint(start, depth - radius, null);
            addPoint(start + radius, depth, {
                radius,
                sweep: 0
            });
        }
        if (drawer.touchesEnd) {
            addPoint(end - attachedRadius, depth, null);
            addPoint(end, depth + attachedRadius, {
                radius: attachedRadius,
                sweep: 1
            });
            addPoint(end, -1, null);
        } else {
            addPoint(end - radius, depth, null);
            addPoint(end, depth - radius, {
                radius,
                sweep: 0
            });
            addPoint(end, radius, null);
            addPoint(end + radius, 0, {
                radius,
                sweep: 1
            });
            addPoint(end + radius, -1, null);
        }
        // Bottom and left edges mirror the drawing. Reverse the traversal so
        // the winding stays counter-clockwise; the two sweep flips cancel.
        const mirrored = drawer.edge === "bottom" || drawer.edge === "left";
        let orderedPoints = points;
        if (mirrored) {
            orderedPoints = [];
            for (let i = points.length - 1; i >= 0; i--)
                orderedPoints.push({
                    u: points[i].u,
                    v: points[i].v,
                    arc: i + 1 < points.length ? points[i + 1].arc : null
                });
        }
        let path = "";
        orderedPoints.forEach((point, i) => {
            const [x, y] = toScreenPoint(drawer.edge, point.u, point.v);
            if (i === 0)
                path += `M ${roundCoordinate(x)} ${roundCoordinate(y)} `;
            else if (point.arc)
                path += `A ${roundCoordinate(point.arc.radius)} ${roundCoordinate(point.arc.radius)} 0 0 ${point.arc.sweep} ${roundCoordinate(x)} ${roundCoordinate(y)} `;
            else
                path += `L ${roundCoordinate(x)} ${roundCoordinate(y)} `;
        });
        return path + "Z ";
    }
    function buildPath() {
        const screenWidth = width, screenHeight = height, frameWidth = frame, top = barHeight;
        if (screenWidth <= 0 || screenHeight <= 0)
            return "";
        // Outer rectangle, counter-clockwise.
        let path = `M 0 0 L 0 ${screenHeight} L ${screenWidth} ${screenHeight} L ${screenWidth} 0 Z `;
        if (frameWidth > 0) {
            // Framed: inner hole with rounded corners, clockwise.
            const left = frameWidth, right = screenWidth - frameWidth, bottom = screenHeight - frameWidth;
            const cornerRadius = Math.min(rounding, (right - left) / 2, (bottom - top) / 2);
            path += `M ${roundCoordinate(left + cornerRadius)} ${top} L ${roundCoordinate(right - cornerRadius)} ${top} A ${cornerRadius} ${cornerRadius} 0 0 1 ${right} ${roundCoordinate(top + cornerRadius)} `;
            path += `L ${right} ${roundCoordinate(bottom - cornerRadius)} A ${cornerRadius} ${cornerRadius} 0 0 1 ${roundCoordinate(right - cornerRadius)} ${bottom} `;
            path += `L ${roundCoordinate(left + cornerRadius)} ${bottom} A ${cornerRadius} ${cornerRadius} 0 0 1 ${left} ${roundCoordinate(bottom - cornerRadius)} `;
            path += `L ${left} ${roundCoordinate(top + cornerRadius)} A ${cornerRadius} ${cornerRadius} 0 0 1 ${roundCoordinate(left + cornerRadius)} ${top} Z `;
        } else {
            path += `M 0 ${top} L ${screenWidth} ${top} L ${screenWidth} ${screenHeight} L 0 ${screenHeight} Z `;
        }
        for (const drawer of drawers)
            path += drawerPath(drawer);
        return path;
    }

    // shadowOnly: draw only the drop shadow, outside the panel shapes.
    // ShellWindow puts this on its own surface that Shale doesn't blur, so
    // the shell surface's blur mask stays exactly the panel shape.
    property bool shadowOnly: false

    Shape {
        id: shape
        anchors.fill: parent
        visible: !root.shadowOnly
        layer.enabled: true
        layer.samples: 4
        ShapePath {
            fillColor: root.shadowOnly ? "black" : Colors.background
            strokeWidth: -1
            strokeColor: "transparent"
            fillRule: ShapePath.WindingFill
            PathSvg {
                path: root.buildPath()
            }
        }
        // The panel surface fades evenly.
        opacity: root.shadowOnly ? 1 : Math.max(0.3, Math.min(1, Settings.panelOpacity))
    }
    MultiEffect {
        anchors.fill: parent
        visible: root.shadowOnly
        source: shape
        shadowEnabled: true
        shadowColor: Colors.shadow
        shadowBlur: 0.8
        blurMax: 32
        shadowVerticalOffset: 3
        // The shape spans the whole screen, so every shadow lies inside it.
        autoPaddingEnabled: false
        // Cut the shape out: only the shadow outside the panels is drawn, so
        // this surface never covers panel content whatever the stacking.
        maskEnabled: true
        maskInverted: true
        maskSource: shape
        maskThresholdMin: 0.5
        maskSpreadAtMin: 0.0
    }
}
