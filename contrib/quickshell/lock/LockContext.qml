import QtQuick
import Quickshell.Services.Pam

QtObject {
    id: root
    signal unlocked
    // Fires on every failed attempt (the status text alone may not change).
    signal failed
    property string status: "Enter your password to unlock"
    property string pendingResponse: ""
    property bool pending: false
    readonly property bool busy: pam.active
    readonly property bool responseRequired: pam.responseRequired
    readonly property bool responseVisible: pam.responseVisible
    function begin() {
        if (!pam.active && !pam.start())
            status = "Could not start authentication";
    }
    function submit(value) {
        if (pam.responseRequired)
            pam.respond(value);
        else if (!pam.active) {
            pendingResponse = value;
            pending = true;
            if (!pam.start()) {
                pendingResponse = "";
                pending = false;
                status = "Could not start authentication";
            }
        }
    }
    function cancel() {
        pendingResponse = "";
        pending = false;
        if (pam.active)
            pam.abort();
        status = "Enter your password to unlock";
    }
    property PamContext pam: PamContext {
        config: "quickshell"
        configDirectory: Qt.resolvedUrl("pam").toString().replace("file://", "")
        // PamContext uses the current process user by default.
        onCompleted: result => {
            root.pendingResponse = "";
            root.pending = false;
            if (result === PamResult.Success)
                root.unlocked();
            else if (result !== PamResult.Error) {
                root.status = "Authentication failed. Try again.";
                root.failed();
            }
        }
        onError: error => {
            root.pendingResponse = "";
            root.pending = false;
            root.status = "Authentication error: " + PamError.toString(error);
            root.failed();
        }
        onResponseRequiredChanged: {
            if (responseRequired && root.pending) {
                const response = root.pendingResponse;
                root.pendingResponse = "";
                root.pending = false;
                respond(response);
            }
        }
        onPamMessage: root.status = message || "Password"
    }
}
