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
    readonly property string links: backend.linked(answer, theme.foreground)
    property bool newest: true
    // What can be done with an answer is offered on the newest, and on the one pointed at.
    readonly property bool offers: newest || pointed.hovered
    signal folded()
    signal askedAgain()
    HoverHandler { id: pointed }

    // Something to do with an answer, in small print below it.
    component Small: Label {
        id: small
        signal tapped()
        color: over.hovered ? theme.foreground : entry.quiet
        font.pixelSize: 12
        Accessible.role: Accessible.Button
        Accessible.name: text
        Accessible.onPressAction: tapped()
        HoverHandler { id: over; cursorShape: Qt.PointingHandCursor }
        TapHandler { onTapped: small.tapped() }
    }

    spacing: 6

    Label {
        Layout.fillWidth: true
        text: (entry.exchange.fromPhone ? qsTr("From your phone") + "  ·  " : "") + [entry.exchange.command].concat(entry.exchange.added).join("\n")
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
        text: entry.links !== "" ? entry.links : entry.answer
        textFormat: entry.links !== "" ? TextEdit.RichText : TextEdit.PlainText
        onLinkActivated: link => Qt.openUrlExternally(link)
        HoverHandler { enabled: parent.hoveredLink !== ""; cursorShape: Qt.PointingHandCursor }
        readOnly: true
        selectByMouse: true
        activeFocusOnPress: false
        wrapMode: TextEdit.Wrap
        color: theme.foreground
        selectionColor: theme.accent
        selectedTextColor: theme.accentForeground
        font.pixelSize: 15
    }
    RowLayout {
        Layout.fillWidth: true
        Layout.topMargin: 2
        visible: entry.exchange.answer !== ""
        spacing: 16
        Small {
            id: summary
            objectName: "summary"
            visible: entry.exchange.answer !== "" && entry.exchange.steps.length > 0
            text: qsTr("%Ln steps", "", entry.exchange.steps.length) + "  ·  " + qsTr("%1 s").arg(entry.exchange.seconds) + (entry.open ? "  ▴" : "  ▾")
            onTapped: entry.folded()
        }
        Item { Layout.fillWidth: true }
        Small {
            objectName: "copy"
            opacity: entry.offers ? 1 : 0
            text: copied.running ? qsTr("Copied") : qsTr("Copy")
            onTapped: { backend.copy(entry.exchange.answer); copied.restart() }
            Timer { id: copied; interval: 1500 }
        }
        Small {
            objectName: "again"
            visible: !entry.exchange.fromPhone
            opacity: entry.offers ? 1 : 0
            text: qsTr("Ask again")
            // Only put back, so it can be changed and never repeats something by a stray click.
            onTapped: entry.askedAgain()
        }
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
