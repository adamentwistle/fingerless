import QtQuick
import QtQuick.Controls
import QtQuick.Shapes

// A round button with a drawn icon, for the few things on the dock's own line.
AbstractButton {
    id: glyph
    property string drawing // an SVG path on a 24 by 24 grid
    property bool solid: false // the icon is filled, not drawn as a line
    property bool main: false
    implicitWidth: 36
    implicitHeight: 36
    focusPolicy: Qt.NoFocus
    opacity: enabled ? 1 : 0.4
    Accessible.name: text
    HoverHandler { cursorShape: Qt.PointingHandCursor }

    readonly property color ink: main ? theme.accentForeground : Qt.alpha(theme.foreground, hovered ? 1 : 0.62)
    background: Rectangle {
        radius: height / 2
        color: glyph.main ? theme.accent : Qt.alpha(theme.foreground, glyph.down ? 0.16 : glyph.hovered ? 0.09 : 0)
        scale: glyph.down ? 0.94 : 1
        Behavior on scale { NumberAnimation { duration: 90 } }
        Behavior on color { ColorAnimation { duration: 120 } }
    }
    contentItem: Item {
        Shape {
            anchors.centerIn: parent
            width: 24
            height: 24
            scale: 0.8
            preferredRendererType: Shape.CurveRenderer
            ShapePath {
                strokeWidth: glyph.solid ? -1 : 2
                strokeColor: glyph.ink
                fillColor: glyph.solid ? glyph.ink : "transparent"
                capStyle: ShapePath.RoundCap
                joinStyle: ShapePath.RoundJoin
                PathSvg { path: glyph.drawing }
            }
        }
    }
}
