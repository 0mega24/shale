pragma Singleton
import QtQuick
import Quickshell
import Quickshell.Services.Mpris

Singleton {
    id: root
    readonly property var players: Mpris.players.values
    property var manual: null
    readonly property var active: {
        if (manual && players.includes(manual))
            return manual;
        return players.find(p => p.isPlaying) ?? players[0] ?? null;
    }
    readonly property bool playing: active?.isPlaying ?? false
    readonly property string title: active?.trackTitle || active?.identity || ""
    readonly property string artist: active?.trackArtist || ""
    readonly property string art: active?.trackArtUrl || ""

    function format(seconds) {
        if (!isFinite(seconds) || seconds < 0)
            return "0:00";
        const s = Math.floor(seconds);
        return Math.floor(s / 60) + ":" + String(s % 60).padStart(2, "0");
    }
    // MPRIS position does not notify continuously; tick while playing.
    Timer {
        interval: 1000
        repeat: true
        running: root.playing
        onTriggered: root.active?.positionChanged()
    }
}
