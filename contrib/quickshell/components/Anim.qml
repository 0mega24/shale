import QtQuick
import ".."

NumberAnimation {
    duration: Style.dur
    easing.type: Easing.BezierSpline
    easing.bezierCurve: Style.emphasized
}
