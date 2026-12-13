import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

ApplicationWindow {
    id: win
    width: 600; height: 400
    minimumWidth: 480; minimumHeight: 340
    visible: true
    title: "VELOCITY — Build"
    color: "#0f1014"

    readonly property color panel: "#181a21"
    readonly property color line: "#262934"
    readonly property color text: "#e6e8ef"
    readonly property color muted: "#8a8fa0"
    readonly property color blue: "#3d8bff"
    readonly property color purple: "#9b5cff"
    readonly property real frac: build.total > 0 ? build.done / build.total : 0

    function fmtTime(s) {
        if (s < 0) return "—"
        var h = Math.floor(s / 3600), m = Math.floor((s % 3600) / 60), sec = s % 60
        return h > 0 ? h + "h " + m + "m" : m > 0 ? m + "m " + sec + "s" : sec + "s"
    }
    function stateColor() {
        return build.state === "finished" ? "#5fd38d" : build.state === "failed" ? "#ff6b7d"
             : build.state === "running" ? win.blue : build.state === "error" ? "#ffb35c" : win.muted
    }

    ColumnLayout {
        anchors.fill: parent; anchors.margins: 22; spacing: 14

        RowLayout {
            Layout.fillWidth: true
            Label { text: "VELOCITY"; color: win.text; font.pixelSize: 13; font.letterSpacing: 3; font.weight: Font.DemiBold }
            Label { text: "Chromium build"; color: win.muted; font.pixelSize: 13 }
            Item { Layout.fillWidth: true }
            Rectangle {
                radius: 10; height: 20; width: badge.implicitWidth + 18
                color: Qt.rgba(win.stateColor().r, win.stateColor().g, win.stateColor().b, 0.15)
                Label {
                    id: badge; anchors.centerIn: parent; font.pixelSize: 11; color: win.stateColor()
                    text: ({ running: "Compiling", finished: "Build succeeded", failed: "Build failed", idle: "No build running", error: "Monitor error" })[build.state]
                }
            }
        }

        RowLayout {
            Layout.fillWidth: true; spacing: 6
            Label { text: (win.frac * 100).toFixed(1) + "%"; color: win.text; font.pixelSize: 40; font.weight: Font.Light }
            Label {
                Layout.alignment: Qt.AlignBottom; bottomPadding: 8
                text: build.done.toLocaleString(Qt.locale(), 'f', 0) + " of " + build.total.toLocaleString(Qt.locale(), 'f', 0) + " steps"
                color: win.muted; font.pixelSize: 14
            }
        }

        Rectangle {
            Layout.fillWidth: true; height: 10; radius: 5; color: win.line
            Rectangle {
                width: parent.width * win.frac; height: parent.height; radius: 5
                Behavior on width { NumberAnimation { duration: 600; easing.type: Easing.OutCubic } }
                gradient: Gradient {
                    orientation: Gradient.Horizontal
                    GradientStop { position: 0; color: build.state === "failed" ? "#ff6b7d" : win.blue }
                    GradientStop { position: 1; color: build.state === "failed" ? "#ff9b6b" : win.purple }
                }
            }
        }

        RowLayout {
            Layout.fillWidth: true; spacing: 10
            Repeater {
                model: [
                    { k: "Speed", v: build.stepsPerMin > 0 ? Math.round(build.stepsPerMin) + " steps/min" : "measuring…" },
                    { k: "Time left (est.)", v: build.state === "running" ? win.fmtTime(build.etaSeconds) : "—" },
                    { k: "Watching for", v: win.fmtTime(build.elapsedSeconds) },
                    { k: "Remaining", v: Math.max(0, build.total - build.done).toLocaleString(Qt.locale(), 'f', 0) }
                ]
                Rectangle {
                    Layout.fillWidth: true; height: 54; radius: 8; color: win.panel; border.color: win.line
                    Column {
                        anchors.left: parent.left; anchors.leftMargin: 12; anchors.verticalCenter: parent.verticalCenter; spacing: 3
                        Label { text: modelData.k; color: win.muted; font.pixelSize: 11 }
                        Label { text: modelData.v; color: win.text; font.pixelSize: 15 }
                    }
                }
            }
        }

        Canvas {
            id: spark
            Layout.fillWidth: true; Layout.preferredHeight: 60
            property var samples: build.history
            onSamplesChanged: requestPaint()
            onWidthChanged: requestPaint()
            onPaint: {
                var ctx = getContext("2d"); ctx.reset()
                var d = samples; if (!d || d.length < 2) return
                var max = Math.max.apply(null, d) || 1
                ctx.beginPath()
                for (var i = 0; i < d.length; ++i) {
                    var x = i / (d.length - 1) * width, y = height - 2 - d[i] / max * (height - 6)
                    i === 0 ? ctx.moveTo(x, y) : ctx.lineTo(x, y)
                }
                ctx.strokeStyle = win.purple; ctx.lineWidth = 1.5; ctx.stroke()
                ctx.lineTo(width, height); ctx.lineTo(0, height); ctx.closePath()
                var g = ctx.createLinearGradient(0, 0, 0, height)
                g.addColorStop(0, "rgba(155,92,255,0.25)"); g.addColorStop(1, "rgba(155,92,255,0)")
                ctx.fillStyle = g; ctx.fill()
            }
            Label { anchors.left: parent.left; anchors.top: parent.top; text: "Steps per minute"; color: win.muted; font.pixelSize: 10 }
        }

        Column {
            Layout.fillWidth: true; Layout.fillHeight: true; spacing: 3; clip: true
            Label { text: build.state === "failed" ? "First error" : build.state === "error" ? "Problem" : "Working on"; color: win.muted; font.pixelSize: 10 }
            Repeater {
                model: (build.state === "failed" || build.state === "error") ? [build.lastError] : build.actions
                Label {
                    width: parent.width; text: modelData; elide: Text.ElideMiddle
                    color: (build.state === "failed" || build.state === "error") ? "#ff9ba8" : win.muted
                    font.family: "monospace"; font.pixelSize: 11
                }
            }
        }
    }
}
