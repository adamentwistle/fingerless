import QtQuick
import QtQuick.Shapes

// The other half of Thumbless's hand: a thumb, and four fingers cut short.
// The fingers drum while it works, rise while it listens, and rest otherwise.
Item {
    id: hand
    property color ink: "white"
    property bool working: false
    property bool listening: false
    readonly property real unit: width / 50
    implicitWidth: 40
    implicitHeight: width * 0.76

    property real clock: 0
    NumberAnimation on clock {
        running: (hand.working || hand.listening) && hand.visible
        from: 0
        to: Math.PI * 2
        duration: hand.listening ? 1400 : 1000
        loops: Animation.Infinite
    }

    Repeater {
        model: [3.6, 1.1, 1.6, 4.6]
        delegate: Rectangle {
            required property int index
            required property real modelData
            readonly property real drum: Math.max(0, Math.sin(hand.clock - index * 0.8))
            readonly property real lift: hand.working ? drum * drum * 5 : hand.listening ? -3 * Math.sin(hand.clock + index * 0.9) - 1 : 0
            x: (13.4 + index * 9.1) * hand.unit
            y: (modelData + 3 + lift) * hand.unit
            width: 7.3 * hand.unit
            height: 22 * hand.unit - y
            topLeftRadius: width / 2
            topRightRadius: width / 2
            color: hand.ink
        }
    }
    Shape {
        anchors.fill: parent
        preferredRendererType: Shape.CurveRenderer
        ShapePath {
            strokeWidth: -1
            fillColor: hand.ink
            scale: Qt.size(hand.unit, hand.unit)
            PathSvg { path: "M13.4 15 H48 V24 A13 13 0 0 1 35 37 H28 C20 37 17 33 13.4 28.5 Z" }
        }
        ShapePath {
            strokeWidth: 8.4 * hand.unit
            strokeColor: hand.ink
            fillColor: "transparent"
            capStyle: ShapePath.RoundCap
            startX: 5 * hand.unit
            startY: 11.5 * hand.unit
            PathLine { x: 19.5 * hand.unit; y: 29 * hand.unit }
        }
    }
}
