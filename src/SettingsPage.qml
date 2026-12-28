import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

Flickable {
    id: page
    signal done()
    contentHeight: column.implicitHeight + 40
    clip: true
    boundsBehavior: Flickable.StopAtBounds
    ScrollBar.vertical: ScrollBar {}

    readonly property color quiet: Qt.alpha(theme.foreground, 0.62)
    readonly property var providers: ["anthropic", "openrouter", "own"]
    property string problem: ""

    function open() {
        provider.currentIndex = Math.max(0, providers.indexOf(backend.provider))
        server.text = backend.server
        key.text = ""
        model.editText = backend.model
        problem = ""
        backend.findPhones()
    }

    // The phone only waits a minute, so the code must be in sight at once.
    Connections {
        target: backend
        function onPhoneChanged() {
            if (backend.pairingCode !== "")
                Qt.callLater(() => page.contentY = Math.max(0, Math.min(phoneHeading.y, page.contentHeight - page.height)))
        }
    }

    component Heading: Label {
        Layout.fillWidth: true
        Layout.topMargin: 18
        font.pixelSize: 16
        font.weight: Font.DemiBold
    }
    component Note: Label {
        Layout.fillWidth: true
        wrapMode: Text.Wrap
        color: page.quiet
        font.pixelSize: 13
        lineHeight: 1.15
    }

    ColumnLayout {
        id: column
        x: 20
        width: page.width - 40
        spacing: 10

        Heading { text: qsTr("AI connection"); Layout.topMargin: 4 }
        Note { text: qsTr("Decides what to press. While a command runs, it is sent the names of your open windows, and the text and pictures of the ones it works in.") }
        ComboBox {
            id: provider
            objectName: "provider"
            Layout.fillWidth: true
            model: ["Anthropic", "OpenRouter", qsTr("My own server")]
            Material.roundedScale: dock.rounding < 0 ? theme.radius : 14
        }
        TextField {
            id: server
            objectName: "server"
            Layout.fillWidth: true
            visible: provider.currentIndex === 2
            placeholderText: qsTr("Address of a Claude-compatible server")
        }
        TextField {
            id: key
            objectName: "key"
            Layout.fillWidth: true
            echoMode: TextInput.Password
            placeholderText: backend.hasKey && page.providers[provider.currentIndex] === backend.provider ? qsTr("API key (saved, leave empty to keep)") : qsTr("API key")
            onAccepted: save.clicked()
        }
        ComboBox {
            id: model
            objectName: "model"
            Layout.fillWidth: true
            editable: true
            model: backend.models
        }
        RowLayout {
            Layout.fillWidth: true
            Choice {
                id: save
                objectName: "save"
                main: true
                text: qsTr("Save connection")
                onClicked: {
                    const chosen = page.providers[provider.currentIndex]
                    // Each provider names its models its own way.
                    const name = chosen === backend.provider ? model.editText : ""
                    page.problem = backend.connectTo(chosen, server.text, key.text, name)
                    if (page.problem === "") {
                        key.text = ""
                        model.editText = backend.model
                        page.problem = qsTr("Saved.")
                    }
                }
            }
            Label {
                objectName: "problem"
                Layout.fillWidth: true
                text: page.problem
                wrapMode: Text.Wrap
                color: page.quiet
                font.pixelSize: 13
            }
        }

        Heading { id: phoneHeading; text: qsTr("Phone") }
        Note {
            text: backend.phoneName !== ""
                  ? (backend.phoneMayUse ? qsTr("Paired with %1. Ask either one to use the other.").arg(backend.phoneName)
                                         : qsTr("Paired with %1. This computer can use the phone, but not the other way round.").arg(backend.phoneName))
                  : qsTr("Pair with Thumbless, so you can use your phone from here and this computer from your phone. Both need Tailscale. On the phone, first turn on Settings > Use from my computer.")
        }
        Repeater {
            model: backend.phoneName === "" && backend.pairingCode === "" ? backend.phones : []
            delegate: RowLayout {
                required property var modelData
                Layout.fillWidth: true
                Label { text: modelData.name; Layout.fillWidth: true; elide: Text.ElideRight }
                Label { visible: !modelData.online; text: qsTr("Offline"); color: page.quiet; font.pixelSize: 13 }
                Choice {
                    visible: modelData.online
                    enabled: backend.pairingCode === ""
                    text: qsTr("Pair")
                    main: true
                    onClicked: backend.pair(modelData.name, modelData.address)
                }
            }
        }
        Note {
            visible: backend.phoneName === "" && backend.phones.length === 0
            text: backend.searching ? qsTr("Looking for your phone…") : qsTr("No Android phone found on your Tailscale network.")
        }
        Rectangle {
            Layout.fillWidth: true
            visible: backend.pairingCode !== ""
            implicitHeight: codes.implicitHeight + 28
            radius: dock.rounding < 0 ? theme.radius : 14
            color: Qt.alpha(theme.accent, 0.14)
            ColumnLayout {
                id: codes
                anchors.fill: parent
                anchors.margins: 14
                Label { objectName: "code"; text: backend.pairingCode; font.pixelSize: 28; font.letterSpacing: 5; font.weight: Font.DemiBold }
                Note { text: qsTr("Look at your phone. Tap Allow there if it shows this same code.") }
            }
        }
        Note { visible: text !== ""; text: backend.phoneMessage; color: theme.foreground }
        RowLayout {
            Choice { visible: backend.phoneName === ""; text: qsTr("Look again"); enabled: !backend.searching; onClicked: backend.findPhones() }
            Choice { visible: backend.phoneName !== ""; text: qsTr("Forget this phone"); onClicked: backend.forgetPhone() }
        }

        Heading { text: qsTr("Reading apps") }
        RowLayout {
            Layout.fillWidth: true
            Note { text: qsTr("Ask apps to list their buttons and fields. It is much quicker and surer than going by pictures. This turns on the desktop's accessibility support, as a screen reader does") }
            Switch { checked: backend.appsDescribe; onToggled: backend.setAppsDescribe(checked) }
        }

        Heading { text: qsTr("Always ready") }
        RowLayout {
            Layout.fillWidth: true
            Note { text: qsTr("Start when I log in, so my phone can always reach this computer") }
            Switch { checked: backend.startsAtLogin; onToggled: backend.setStartsAtLogin(checked) }
        }
        Note { text: qsTr("Once paired, closing the window leaves it running. Ctrl+Q quits.") }
    }
}
