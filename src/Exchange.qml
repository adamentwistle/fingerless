import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

// One command and what came of it.
ColumnLayout {
    id: entry
    property var exchange
    property string saying: "" // the answer so far, while it is being written
    property bool open: false // whether the steps show
    readonly property string answer: exchange.answer !== "" ? exchange.answer : saying
    readonly property color quiet: Qt.alpha(theme.foreground, 0.62)
    signal folded()
    spacing: 6

    Label {
        Layout.fillWidth: true
        text: (entry.exchange.fromPhone ? qsTr("From your phone") + "  ·  " : "") + entry.exchange.command
        textFormat: Text.PlainText
        wrapMode: Text.Wrap
        maximumLineCount: 3
        elide: Text.ElideRight
        color: entry.quiet
        font.pixelSize: 13
    }
    TextEdit {
        objectName: "answer"
        Layout.fillWidth: true
        visible: entry.answer !== ""
        text: entry.answer
        textFormat: TextEdit.PlainText
        readOnly: true
        selectByMouse: true
        activeFocusOnPress: false
        wrapMode: TextEdit.Wrap
        color: theme.foreground
        selectionColor: theme.accent
        selectedTextColor: theme.accentForeground
        font.pixelSize: 15
    }
    Label {
        id: summary
        objectName: "summary"
        Layout.topMargin: 2
        visible: entry.exchange.answer !== "" && entry.exchange.steps.length > 0
        text: qsTr("%Ln steps", "", entry.exchange.steps.length) + "  ·  " + qsTr("%1 s").arg(entry.exchange.seconds) + (entry.open ? "  ▴" : "  ▾")
        color: over.hovered ? theme.foreground : entry.quiet
        font.pixelSize: 12
        HoverHandler { id: over; cursorShape: Qt.PointingHandCursor }
        TapHandler { onTapped: entry.folded() }
    }
    Repeater {
        model: entry.open && summary.visible ? entry.exchange.steps : []
        delegate: Label {
            required property string modelData
            required property int index
            Layout.fillWidth: true
            text: (index + 1) + ".  " + modelData
            textFormat: Text.PlainText
            color: entry.quiet
            font.pixelSize: 12
            elide: Text.ElideRight
        }
    }
}
