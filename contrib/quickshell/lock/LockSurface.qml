pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts
import QtQuick.Shapes
import QtQuick.Effects
import Quickshell
import Quickshell.Widgets
import Quickshell.Services.Mpris
import Quickshell.Services.UPower
import QtQuick.Controls as Controls

Item {
    id: root
    component LockText: Text {
        color: LockTheme.foreground
        font.family: LockTheme.font
        font.pixelSize: 14
        textFormat: Text.PlainText
        renderType: Text.NativeRendering
    }
    required property var context
    property bool preview: false
    property url snapshot: ""
    readonly property bool busy: context.busy && !context.responseRequired
    readonly property bool failed: context.status.startsWith("Authentication failed") || context.status.startsWith("Authentication error")
    readonly property var player: Mpris.players.values.find(p => p.isPlaying) ?? Mpris.players.values[0] ?? null
    readonly property var battery: UPower.displayDevice

    function submit() {
        if (password.text.length === 0 && !root.preview)
            return;
        const response = password.text;
        password.clear();
        context.submit(response);
    }
    Connections {
        target: root.context
        ignoreUnknownSignals: true
        function onFailed() {
            shake.restart();
            ring.fail();
        }
    }

    SystemClock {
        id: clock
        precision: SystemClock.Seconds
    }

    Rectangle {
        anchors.fill: parent
        color: LockTheme.background
    }
    Item {
        id: backdrop
        anchors.fill: parent
        scale: 1.08
        Component.onCompleted: scale = 1
        Behavior on scale {
            NumberAnimation {
                duration: 1400
                easing.type: Easing.OutCubic
            }
        }
        Image {
            id: wallpaper
            anchors.fill: parent
            visible: desktop.status !== Image.Ready
            source: LockTheme.wallpaper ? "file://" + LockTheme.wallpaper : ""
            fillMode: Image.PreserveAspectCrop
            asynchronous: true
            layer.enabled: visible
            layer.effect: MultiEffect {
                blurEnabled: true
                blur: 1
                blurMax: 48
            }
        }
        // Snapshots arrive pre-blurred from scripts/lock-session.
        Image {
            id: desktop
            anchors.fill: parent
            source: root.snapshot
            fillMode: Image.PreserveAspectCrop
            asynchronous: true
            cache: false
        }
    }
    Rectangle {
        anchors.fill: parent
        gradient: Gradient {
            GradientStop {
                position: 0
                color: Qt.rgba(LockTheme.background.r, LockTheme.background.g, LockTheme.background.b, 0.35)
            }
            GradientStop {
                position: 0.55
                color: Qt.rgba(LockTheme.background.r, LockTheme.background.g, LockTheme.background.b, 0.5)
            }
            GradientStop {
                position: 1
                color: Qt.rgba(LockTheme.background.r, LockTheme.background.g, LockTheme.background.b, 0.85)
            }
        }
    }

    MouseArea {
        anchors.fill: parent
        onClicked: password.forceActiveFocus()
    }

    Column {
        id: clockColumn
        anchors.horizontalCenter: parent.horizontalCenter
        y: root.height * 0.16 + (shown ? 0 : -24)
        opacity: shown ? 1 : 0
        property bool shown: false
        Component.onCompleted: shown = true
        Behavior on y {
            NumberAnimation {
                duration: 900
                easing.type: Easing.OutCubic
            }
        }
        Behavior on opacity {
            NumberAnimation {
                duration: 900
            }
        }
        spacing: 4
        Row {
            anchors.horizontalCenter: parent.horizontalCenter
            LockText {
                text: Qt.formatDateTime(clock.date, LockTheme.use24Hour ? "HH" : "h")
                font.pixelSize: Math.min(150, root.height / 7)
                font.weight: Font.Bold
                font.letterSpacing: -4
            }
            LockText {
                text: ":"
                font.pixelSize: Math.min(150, root.height / 7)
                font.weight: Font.Light
                color: LockTheme.accent
                opacity: clock.seconds % 2 === 0 ? 1 : 0.35
                Behavior on opacity {
                    NumberAnimation {
                        duration: 400
                    }
                }
            }
            LockText {
                text: Qt.formatDateTime(clock.date, "mm")
                font.pixelSize: Math.min(150, root.height / 7)
                font.weight: Font.Light
                font.letterSpacing: -4
                color: LockTheme.accent
            }
        }
        LockText {
            anchors.horizontalCenter: parent.horizontalCenter
            text: Qt.formatDateTime(clock.date, "dddd, d MMMM").toUpperCase()
            color: LockTheme.foreground
            opacity: 0.8
            font.pixelSize: 15
            font.weight: Font.DemiBold
            font.letterSpacing: 4
        }
    }

    ColumnLayout {
        id: login
        anchors.horizontalCenter: parent.horizontalCenter
        y: root.height * 0.52 + (shown ? 0 : 40)
        opacity: shown ? 1 : 0
        property bool shown: false
        Component.onCompleted: entrance.start()
        Timer {
            id: entrance
            interval: 200
            onTriggered: login.shown = true
        }
        Behavior on y {
            NumberAnimation {
                duration: 900
                easing.type: Easing.OutBack
                easing.overshoot: 1.2
            }
        }
        Behavior on opacity {
            NumberAnimation {
                duration: 700
            }
        }
        spacing: 14

        Item {
            id: ringBox
            Layout.alignment: Qt.AlignHCenter
            implicitWidth: ring.implicitWidth
            implicitHeight: ring.implicitHeight
            transform: Translate {
                id: shakeOffset
            }
            LockRing {
                id: ring
                anchors.fill: parent
                hasInput: password.text.length > 0
                busy: root.busy
            }
            ClippingRectangle {
                anchors.centerIn: parent
                width: 112
                height: 112
                radius: 56
                color: LockTheme.surface
                LockText {
                    anchors.centerIn: parent
                    visible: face.status !== Image.Ready
                    text: (Quickshell.env("USER") || "?").charAt(0).toUpperCase()
                    color: LockTheme.accent
                    font.pixelSize: 44
                    font.weight: Font.Bold
                }
                Image {
                    id: face
                    anchors.fill: parent
                    source: "file://" + Quickshell.env("HOME") + "/.face"
                    fillMode: Image.PreserveAspectCrop
                    sourceSize.width: 224
                    sourceSize.height: 224
                }
            }
            MouseArea {
                anchors.fill: parent
                cursorShape: Qt.PointingHandCursor
                onClicked: password.text.length > 0 ? root.submit() : password.forceActiveFocus()
            }
            SequentialAnimation {
                id: shake
                NumberAnimation {
                    target: shakeOffset
                    property: "x"
                    to: -14
                    duration: 50
                }
                NumberAnimation {
                    target: shakeOffset
                    property: "x"
                    to: 12
                    duration: 70
                }
                NumberAnimation {
                    target: shakeOffset
                    property: "x"
                    to: -8
                    duration: 60
                }
                NumberAnimation {
                    target: shakeOffset
                    property: "x"
                    to: 5
                    duration: 50
                }
                NumberAnimation {
                    target: shakeOffset
                    property: "x"
                    to: 0
                    duration: 50
                }
            }
        }
        LockText {
            Layout.alignment: Qt.AlignHCenter
            text: root.preview ? "Preview" : Quickshell.env("USER")
            font.pixelSize: 20
            font.weight: Font.DemiBold
        }
        LockText {
            Layout.alignment: Qt.AlignHCenter
            Layout.maximumWidth: 420
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.WordWrap
            text: root.busy ? "Checking…" : root.failed ? root.context.status : password.text.length > 0 ? "Enter to unlock · Esc to clear" : "Type your password"
            color: root.failed ? LockTheme.red : LockTheme.muted
            font.pixelSize: 13
        }
        // Input. Invisible for passwords (the ring is the feedback); shown as
        // a field for prompts that echo, such as one-time codes.
        Rectangle {
            Layout.alignment: Qt.AlignHCenter
            implicitWidth: 300
            implicitHeight: password.echoMode === TextInput.Normal ? 48 : 1
            radius: 24
            color: password.echoMode === TextInput.Normal ? Qt.rgba(LockTheme.surface.r, LockTheme.surface.g, LockTheme.surface.b, 0.72) : "transparent"
            border.width: password.echoMode === TextInput.Normal ? 1 : 0
            border.color: LockTheme.accent
            Controls.TextField {
                id: password
                anchors.fill: parent
                anchors.leftMargin: 20
                anchors.rightMargin: 20
                opacity: echoMode === TextInput.Normal ? 1 : 0
                color: LockTheme.foreground
                font.family: LockTheme.font
                font.pixelSize: 15
                background: null
                padding: 0
                verticalAlignment: TextInput.AlignVCenter
                echoMode: root.context.responseVisible ? TextInput.Normal : TextInput.Password
                enabled: !root.context.busy || root.context.responseRequired
                focus: true
                property int previousLength: 0
                onTextChanged: {
                    if (text.length > previousLength)
                        ring.hit("key");
                    else if (text.length < previousLength && text.length > 0)
                        ring.hit("back");
                    previousLength = text.length;
                }
                Component.onCompleted: forceActiveFocus()
                onEnabledChanged: if (enabled) forceActiveFocus()
                onAccepted: root.submit()
                Keys.onEscapePressed: {
                    clear();
                    root.context.cancel();
                }
                Connections {
                    target: root.context
                    function onResponseRequiredChanged() {
                        if (root.context.responseRequired)
                            password.forceActiveFocus();
                    }
                    function onBusyChanged() {
                        if (!root.context.busy)
                            password.forceActiveFocus();
                    }
                }
            }
        }
    }

    Rectangle {
        id: media
        visible: root.player !== null && (root.player.trackTitle || "").length > 0
        anchors.left: parent.left
        anchors.bottom: parent.bottom
        anchors.margins: 28
        width: Math.min(380, root.width / 3)
        height: 76
        radius: 22
        color: Qt.rgba(LockTheme.surface.r, LockTheme.surface.g, LockTheme.surface.b, 0.6)
        RowLayout {
            anchors.fill: parent
            anchors.margins: 10
            spacing: 12
            ClippingRectangle {
                implicitWidth: 56
                implicitHeight: 56
                radius: 14
                color: LockTheme.surface
                LockIcon {
                    anchors.centerIn: parent
                    visible: art.status !== Image.Ready
                    name: "music_note"
                    size: 26
                    color: LockTheme.muted
                }
                Image {
                    id: art
                    anchors.fill: parent
                    source: root.player?.trackArtUrl ?? ""
                    fillMode: Image.PreserveAspectCrop
                    sourceSize.width: 112
                    sourceSize.height: 112
                    asynchronous: true
                }
            }
            ColumnLayout {
                Layout.fillWidth: true
                spacing: 2
                LockText {
                    Layout.fillWidth: true
                    text: root.player?.trackTitle ?? ""
                    font.weight: Font.DemiBold
                    elide: Text.ElideRight
                }
                LockText {
                    Layout.fillWidth: true
                    text: root.player?.trackArtist ?? ""
                    color: LockTheme.muted
                    font.pixelSize: 12
                    elide: Text.ElideRight
                }
            }
            Repeater {
                model: [["skip_previous", "previous"], [root.player?.isPlaying ? "pause" : "play_arrow", "togglePlaying"], ["skip_next", "next"]]
                Rectangle {
                    id: mediaButton
                    required property var modelData
                    implicitWidth: 36
                    implicitHeight: 36
                    radius: 18
                    color: mediaArea.containsMouse ? Qt.rgba(1, 1, 1, 0.1) : "transparent"
                    LockIcon {
                        anchors.centerIn: parent
                        name: mediaButton.modelData[0]
                        size: 22
                    }
                    MouseArea {
                        id: mediaArea
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: root.player?.[mediaButton.modelData[1]]()
                    }
                }
            }
        }
    }
    Rectangle {
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        anchors.margins: 28
        width: statusRow.implicitWidth + 32
        height: 48
        radius: 24
        color: Qt.rgba(LockTheme.surface.r, LockTheme.surface.g, LockTheme.surface.b, 0.6)
        RowLayout {
            id: statusRow
            anchors.centerIn: parent
            spacing: 10
            LockIcon {
                visible: root.battery.isPresent
                name: root.battery.state === UPowerDeviceState.Charging ? "battery_charging_full" : root.battery.percentage > 0.9 ? "battery_full" : root.battery.percentage > 0.6 ? "battery_5_bar" : root.battery.percentage > 0.3 ? "battery_3_bar" : "battery_1_bar"
                size: 20
                color: root.battery.percentage < 0.15 ? LockTheme.red : LockTheme.foreground
            }
            LockText {
                visible: root.battery.isPresent
                text: Math.round(root.battery.percentage * 100) + "%"
                font.weight: Font.Medium
            }
            Rectangle {
                visible: root.battery.isPresent
                implicitWidth: 1
                implicitHeight: 20
                color: Qt.rgba(1, 1, 1, 0.15)
            }
            LockIcon {
                name: "lock"
                size: 18
                color: LockTheme.accent
            }
            LockText {
                text: root.preview ? "Preview · not locked" : "Locked"
                color: LockTheme.muted
            }
        }
    }
}
