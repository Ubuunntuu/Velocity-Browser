import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

ApplicationWindow {
    id: win
    width: 560; height: 340
    minimumWidth: 460; minimumHeight: 300
    visible: true
    title: "VELOCITY — Chromium download"
    color: "#0f1014"

    readonly property color panel: "#181a21"
    readonly property color line: "#262934"
    readonly property color text: "#e6e8ef"
    readonly property color muted: "#8a8fa0"
    readonly property color blue: "#3d8bff"
    readonly property color purple: "#9b5cff"
    readonly property real frac: Math.min(1, monitor.usedGB / monitor.targetGB)

    function fmtTime(s) {
        if (s < 0) return "—"
        var h = Math.floor(s / 3600), m = Math.floor((s % 3600) / 60), sec = s % 60
        return h > 0 ? h + "h " + m + "m" : m > 0 ? m + "m " + sec + "s" : sec + "s"
    }

    ColumnLayout {
        anchors.fill: parent; anchors.margins: 22; spacing: 16

        RowLayout {
            Layout.fillWidth: true
            Label { text: "VELOCITY"; color: win.text; font.pixelSize: 13; font.letterSpacing: 3; font.weight: Font.DemiBold }
            Label { text: "Chromium source download"; color: win.muted; font.pixelSize: 13 }
            Item { Layout.fillWidth: true }
            Rectangle {
                radius: 10; height: 20; width: badge.implicitWidth + 18
                color: monitor.state === "finished" ? "#1d3b2a" : monitor.state === "stopped" ? "#3b1d22" : "#1c2540"
                Label {
                    id: badge; anchors.centerIn: parent; font.pixelSize: 11
                    color: monitor.state === "finished" ? "#5fd38d" : monitor.state === "stopped" ? "#ff6b7d" : win.blue
                    text: monitor.state === "finished" ? "Finished" : monitor.state === "stopped" ? "Stopped" : "Downloading"
                }
            }
        }

        RowLayout {
            Layout.fillWidth: true; spacing: 6
            Label { text: Math.round(win.frac * 100) + "%"; color: win.text; font.pixelSize: 40; font.weight: Font.Light }
            Label {
                Layout.alignment: Qt.AlignBottom; bottomPadding: 8
                text: monitor.usedGB.toFixed(1) + " of ~" + monitor.targetGB + " GB"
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
                    GradientStop { position: 0; color: win.blue }
                    GradientStop { position: 1; color: win.purple }
                }
            }
        }

        RowLayout {
            Layout.fillWidth: true; spacing: 10
            Repeater {
                model: [
                    { k: "Speed", v: monitor.rateMBs.toFixed(1) + " MB/s" },
                    { k: "Time left", v: monitor.state === "running" ? win.fmtTime(monitor.etaSeconds) : "—" },
                    { k: "Elapsed", v: win.fmtTime(monitor.elapsedSeconds) },
                    { k: "Disk free", v: monitor.freeGB.toFixed(0) + " GB" }
                ]
                Rectangle {
                    Layout.fillWidth: true; height: 54; radius: 8; color: win.panel
                    border.color: win.line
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
            Layout.fillWidth: true; Layout.fillHeight: true; Layout.minimumHeight: 40
            property var samples: monitor.history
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
                ctx.strokeStyle = win.blue; ctx.lineWidth = 1.5; ctx.stroke()
                ctx.lineTo(width, height); ctx.lineTo(0, height); ctx.closePath()
                var g = ctx.createLinearGradient(0, 0, 0, height)
                g.addColorStop(0, "rgba(61,139,255,0.25)"); g.addColorStop(1, "rgba(61,139,255,0)")
                ctx.fillStyle = g; ctx.fill()
            }
            Label { anchors.left: parent.left; anchors.top: parent.top; text: "Download speed"; color: win.muted; font.pixelSize: 10 }
        }

        Label {
            Layout.fillWidth: true
            text: monitor.stage; color: win.muted; font.family: "monospace"; font.pixelSize: 11
            elide: Text.ElideRight
        }
    }
}
