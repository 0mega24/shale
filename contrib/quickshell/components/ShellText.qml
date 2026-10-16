import QtQuick
import ".."

Text {
    color: Colors.foreground
    font.family: Style.font
    font.pixelSize: Style.fontNormal
    textFormat: Text.PlainText
    wrapMode: Text.NoWrap
    elide: Text.ElideRight
    renderType: Text.NativeRendering
}
