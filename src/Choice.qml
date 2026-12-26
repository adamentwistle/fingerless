import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material

// A button in the app's own look: filled for the main action, outlined for
// the rest.
Button {
    id: choice
    property bool main: false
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
        radius: theme.radius
        color: choice.main ? theme.accent : Qt.alpha(theme.foreground, choice.down ? 0.16 : choice.hovered ? 0.11 : 0.07)
        opacity: choice.enabled ? 1 : 0.4
        border.width: choice.visualFocus ? 2 : 0
        border.color: theme.foreground
    }
    contentItem: Label {
        text: choice.text
        font: choice.font
        color: choice.main ? theme.accentForeground : theme.foreground
        opacity: choice.enabled ? 1 : 0.5
        horizontalAlignment: Text.AlignHCenter
        verticalAlignment: Text.AlignVCenter
        elide: Text.ElideRight
    }
}
