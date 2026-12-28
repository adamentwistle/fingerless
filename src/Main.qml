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

    // What was asked before, the last one last, for the Up key. It goes when the app does.
    property var past: []
    property int back: 0 // how many steps into it the command line is
    property string draft: ""

    function submit() {
        const asked = command.text.trim()
        if (asked === "")
            return
        // While one is going, what is typed is meant for it.
        if (backend.busy ? backend.add(asked) : backend.run(asked)) {
            past = past.filter(one => one !== asked).concat([asked]).slice(-50)
            back = 0
            command.text = ""
        }
    }
    function recall(step) {
        const next = Math.max(0, Math.min(past.length, back + step))
        if (next === back)
            return
        if (back === 0)
            draft = command.text
        back = next
        command.text = back === 0 ? draft : past[past.length - back]
        command.cursorPosition = command.text.length
    }

    function putBack(words) {
        command.text = words
        back = 0
        command.cursorPosition = words.length
        command.forceActiveFocus()
    }

    // What the user said, on their side.
    component Said: Label {
        Layout.alignment: Qt.AlignRight
        Layout.maximumWidth: (parent ? parent.width : 0) * 0.86
        textFormat: Text.PlainText
        wrapMode: Text.Wrap
        font.pixelSize: 14
        padding: 11
        leftPadding: 14
        rightPadding: 14
        background: Rectangle { radius: Math.max(theme.radius, 0); color: Qt.alpha(theme.foreground, 0.09) }
    }
    // Something to do with an answer, in small print below it.
    component Small: Label {
        id: small
        signal tapped()
        color: over.hovered ? theme.foreground : win.quiet
        font.pixelSize: 11
        Accessible.role: Accessible.Button
        Accessible.name: text
        Accessible.onPressAction: tapped()
        HoverHandler { id: over; cursorShape: Qt.PointingHandCursor }
        TapHandler { onTapped: small.tapped() }
    }

    // A command's answer opens to show its steps.
    property var unfolded: ({})
    function fold(key) {
        list.following = false // The steps open below what was clicked.
        const now = Object.assign({}, unfolded)
        now[key] = !now[key]
        unfolded = now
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

    // How long the command has been going, and a slow pulse while it does. Neither runs out of sight.
    property int seconds: 0
    property real pulse: 1
    Timer {
        interval: 500
        repeat: true
        triggeredOnStart: true
        running: backend.busy && win.visible
        onTriggered: win.seconds = Math.max(0, Date.now() / 1000 - backend.began)
    }
    SequentialAnimation on pulse {
        running: backend.busy && !win.asking && win.visible
        loops: Animation.Infinite
        NumberAnimation { to: 0; duration: 600; easing.type: Easing.InOutSine }
        NumberAnimation { to: 1; duration: 600; easing.type: Easing.InOutSine }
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
                    visible: !win.settings && list.count > 0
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
                        ScrollBar.vertical: ScrollBar { id: bar }
                        // Keeps to the end as an answer grows, unless the user has scrolled up to read something.
                        property bool following: true
                        onContentYChanged: if (moving || bar.pressed) following = atYEnd
                        onCountChanged: { following = true; Qt.callLater(positionViewAtEnd) }
                        onContentHeightChanged: if (following) Qt.callLater(positionViewAtEnd)
                        delegate: ColumnLayout {
                            id: entry
                            required property var exchange
                            required property int index
                            readonly property int key: exchange.id
                            readonly property bool open: win.unfolded[key] === true
                            readonly property string answer: exchange.answer !== "" ? exchange.answer : backend.saying
                            readonly property string links: backend.linked(answer, theme.foreground)
                            // What can be done with an answer is offered on the newest, and on the one pointed at.
                            readonly property bool offers: index === list.count - 1 || pointed.hovered
                            HoverHandler { id: pointed }
                            width: ListView.view.width
                            spacing: 8
                            Label {
                                visible: entry.exchange.fromPhone
                                Layout.alignment: Qt.AlignRight
                                text: qsTr("From your phone")
                                color: win.quiet
                                font.pixelSize: 11
                            }
                            Said { text: entry.exchange.command }
                            Repeater {
                                model: entry.exchange.added
                                delegate: Said {
                                    required property string modelData
                                    objectName: "added"
                                    text: modelData
                                }
                            }
                            RowLayout {
                                Layout.fillWidth: true
                                visible: entry.answer === ""
                                spacing: 10
                                Rectangle {
                                    implicitWidth: 7
                                    implicitHeight: 7
                                    radius: 3.5
                                    color: theme.accent
                                    opacity: win.asking ? 1 : 0.35 + 0.65 * win.pulse
                                }
                                Label {
                                    Layout.fillWidth: true
                                    text: win.asking ? qsTr("Waiting for you") : entry.exchange.step
                                    textFormat: Text.PlainText
                                    color: win.quiet
                                    font.pixelSize: 14
                                    elide: Text.ElideRight
                                }
                                Label {
                                    visible: win.seconds > 2
                                    text: qsTr("%1 s").arg(win.seconds)
                                    color: win.quiet
                                    font.pixelSize: 12
                                    font.features: { "tnum": 1 }
                                }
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
                                visible: entry.exchange.answer !== ""
                                spacing: 16
                                Small {
                                    id: summary
                                    objectName: "summary"
                                    visible: entry.exchange.answer !== "" && entry.exchange.steps.length > 0
                                    text: qsTr("%Ln steps", "", entry.exchange.steps.length) + "  ·  " + qsTr("%1 s").arg(entry.exchange.seconds) + (entry.open ? "  ▴" : "  ▾")
                                    onTapped: win.fold(entry.key)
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
                                    opacity: entry.offers ? 1 : 0
                                    visible: !entry.exchange.fromPhone
                                    text: qsTr("Ask again")
                                    // Only put back, so it can be changed and never repeats something by a stray click.
                                    onTapped: win.putBack(entry.exchange.command)
                                }
                            }
                            Repeater {
                                model: entry.open && summary.visible ? entry.exchange.steps : []
                                delegate: Label {
                                    required property string modelData
                                    required property int index
                                    Layout.fillWidth: true
                                    Layout.topMargin: index === 0 ? 0 : -3
                                    text: (index + 1) + ".  " + modelData
                                    textFormat: Text.PlainText
                                    color: win.quiet
                                    font.pixelSize: 12
                                    elide: Text.ElideRight
                                }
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
                        Choice {
                            objectName: "setUp"
                            visible: !backend.hasKey
                            Layout.alignment: Qt.AlignHCenter
                            main: true
                            text: qsTr("Add an AI connection")
                            onClicked: win.showSettings(true)
                        }
                        Repeater {
                            model: !backend.hasKey ? [] : backend.phoneName === ""
                                   ? [qsTr("Open the calculator and work out 18% of 240"), qsTr("Find a pancake recipe and show it to me")]
                                   : [qsTr("Text someone the link I have open"), qsTr("What did I miss on my phone?")]
                            delegate: Choice {
                                required property string modelData
                                Layout.fillWidth: true
                                text: modelData
                                focusPolicy: Qt.NoFocus
                                onClicked: win.putBack(modelData)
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
                        Column {
                            width: scroller.availableWidth
                            spacing: 8
                            Label {
                                width: parent.width
                                readonly property var parts: [backend.question.where, backend.question.why].filter(part => part)
                                text: parts.length > 0 ? parts.join("\n") : backend.question.detail || ""
                                textFormat: Text.PlainText
                                wrapMode: Text.Wrap
                                font.pixelSize: 14
                                lineHeight: 1.15
                                opacity: 0.8
                            }
                            // The exact words that are there, set apart from what the model says about them.
                            Label {
                                objectName: "questionWords"
                                width: parent.width
                                visible: text !== ""
                                text: backend.question.words || ""
                                textFormat: Text.PlainText
                                wrapMode: Text.Wrap
                                font.pixelSize: 15
                                padding: 10
                                leftPadding: 13
                                rightPadding: 13
                                background: Rectangle { radius: theme.radius; color: Qt.alpha(theme.foreground, 0.1) }
                            }
                        }
                    }
                    RowLayout {
                        Layout.fillWidth: true
                        Layout.topMargin: 4
                        spacing: 8
                        Choice {
                            objectName: "no"
                            Layout.fillWidth: true
                            Layout.preferredWidth: 1
                            text: qsTr("No")
                            keys: "Esc"
                            focusPolicy: Qt.NoFocus
                            onClicked: backend.answer(backend.question.id, false)
                        }
                        Choice {
                            objectName: "yes"
                            Layout.fillWidth: true
                            Layout.preferredWidth: 1
                            main: true
                            enabled: card.ready
                            text: backend.question.yes || ""
                            keys: "Ctrl+Enter"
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
                      : backend.notice !== "" ? backend.notice
                      : backend.hasKey || list.count > 0 ? backend.missing : ""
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
                    implicitHeight: 46
                    leftPadding: 14
                    rightPadding: 14
                    topPadding: 0
                    bottomPadding: 0
                    verticalAlignment: TextInput.AlignVCenter
                    font.pixelSize: 15
                    Accessible.name: qsTr("Tell me what to do")
                    background: Rectangle {
                        radius: theme.radius
                        color: Qt.alpha(theme.foreground, 0.06)
                        border.width: command.activeFocus ? 2 : 1
                        border.color: command.activeFocus ? theme.accent : Qt.alpha(theme.foreground, 0.2)
                        // Material's own floats up into a label, which a line this plain doesn't need.
                        Label {
                            anchors.fill: parent
                            anchors.leftMargin: 14
                            anchors.rightMargin: 14
                            visible: command.text === "" && command.preeditText === ""
                            verticalAlignment: Text.AlignVCenter
                            text: backend.busy ? qsTr("Add something, or change your mind") : win.past.length > 0 ? qsTr("Tell me what to do, or press Up for the last one") : qsTr("Tell me what to do")
                            color: win.quiet
                            font.pixelSize: 15
                            elide: Text.ElideRight
                        }
                    }
                    onAccepted: win.submit()
                    onTextEdited: win.back = 0
                    Keys.onUpPressed: win.recall(1)
                    Keys.onDownPressed: win.recall(-1)
                }
                Choice {
                    objectName: "speak"
                    implicitHeight: 46
                    visible: backend.canListen && backend.hasKey && !backend.busy && (command.text === "" || backend.listening)
                    enabled: !backend.hearing
                    text: backend.listening ? qsTr("Done") : qsTr("Speak")
                    main: backend.listening
                    focusPolicy: Qt.NoFocus
                    onClicked: backend.toggleListening()
                }
                Choice {
                    objectName: "add"
                    implicitHeight: 46
                    visible: backend.busy && command.text !== ""
                    main: true
                    text: qsTr("Add")
                    focusPolicy: Qt.NoFocus
                    onClicked: win.submit()
                }
                Choice {
                    objectName: "go"
                    implicitHeight: 46
                    keys: backend.busy ? "Esc" : ""
                    visible: backend.busy || (command.text !== "" && !backend.listening)
                    main: !backend.busy || command.text === ""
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
        // Material dims what is behind with a pale grey on dark themes.
        Overlay.modal: Rectangle { color: Qt.rgba(0, 0, 0, 0.55) }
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
                    { keys: "Enter", action: qsTr("Run the command, or add to it") },
                    { keys: "Up, Down", action: qsTr("Go through earlier commands") },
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
