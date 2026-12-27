import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

ApplicationWindow {
    id: win
    // One fixed size, which Hyprland takes as a sign to float the window
    // instead of tiling it among the ones it works on.
    width: 480
    height: 640
    minimumWidth: 480
    maximumWidth: 480
    minimumHeight: 640
    maximumHeight: 640
    visible: false
    title: "Fingerless"
    color: theme.background

    Material.theme: theme.light ? Material.Light : Material.Dark
    Material.accent: theme.accent
    Material.background: theme.background
    Material.foreground: theme.foreground

    readonly property bool rightToLeft: Qt.application.layoutDirection === Qt.RightToLeft
    readonly property color quiet: Qt.alpha(theme.foreground, 0.62)
    readonly property bool asking: backend.question.id !== undefined
    property bool settings: false

    function submit() {
        if (command.text.trim() === "" || backend.busy)
            return
        if (backend.run(command.text))
            command.text = ""
    }
    // Qt.exit, because Qt.quit asks the window to close first, which may only
    // hide it.
    function leave() {
        if (backend.staysOn())
            win.hide()
        else
            Qt.exit(0)
    }
    function showSettings(on) {
        settings = on
        if (on)
            page.open()
        else
            command.forceActiveFocus()
    }

    onClosing: close => { close.accepted = false; leave() }
    onVisibleChanged: {
        if (!visible)
            return
        backend.expect()
        if (!settings)
            command.forceActiveFocus()
    }

    Shortcut { sequences: ["F1", "Ctrl+?"]; onActivated: help.opened ? help.close() : help.open() }
    Shortcut { sequence: "Ctrl+Q"; onActivated: Qt.exit(0) }
    Shortcut { sequence: "Ctrl+W"; onActivated: win.leave() }
    Shortcut { sequence: "Ctrl+N"; enabled: !backend.busy; onActivated: backend.startFresh() }
    Shortcut { sequence: "Ctrl+M"; enabled: !win.asking; onActivated: backend.toggleListening() }
    Shortcut { sequence: "Ctrl+,"; onActivated: win.showSettings(!win.settings) }
    // Never plain Enter: someone typing elsewhere would agree by accident.
    Shortcut { sequence: "Ctrl+Return"; enabled: win.asking && card.ready; onActivated: backend.answer(backend.question.id, true) }
    Shortcut {
        sequence: "Escape"
        enabled: !help.opened
        onActivated: {
            if (win.asking)
                backend.answer(backend.question.id, false)
            else if (backend.listening || backend.hearing)
                backend.cancelListening()
            else if (backend.busy)
                backend.stop()
            else if (win.settings)
                win.showSettings(false)
            else
                win.leave()
        }
    }

    Item {
        anchors.fill: parent
        LayoutMirroring.enabled: win.rightToLeft
        LayoutMirroring.childrenInherit: true

        ColumnLayout {
            anchors.fill: parent
            spacing: 0

            RowLayout {
                Layout.fillWidth: true
                Layout.margins: 16
                Layout.bottomMargin: 10
                spacing: 12
                Hand {
                    implicitWidth: 30
                    ink: theme.foreground
                    working: backend.busy && !win.asking
                    listening: backend.listening
                }
                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 0
                    Label { Layout.fillWidth: true; text: win.settings ? qsTr("Settings") : "Fingerless"; font.pixelSize: 16; font.weight: Font.DemiBold }
                    Label {
                        Layout.fillWidth: true
                        visible: backend.phoneName !== ""
                        text: qsTr("Paired with %1").arg(backend.phoneName)
                        color: win.quiet
                        font.pixelSize: 12
                        elide: Text.ElideRight
                    }
                }
                Choice {
                    visible: !win.settings && backend.log.length > 0
                    enabled: !backend.busy
                    text: qsTr("New")
                    focusPolicy: Qt.NoFocus
                    onClicked: backend.startFresh()
                }
                Choice {
                    objectName: "settingsButton"
                    text: win.settings ? qsTr("Done") : qsTr("Settings")
                    focusPolicy: Qt.NoFocus
                    onClicked: win.showSettings(!win.settings)
                }
            }

            StackLayout {
                Layout.fillWidth: true
                Layout.fillHeight: true
                currentIndex: win.settings ? 1 : 0

                Item {
                    ListView {
                        id: list
                        objectName: "list"
                        anchors.fill: parent
                        anchors.leftMargin: 16
                        anchors.rightMargin: 16
                        clip: true
                        spacing: 18
                        model: backend.log
                        boundsBehavior: Flickable.StopAtBounds
                        ScrollBar.vertical: ScrollBar {}
                        onCountChanged: Qt.callLater(positionViewAtEnd)
                        onContentHeightChanged: Qt.callLater(positionViewAtEnd)
                        delegate: ColumnLayout {
                            id: entry
                            required property var modelData
                            readonly property string answer: modelData.answer !== "" ? modelData.answer : backend.saying
                            width: ListView.view.width
                            spacing: 8
                            Label {
                                visible: entry.modelData.fromPhone
                                Layout.alignment: Qt.AlignRight
                                text: qsTr("From your phone")
                                color: win.quiet
                                font.pixelSize: 11
                            }
                            Label {
                                Layout.alignment: Qt.AlignRight
                                Layout.maximumWidth: entry.width * 0.86
                                text: entry.modelData.command
                                textFormat: Text.PlainText
                                wrapMode: Text.Wrap
                                font.pixelSize: 14
                                padding: 11
                                leftPadding: 14
                                rightPadding: 14
                                background: Rectangle { radius: Math.max(theme.radius, 0); color: Qt.alpha(theme.foreground, 0.09) }
                            }
                            Label {
                                Layout.fillWidth: true
                                visible: entry.answer === ""
                                text: entry.modelData.step
                                textFormat: Text.PlainText
                                color: win.quiet
                                font.pixelSize: 14
                                elide: Text.ElideRight
                            }
                            TextEdit {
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
                                visible: entry.modelData.answer !== "" && entry.modelData.steps > 0
                                text: qsTr("%Ln steps", "", entry.modelData.steps) + "  ·  " + qsTr("%1 s").arg(entry.modelData.seconds)
                                color: win.quiet
                                font.pixelSize: 11
                            }
                        }
                    }

                    ColumnLayout {
                        anchors.centerIn: parent
                        width: parent.width - 56
                        visible: list.count === 0
                        spacing: 10
                        Hand {
                            Layout.alignment: Qt.AlignHCenter
                            Layout.bottomMargin: 14
                            implicitWidth: 92
                            ink: theme.foreground
                            listening: backend.listening
                        }
                        Label {
                            Layout.fillWidth: true
                            horizontalAlignment: Text.AlignHCenter
                            text: qsTr("What should I do?")
                            font.pixelSize: 24
                            font.weight: Font.DemiBold
                        }
                        Label {
                            Layout.fillWidth: true
                            Layout.bottomMargin: 10
                            horizontalAlignment: Text.AlignHCenter
                            wrapMode: Text.Wrap
                            text: qsTr("I can use any app on this computer. I ask before sending, buying, running or deleting anything.")
                            color: win.quiet
                            font.pixelSize: 13
                        }
                        Repeater {
                            model: backend.phoneName === ""
                                   ? [qsTr("Open the calculator and work out 18% of 240"), qsTr("Find a pancake recipe and show it to me")]
                                   : [qsTr("Text someone the link I have open"), qsTr("What did I miss on my phone?")]
                            delegate: Choice {
                                required property string modelData
                                Layout.fillWidth: true
                                text: modelData
                                focusPolicy: Qt.NoFocus
                                onClicked: { command.text = modelData; command.forceActiveFocus() }
                            }
                        }
                    }
                }

                SettingsPage { id: page }
            }

            // The question takes the command line's place until it is answered.
            Rectangle {
                id: card
                objectName: "card"
                Layout.fillWidth: true
                Layout.margins: 12
                visible: win.asking
                implicitHeight: ask.implicitHeight + 32
                radius: theme.radius
                color: Qt.alpha(theme.accent, 0.12)
                border.color: theme.accent
                // A click or key meant for something else mustn't land on Allow.
                property bool ready: false
                readonly property var asked: backend.question.id
                onAskedChanged: { ready = false; if (asked !== undefined) settle.restart() }
                Timer { id: settle; interval: 700; onTriggered: card.ready = true }

                ColumnLayout {
                    id: ask
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.top: parent.top
                    anchors.margins: 16
                    spacing: 10
                    Label {
                        objectName: "questionTitle"
                        Layout.fillWidth: true
                        text: backend.question.title || ""
                        textFormat: Text.PlainText
                        wrapMode: Text.Wrap
                        font.pixelSize: 16
                        font.weight: Font.DemiBold
                    }
                    ScrollView {
                        id: scroller
                        Layout.fillWidth: true
                        Layout.maximumHeight: 220
                        contentWidth: availableWidth
                        Label {
                            width: scroller.availableWidth
                            text: backend.question.detail || ""
                            textFormat: Text.PlainText
                            wrapMode: Text.Wrap
                            font.pixelSize: 14
                        }
                    }
                    RowLayout {
                        Layout.fillWidth: true
                        Choice {
                            objectName: "no"
                            Layout.fillWidth: true
                            text: qsTr("No")
                            focusPolicy: Qt.NoFocus
                            onClicked: backend.answer(backend.question.id, false)
                        }
                        Choice {
                            objectName: "yes"
                            Layout.fillWidth: true
                            main: true
                            enabled: card.ready
                            text: backend.question.yes || ""
                            focusPolicy: Qt.NoFocus
                            onClicked: backend.answer(backend.question.id, true)
                        }
                    }
                }
            }

            Label {
                Layout.fillWidth: true
                Layout.leftMargin: 18
                Layout.rightMargin: 18
                Layout.topMargin: 6
                visible: !win.settings && !win.asking && text !== ""
                text: backend.listening ? qsTr("Listening. Press Ctrl+M or the button when you're done.")
                      : backend.hearing ? qsTr("Working out what you said…")
                      : backend.notice !== "" ? backend.notice : backend.missing
                textFormat: Text.PlainText
                wrapMode: Text.Wrap
                color: win.quiet
                font.pixelSize: 13
            }

            RowLayout {
                Layout.fillWidth: true
                Layout.margins: 12
                visible: !win.settings && !win.asking
                spacing: 8
                TextField {
                    id: command
                    objectName: "command"
                    Layout.fillWidth: true
                    focus: true
                    maximumLength: 4000
                    placeholderText: qsTr("Tell me what to do")
                    onAccepted: win.submit()
                }
                Choice {
                    objectName: "speak"
                    visible: backend.canListen && !backend.busy && (command.text === "" || backend.listening)
                    enabled: !backend.hearing
                    text: backend.listening ? qsTr("Done") : qsTr("Speak")
                    main: backend.listening
                    focusPolicy: Qt.NoFocus
                    onClicked: backend.toggleListening()
                }
                Choice {
                    objectName: "go"
                    visible: backend.busy || (command.text !== "" && !backend.listening)
                    main: true
                    text: backend.busy ? qsTr("Stop") : qsTr("Go")
                    focusPolicy: Qt.NoFocus
                    onClicked: backend.busy ? backend.stop() : win.submit()
                }
            }
        }
    }

    Popup {
        id: help
        objectName: "help"
        anchors.centerIn: Overlay.overlay
        modal: true
        focus: true
        padding: 24
        background: Rectangle {
            color: theme.background
            border.color: theme.colors.selection
            radius: theme.radius
        }
        ColumnLayout {
            spacing: 8
            LayoutMirroring.enabled: win.rightToLeft
            LayoutMirroring.childrenInherit: true
            Repeater {
                model: [
                    { keys: "Enter", action: qsTr("Run the command") },
                    { keys: "Ctrl+M", action: qsTr("Speak, then again when done") },
                    { keys: "Ctrl+Enter", action: qsTr("Allow what it asks") },
                    { keys: "Esc", action: qsTr("Say no, stop, or close") },
                    { keys: "Ctrl+N", action: qsTr("Start afresh") },
                    { keys: "Ctrl+,", action: qsTr("Settings") },
                    { keys: "Ctrl+W", action: qsTr("Close the window") },
                    { keys: "Ctrl+Q", action: qsTr("Quit") }
                ]
                delegate: RowLayout {
                    required property var modelData
                    spacing: 20
                    Label { Layout.preferredWidth: 88; text: modelData.keys; color: theme.accent; font.bold: true }
                    Label { text: modelData.action }
                }
            }
        }
    }
}
