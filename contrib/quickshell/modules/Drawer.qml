import QtQuick
import "../components"
import ".."

// Background draws the panel; this item positions and clips its contents.
Item {
    id: root
    required property string edge // top, bottom, left, right
    property bool shown: false
    property real anchorCenter: -1 // -1 centers the panel
    property real minPosition: 0
    property real maxPosition: 0
    property real edgePosition: 0
    property real contentLength: 0 // Size along the screen edge
    property real contentDepth: 0 // Size into the screen
    default property alias content: holder.data

    readonly property bool horizontal: edge === "top" || edge === "bottom"
    readonly property real targetLength: Math.min(contentLength, maxPosition - minPosition)
    // Close small gaps between the panel and the screen edge.
    readonly property real targetStart: {
        const center = anchorCenter < 0 ? (minPosition + maxPosition) / 2 : anchorCenter;
        let position = center - targetLength / 2;
        if (position < minPosition + Style.rounding * 1.5)
            position = minPosition;
        if (position + targetLength > maxPosition - Style.rounding * 1.5)
            position = maxPosition - targetLength;
        return Math.max(minPosition, position);
    }
    property real start: targetStart
    property real drawerLength: targetLength
    property real depth: shown ? contentDepth : 0
    readonly property bool touchesStart: start <= minPosition + 0.5
    readonly property bool touchesEnd: start + drawerLength >= maxPosition - 0.5
    readonly property real progress: contentDepth > 0 ? Math.min(1, depth / contentDepth) : 0

    Behavior on depth {
        Anim {
            duration: root.shown ? Style.durLarge : Style.dur
            easing.bezierCurve: root.shown ? Style.spatial : Style.emphasized
        }
    }
    // Position and length only animate while visible, so a drawer reopens
    // where it should instead of sliding from where it last closed.
    Behavior on start {
        enabled: root.depth > 1
        Anim {
            duration: Style.durLarge
            easing.bezierCurve: Style.spatial
        }
    }
    Behavior on drawerLength {
        enabled: root.depth > 1
        Anim {
            duration: Style.durLarge
            easing.bezierCurve: Style.spatial
        }
    }

    x: horizontal ? start : edge === "right" ? edgePosition - depth : edgePosition
    y: horizontal ? (edge === "top" ? edgePosition : edgePosition - depth) : start
    width: horizontal ? drawerLength : depth
    height: horizontal ? depth : drawerLength
    visible: depth > 0.5
    clip: true

    Item {
        id: holder
        width: root.horizontal ? root.contentLength : root.contentDepth
        height: root.horizontal ? root.contentDepth : root.contentLength
        x: root.horizontal ? (root.width - width) / 2 : root.edge === "right" ? 0 : root.depth - root.contentDepth
        y: root.horizontal ? (root.edge === "top" ? root.depth - root.contentDepth : 0) : (root.height - height) / 2
        opacity: Math.max(0, Math.min(1, root.progress * 1.6 - 0.4))
    }
}
