import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material

// A button in the app's own look: filled for the main action, outlined for
// the rest.
Button {
    id: choice
    property bool main: false
    property string keys: "" // the shortcut that does the same
    flat: true
    padding: 0
    leftPadding: 16
    rightPadding: 16
    implicitHeight: 38
    topInset: 0
    bottomInset: 0
    font.pixelSize: 13
    font.weight: Font.Medium
    background: Rectangle {
        radius: dock.rounding < 0 ? theme.radius : height / 2
        color: choice.main ? theme.accent : Qt.alpha(theme.foreground, choice.down ? 0.16 : choice.hovered ? 0.11 : 0.07)
        opacity: choice.enabled ? 1 : 0.4
        border.width: choice.visualFocus ? 2 : 0
        border.color: theme.foreground
    }
    contentItem: Item {
        implicitWidth: words.implicitWidth + (hint.visible ? hint.implicitWidth + 8 : 0)
        implicitHeight: words.implicitHeight
        opacity: choice.enabled ? 1 : 0.5
        Row {
            anchors.centerIn: parent
            spacing: 8
            Label {
                id: words
                width: Math.min(implicitWidth, choice.availableWidth - (hint.visible ? hint.implicitWidth + 8 : 0))
                text: choice.text
                font: choice.font
                color: choice.main ? theme.accentForeground : theme.foreground
                elide: Text.ElideRight
            }
            Label {
                id: hint
                visible: choice.keys !== ""
                anchors.baseline: words.baseline
                text: choice.keys
                font.pixelSize: 11
                color: Qt.alpha(words.color, 0.6)
            }
        }
    }
}
