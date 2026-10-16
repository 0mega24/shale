pragma Singleton
import QtQuick
import Quickshell
import Quickshell.Services.Pipewire
import ".."

Singleton {
    id: root
    readonly property var sink: Pipewire.defaultAudioSink
    readonly property var source: Pipewire.defaultAudioSource
    readonly property int volume: sink?.audio ? Math.round(sink.audio.volume * 100) : 0
    readonly property bool muted: sink?.audio?.muted ?? false
    readonly property int micVolume: source?.audio ? Math.round(source.audio.volume * 100) : 0
    readonly property bool micMuted: source?.audio?.muted ?? false
    readonly property var sinks: Pipewire.nodes.values.filter(n => n.audio !== null && n.isSink && !n.isStream)
    readonly property var sources: Pipewire.nodes.values.filter(n => n.audio !== null && !n.isSink && !n.isStream)
    readonly property var streams: Pipewire.nodes.values.filter(n => n.audio !== null && n.isSink === false && n.isStream)
    readonly property string icon: muted || volume === 0 ? "󰝟" : volume < 34 ? "󰕿" : volume < 67 ? "󰖀" : "󰕾"
    // Changes during startup are device enumeration, not user actions.
    property bool settled: false

    PwObjectTracker {
        objects: Pipewire.nodes.values.filter(n => n.audio !== null)
    }
    Timer {
        running: true
        interval: 1500
        onTriggered: root.settled = true
    }
    onVolumeChanged: if (settled) ShellState.showOsd("volume", volume / 100, muted)
    onMutedChanged: if (settled) ShellState.showOsd("volume", volume / 100, muted)
    onMicMutedChanged: if (settled) ShellState.showOsd("mic", micVolume / 100, micMuted)

    function setVolume(value) {
        if (sink?.audio) {
            sink.audio.muted = false;
            sink.audio.volume = Math.max(0, Math.min(1, value / 100));
        }
    }
    function toggleMute() {
        if (sink?.audio)
            sink.audio.muted = !sink.audio.muted;
    }
    function setMicVolume(value) {
        if (source?.audio)
            source.audio.volume = Math.max(0, Math.min(1, value / 100));
    }
    function toggleMic() {
        if (source?.audio)
            source.audio.muted = !source.audio.muted;
    }
}
