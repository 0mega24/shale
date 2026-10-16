import QtQuick
import Quickshell

ShellRoot {
    // A compile check run with this exact directory as the config root.
    // No WlSessionLock or PAM context is instantiated here.
    Timer {
        interval: 1
        running: true
        onTriggered: {
            const component = Qt.createComponent(Qt.resolvedUrl("shell.qml"));
            if (component.status !== Component.Ready) {
                console.error(component.errorString());
                Qt.exit(1);
            } else {
                console.log("Lock configuration loads from its own config root");
                Qt.quit();
            }
        }
    }
}
