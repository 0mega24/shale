import QtQuick
import Quickshell

ShellRoot {
    LockBackdrop {
        id: backdrop
    }
    QtObject {
        id: previewContext
        property bool busy: false
        property bool responseRequired: true
        property bool responseVisible: false
        property string status: "Preview only · no authentication or session lock"
        function submit(value) {
            status = "Use shellctl lock to lock your actual session";
        }
        function cancel() {
            status = "Preview only · close this window to exit";
        }
    }
    FloatingWindow {
        id: window
        visible: backdrop.ready
        implicitWidth: 1100
        implicitHeight: 720
        title: "Quickshell lock screen preview"
        onVisibleChanged: {
            if (!visible && backdrop.ready)
                Qt.quit();
        }
        LockSurface {
            anchors.fill: parent
            context: previewContext
            preview: true
            snapshot: window.screen ? (backdrop.snapshots[window.screen.name] || "") : ""
        }
    }
}
