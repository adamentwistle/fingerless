import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

// A small dock at the top of the screen: one line, which opens downwards when
// there is something to show and closes again when there isn't.
ApplicationWindow {
    id: win
    // The least and the most it may be are always the same, which Hyprland takes
    // as a sign to float the window instead of tiling it among the ones it works on.
    width: 480
    height: 60
    minimumWidth: 480
    maximumWidth: 480
    minimumHeight: 60
    maximumHeight: 60
    visible: false
    title: "Fingerless"
    color: "transparent"
    // Where the desktop leaves title bars to the app, Qt would draw one.
    flags: Qt.Window | Qt.FramelessWindowHint

    Material.theme: theme.light ? Material.Light : Material.Dark
    Material.accent: theme.accent
    Material.background: theme.background
    Material.foreground: theme.foreground

    readonly property bool rightToLeft: Qt.application.layoutDirection === Qt.RightToLeft
    readonly property color quiet: Qt.alpha(theme.foreground, 0.62)
    readonly property real corner: dock.rounding < 0 ? theme.radius : dock.rounding
    readonly property bool asking: backend.question.id !== undefined
    readonly property bool hearing: backend.listening || backend.hearing
    property bool settings: false
    property bool earlier: false // whether everything said before shows too, or only the last answer

    // What shows below the line, if anything.
    readonly property string showing: asking ? "question"
                                      : settings ? "settings"
                                      : backend.busy && backend.saying === "" || hearing ? ""
                                      : backend.log.length > 0 ? "answer"
                                      : !backend.hasKey ? "welcome" : ""
    readonly property real below: showing === "question" ? card.implicitHeight + 14
                                  : showing === "settings" ? 480
                                  : showing === "answer" ? Math.min(list.contentHeight, 380) + foot.height + 28
                                  : showing === "welcome" ? welcome.implicitHeight + 20 : 0
    // Even, so half of any change is a whole pixel.
    readonly property int wanted: 2 * Math.ceil(Math.max(line.height + (note.visible ? note.height : 0) + below,
                                                         help.visible ? help.implicitHeight + 24 : 0) / 2)
    // What was last asked for. The height itself can lag behind while the desktop catches up.
    property int fitted: 60
    onWantedChanged: Qt.callLater(fit)
    Component.onCompleted: fit()
    function fit() {
        const by = wanted - fitted
        if (by === 0)
            return
        // The least may never be more than the most, not even in between.
        if (by > 0) {
            maximumHeight = wanted
            minimumHeight = wanted
        } else {
            minimumHeight = wanted
            maximumHeight = wanted
        }
        height = wanted
        fitted = wanted
        if (visible)
            dock.grew(by)
    }

    // What was asked before, the last one last, for the Up key. It goes when the app does.
    property var past: []
    property int back: 0 // how many steps into it the command line is
    property string draft: ""

    function submit() {
        const asked = command.text.trim()
        // While one is going, what is typed is meant for it.
        const more = backend.busy
        if (asked === "")
            adding = false
        else if (more ? backend.add(asked) : backend.run(asked)) {
            adding = false
            if (!more)
                earlier = false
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

    // Whether the line is taking more words for the command that is going.
    property bool adding: false
    readonly property bool working: backend.busy
    onWorkingChanged: {
        adding = false
        Qt.callLater(takeKeys) // Once the line shows what it is going to.
    }
    function addMore(words) {
        adding = true
        command.insert(command.length, words)
        takeKeys()
    }
    function takeKeys() {
        if (!settings)
            (command.visible ? command : status).forceActiveFocus()
    }

    // A command's answer opens to show its steps.
    property var unfolded: ({})
    function fold(key) {
        list.following = false // The steps open below what was clicked.
        const now = Object.assign({}, unfolded)
        now[key] = !now[key]
        unfolded = now
    }

    function startFresh() {
        earlier = false
        backend.startFresh()
    }

    // Qt.exit, because Qt.quit asks the window to close first, which may only
    // hide it.
    function leave() {
        if (!backend.staysOn()) {
            if (backend.busy)
                return Qt.exit(0)
            // It opens again as new, only without the wait.
            backend.cancelListening()
            startFresh()
            settings = false
            adding = false
            back = 0
            command.text = ""
        }
        win.hide()
    }
    // Ready for the next time, but not for good unless that was asked for.
    Timer {
        objectName: "resting"
        interval: 30 * 60 * 1000
        repeat: true
        running: !win.visible && win.opened
        onTriggered: if (!backend.staysOn() && !backend.busy) Qt.exit(0)
    }
    property bool opened: false
    function showSettings(on) {
        settings = on
        if (on)
            page.open()
        else
            takeKeys()
    }

    // How long the command has been going. It doesn't run out of sight.
    property int seconds: 0
    Timer {
        interval: 500
        repeat: true
        triggeredOnStart: true
        running: backend.busy && win.visible
        onTriggered: win.seconds = Math.max(0, Date.now() / 1000 - backend.log[backend.log.length - 1].began)
    }

    onClosing: close => { close.accepted = false; leave() }
    onVisibleChanged: {
        if (!visible)
            return
        opened = true
        backend.expect()
        takeKeys()
    }

    Shortcut { sequences: ["F1", "Ctrl+?"]; onActivated: help.opened ? help.close() : help.open() }
    Shortcut { sequence: "Ctrl+Q"; onActivated: Qt.exit(0) }
    Shortcut { sequence: "Ctrl+W"; onActivated: win.leave() }
    Shortcut { sequence: "Ctrl+N"; enabled: !backend.busy; onActivated: win.startFresh() }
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

    Rectangle {
        objectName: "dock"
        anchors.fill: parent
        radius: win.corner
        color: theme.background
        border.color: win.asking || backend.listening ? theme.accent : Qt.alpha(theme.foreground, 0.14)
        Behavior on border.color { ColorAnimation { duration: 180 } }
    }

    Item {
        anchors.fill: parent
        LayoutMirroring.enabled: win.rightToLeft
        LayoutMirroring.childrenInherit: true

        RowLayout {
            id: line
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.leftMargin: 18
            anchors.rightMargin: 12
            height: 60
            spacing: 6
            Hand {
                Layout.rightMargin: 8
                implicitWidth: 28
                ink: theme.foreground
                working: backend.busy && !win.asking
                listening: backend.listening
            }
            TextField {
                id: command
                objectName: "command"
                Layout.fillWidth: true
                visible: !win.settings && (!backend.busy || win.adding) && !win.hearing
                focus: true
                maximumLength: 4000
                implicitHeight: 44
                leftPadding: 0
                rightPadding: 0
                topPadding: 0
                bottomPadding: 0
                verticalAlignment: TextInput.AlignVCenter
                font.pixelSize: 16
                Accessible.name: qsTr("Tell me what to do")
                background: Item {
                    // Material's own floats up into a label, which a line this plain doesn't need.
                    Label {
                        anchors.fill: parent
                        visible: command.text === "" && command.preeditText === ""
                        verticalAlignment: Text.AlignVCenter
                        text: backend.busy ? qsTr("Add something, or change your mind") : qsTr("Tell me what to do")
                        color: win.quiet
                        font.pixelSize: 16
                        elide: Text.ElideRight
                    }
                }
                onAccepted: win.submit()
                onTextEdited: {
                    win.back = 0
                    if (text.length === 1)
                        backend.connectAhead()
                }
                Keys.onUpPressed: win.recall(1)
                Keys.onDownPressed: win.recall(-1)
            }
            // What it is doing takes the command's place while it can't take another.
            ColumnLayout {
                id: status
                Layout.fillWidth: true
                visible: !command.visible
                // Typing is enough to say more.
                Keys.onPressed: event => {
                    if (backend.busy && !win.asking && !win.settings && /^[^\x00-\x20\x7f]/.test(event.text) && !(event.modifiers & (Qt.ControlModifier | Qt.AltModifier | Qt.MetaModifier))) {
                        win.addMore(event.text)
                        event.accepted = true
                    }
                }
                spacing: 1
                Label {
                    Layout.fillWidth: true
                    visible: backend.busy && !win.settings
                    readonly property var last: backend.busy ? backend.log[backend.log.length - 1] : null
                    text: last === null ? "" : last.added.length > 0 ? last.added[last.added.length - 1] : last.command
                    textFormat: Text.PlainText
                    color: win.quiet
                    font.pixelSize: 12
                    elide: Text.ElideRight
                }
                Label {
                    objectName: "status"
                    Layout.fillWidth: true
                    text: win.settings && !win.asking ? qsTr("Settings")
                          : backend.listening ? qsTr("Listening…")
                          : backend.hearing ? qsTr("Working out what you said…")
                          : win.asking ? qsTr("Waiting for you")
                          : backend.busy ? backend.log[backend.log.length - 1].step : ""
                    textFormat: Text.PlainText
                    font.pixelSize: 15
                    font.weight: Font.Medium
                    elide: Text.ElideRight
                }
            }
            Label {
                visible: backend.busy && !win.asking && !win.settings && !win.adding && win.seconds > 2
                Layout.rightMargin: 4
                text: qsTr("%1 s").arg(win.seconds)
                color: win.quiet
                font.pixelSize: 12
                font.features: { "tnum": 1 }
            }
            Glyph {
                objectName: "speak"
                visible: !win.settings && !win.asking && backend.canListen && backend.hasKey && !backend.busy && (command.text === "" || backend.listening)
                enabled: !backend.hearing
                main: backend.listening
                text: backend.listening ? qsTr("Done") : qsTr("Speak")
                drawing: backend.listening ? "M5 12.5 L10 17.5 L19 7.5" : "M12 3 A3 3 0 0 1 15 6 V11 A3 3 0 0 1 9 11 V6 A3 3 0 0 1 12 3 Z M5.5 11 A6.5 6.5 0 0 0 18.5 11 M12 17.5 V21"
                onClicked: backend.toggleListening()
            }
            Glyph {
                objectName: "go"
                visible: command.visible && command.text !== ""
                main: true
                text: qsTr("Go")
                drawing: "M12 19 V5 M6 11 L12 5 L18 11"
                onClicked: win.submit()
            }
            Glyph {
                objectName: "add"
                visible: backend.busy && !win.asking && !win.settings && !win.adding
                text: qsTr("Add something, or change your mind")
                drawing: "M12 6 V18 M6 12 H18"
                onClicked: win.addMore("")
            }
            Glyph {
                objectName: "stop"
                visible: backend.busy && !win.asking
                main: !win.adding
                solid: true
                text: qsTr("Stop")
                drawing: "M8.5 6.5 H15.5 A2 2 0 0 1 17.5 8.5 V15.5 A2 2 0 0 1 15.5 17.5 H8.5 A2 2 0 0 1 6.5 15.5 V8.5 A2 2 0 0 1 8.5 6.5 Z"
                onClicked: backend.stop()
            }
            Glyph {
                objectName: "settingsButton"
                visible: win.settings ? !win.asking : command.visible && command.text === "" && !backend.busy
                text: win.settings ? qsTr("Done") : qsTr("Settings")
                drawing: win.settings ? "M6.5 6.5 L17.5 17.5 M17.5 6.5 L6.5 17.5" : "M4 8 H11 M17 8 H20 M14 5.5 A2.5 2.5 0 1 1 14 10.5 A2.5 2.5 0 1 1 14 5.5 M4 16 H7 M13 16 H20 M10 13.5 A2.5 2.5 0 1 1 10 18.5 A2.5 2.5 0 1 1 10 13.5"
                onClicked: win.showSettings(!win.settings)
            }
        }

        Label {
            id: note
            anchors.top: line.bottom
            anchors.left: parent.left
            anchors.right: parent.right
            topPadding: 0
            bottomPadding: 16
            leftPadding: 20
            rightPadding: 20
            visible: !win.settings && !win.asking && text !== ""
            text: backend.notice !== "" ? backend.notice : backend.hasKey || backend.log.length > 0 ? backend.missing : ""
            textFormat: Text.PlainText
            wrapMode: Text.Wrap
            color: win.quiet
            font.pixelSize: 13
        }

        Item {
            id: answers
            anchors.top: note.visible ? note.bottom : line.bottom
            anchors.bottom: parent.bottom
            anchors.left: parent.left
            anchors.right: parent.right
            visible: win.showing === "answer"
            ListView {
                id: list
                objectName: "list"
                anchors.fill: parent
                anchors.leftMargin: 20
                anchors.rightMargin: 20
                anchors.bottomMargin: foot.height + 28
                clip: true
                spacing: 20
                cacheBuffer: 2000
                model: win.earlier ? backend.log : backend.log.slice(-1)
                boundsBehavior: Flickable.StopAtBounds
                ScrollBar.vertical: ScrollBar { id: bar; parent: answers; x: win.rightToLeft ? 4 : answers.width - width - 4; height: list.height }
                // Keeps to the end as an answer grows, unless the user has scrolled up to read something.
                property bool following: true
                onContentYChanged: if (moving || bar.pressed) following = atYEnd
                onCountChanged: { following = true; Qt.callLater(positionViewAtEnd) }
                onContentHeightChanged: if (following) Qt.callLater(positionViewAtEnd)
                onHeightChanged: if (following) Qt.callLater(positionViewAtEnd)
                delegate: Exchange {
                    required property var modelData
                    required property int index
                    newest: index === list.count - 1
                    onAskedAgain: win.putBack(modelData.command)
                    readonly property string key: modelData.began + "/" + modelData.command
                    width: ListView.view.width
                    exchange: modelData
                    saying: backend.saying
                    open: win.unfolded[key] === true
                    onFolded: win.fold(key)
                }
            }
            RowLayout {
                id: foot
                anchors.bottom: parent.bottom
                anchors.right: parent.right
                anchors.left: parent.left
                anchors.leftMargin: 20
                anchors.rightMargin: 20
                anchors.bottomMargin: 16
                height: visible ? 32 : 0
                visible: !backend.busy
                spacing: 6
                Choice {
                    objectName: "earlier"
                    visible: backend.log.length > 1
                    implicitHeight: 32
                    text: win.earlier ? qsTr("Hide earlier") : qsTr("Show earlier")
                    focusPolicy: Qt.NoFocus
                    onClicked: win.earlier = !win.earlier
                }
                Item { Layout.fillWidth: true }
                Choice {
                    objectName: "new"
                    implicitHeight: 32
                    text: qsTr("New")
                    focusPolicy: Qt.NoFocus
                    onClicked: win.startFresh()
                }
            }
        }

        ColumnLayout {
            id: welcome
            anchors.top: note.visible ? note.bottom : line.bottom
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.leftMargin: 20
            anchors.rightMargin: 20
            visible: win.showing === "welcome"
            spacing: 14
            Label {
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                text: qsTr("I can use any app on this computer. I ask before sending, buying, running or deleting anything.")
                color: win.quiet
                font.pixelSize: 14
                lineHeight: 1.15
            }
            Choice {
                objectName: "setUp"
                Layout.fillWidth: true
                main: true
                text: qsTr("Add an AI connection")
                onClicked: win.showSettings(true)
            }
        }

        SettingsPage {
            id: page
            anchors.top: line.bottom
            anchors.bottom: parent.bottom
            anchors.bottomMargin: 12
            anchors.left: parent.left
            anchors.right: parent.right
            visible: win.showing === "settings"
        }

        // The question opens below the line until it is answered.
        Item {
            id: card
            objectName: "card"
            anchors.top: note.visible ? note.bottom : line.bottom
            anchors.left: parent.left
            anchors.right: parent.right
            visible: win.showing === "question"
            implicitHeight: ask.implicitHeight + 8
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
                anchors.leftMargin: 20
                anchors.rightMargin: 20
                anchors.topMargin: 4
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
                            background: Rectangle { radius: Math.min(14, win.corner); color: Qt.alpha(theme.foreground, 0.08) }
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

        // A glint along the lower edge while it works.
        Item {
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.bottom: parent.bottom
            anchors.leftMargin: 28
            anchors.rightMargin: 28
            height: 2
            clip: true
            visible: backend.busy && !win.asking
            Rectangle {
                id: glint
                width: 140
                height: 2
                gradient: Gradient {
                    orientation: Gradient.Horizontal
                    GradientStop { position: 0; color: Qt.alpha(theme.accent, 0) }
                    GradientStop { position: 0.5; color: theme.accent }
                    GradientStop { position: 1; color: Qt.alpha(theme.accent, 0) }
                }
                NumberAnimation on x {
                    running: backend.busy && !win.asking && win.visible
                    from: -140
                    to: win.width - 56
                    duration: 1600
                    easing.type: Easing.InOutSine
                    loops: Animation.Infinite
                }
            }
        }
    }

    Popup {
        id: help
        objectName: "help"
        // Material dims what is behind with a pale grey on dark themes.
        Overlay.modal: Rectangle { color: Qt.rgba(0, 0, 0, 0.55); radius: win.corner }
        anchors.centerIn: Overlay.overlay
        modal: true
        focus: true
        padding: 24
        background: Rectangle {
            color: theme.background
            border.color: theme.colors.selection
            radius: Math.min(20, win.corner)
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
