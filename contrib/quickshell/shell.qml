//@ pragma UseQApplication
pragma ComponentBehavior: Bound
import QtQuick
import Quickshell
import Quickshell.Io
import Quickshell.Wayland
import Quickshell.Services.Polkit
import "services"
import "components"
import "modules"

ShellRoot {
    id: root
    // Referencing these services starts them with the shell.
    Component.onCompleted: {
        Notifs.count;
        Audio.volume;
        Brightness.percent;
        Wallpapers.path;
        ShellState.polkit = polkitAgent;
    }
    Connections {
        target: Shale
        function onFocusedOutputChanged() {
            ShellState.focusedScreen = Quickshell.screens.find(s => s.name === Shale.focusedOutput) || null;
        }
    }
    PolkitAgent {
        id: polkitAgent
        path: "/org/quickshell/PolicyKit1/AuthenticationAgent"
    }
    // Resolved colors for the separate lock process.
    Timer {
        id: paletteSync
        interval: 800
        onTriggered: Settings.palette = {
            background: Colors.background.toString(),
            surface: Colors.surface.toString(),
            foreground: Colors.foreground.toString(),
            muted: Colors.muted.toString(),
            accent: Colors.accent.toString(),
            onAccent: Colors.onAccent.toString(),
            border: Colors.border.toString(),
            red: Colors.red.toString()
        }
    }
    Connections {
        target: Colors
        function onCurrentChanged() {
            paletteSync.restart();
        }
    }
    // Applications follow the shell's light/dark mode (portal color-scheme,
    // GTK theme). Runs once settings are loaded and on every mode change.
    Timer {
        id: schemeSync
        interval: 400
        onTriggered: {
            if (Settings.ready)
                Quickshell.execDetached([Qt.resolvedUrl("scripts/color-scheme").toString().replace("file://", ""), Colors.light ? "light" : "dark"]);
        }
    }
    Connections {
        target: Colors
        function onLightChanged() {
            schemeSync.restart();
        }
    }
    Connections {
        target: Settings
        function onReadyChanged() {
            schemeSync.restart();
        }
    }
    IdleMonitor {
        enabled: Settings.idleLock
        timeout: Math.max(30, Settings.lockTimeout)
        respectInhibitors: true
        onIsIdleChanged: {
            if (isIdle)
                ShellState.lock(false);
        }
    }
    IpcHandler {
        target: "shell"
        function launcher(): void {
            ShellState.openLauncher("launcher");
        }
        function windows(): void {
            ShellState.openLauncher("windows");
        }
        function run(): void {
            ShellState.openLauncher("run");
        }
        function dashboard(): void {
            ShellState.dashTab = 0;
            ShellState.open("dashboard");
        }
        // 0 overview, 1 system, 2 storage, 3 graphics, 4 processes
        function tab(index: int): void {
            ShellState.dashTab = index;
            if (ShellState.page !== "dashboard")
                ShellState.open("dashboard");
        }
        function performance(): void {
            ShellState.dashTab = 1;
            ShellState.open("dashboard");
        }
        function controls(): void {
            ShellState.open("controls");
        }
        function network(): void {
            ShellState.open("network");
        }
        function audio(): void {
            ShellState.open("audio");
        }
        function appearance(): void {
            ShellState.open("appearance");
        }
        function bluetooth(): void {
            ShellState.open("bluetooth");
        }
        function notifications(): void {
            ShellState.open("notifications");
        }
        function power(): void {
            ShellState.open("session");
        }
        function session(): void {
            ShellState.open("session");
        }
        function state(): string {
            return JSON.stringify({
                page: ShellState.page,
                launcher: ShellState.launcher,
                active: ShellState.activeScreen?.name ?? null,
                focused: ShellState.focusedScreen?.name ?? null,
                screens: Quickshell.screens.map(s => s.name),
                shaleFocused: Shale.focusedOutput
            });
        }
        function close(): void {
            ShellState.close();
        }
        function lock(): void {
            ShellState.lock(false);
        }
        function suspend(): void {
            ShellState.lock(true);
        }
        function caffeine(): void {
            ShellState.caffeine = !ShellState.caffeine;
        }
        function screenshot(mode: string): void {
            ShellState.screenshot(mode);
        }
        // Stop a running recording, or open the picker in record mode.
        function record(): void {
            if (Recorder.recording)
                Recorder.stop();
            else
                ShellState.screenshot("record");
        }
        function dnd(): void {
            Settings.doNotDisturb = !Settings.doNotDisturb;
        }
    }
    Wallpaper {}
    Screenshot {}
    Variants {
        model: Quickshell.screens
        ShellWindow {}
    }
}
