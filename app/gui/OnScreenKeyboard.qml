import QtQuick 2.9
import QtQuick.Controls 2.5

import SdlGamepadKeyNavigation 1.0
import StreamingPreferences 1.0

// Keyboard for entering text with a gamepad or touchscreen in handheld mode.
// Typing with a real keyboard still works while this is open.
Popup {
    property var target: null
    property var acceptCallback: null
    property var systemKeyboardTarget: null
    property bool numeric: false
    property bool shift: false
    property int row: 0
    property int column: 0
    property bool previousUiNavMode: false

    readonly property var textRows: [
        ["1", "2", "3", "4", "5", "6", "7", "8", "9", "0"],
        ["q", "w", "e", "r", "t", "y", "u", "i", "o", "p"],
        ["a", "s", "d", "f", "g", "h", "j", "k", "l", "-"],
        ["z", "x", "c", "v", "b", "n", "m", ".", ":", "_"],
        ["shift", "space", "backspace", "accept"]
    ]
    readonly property var numericRows: [
        ["1", "2", "3"],
        ["4", "5", "6"],
        ["7", "8", "9"],
        ["backspace", "0", "accept"]
    ]
    readonly property var rows: numeric ? numericRows : textRows

    id: keyboard
    parent: Overlay.overlay
    x: Math.round((parent.width - width) / 2)
    y: parent.height - height
    width: Math.min(parent.width, numeric ? 420 : 900)
    padding: 12
    modal: false
    focus: true
    closePolicy: Popup.CloseOnEscape

    // Opens the keyboard to edit a text field. onAccept is called when the user is done.
    // This does nothing outside of handheld mode.
    function edit(textField, onAccept) {
        if (!StreamingPreferences.handheldMode) {
            return
        }

        numeric = (textField.inputMethodHints & Qt.ImhDigitsOnly) !== 0

        // Use the keyboard of the system if there is one. The number pad is
        // still ours, because it's smaller and moves on to the next field.
        if (!numeric && SdlGamepadKeyNavigation.showSystemKeyboard()) {
            systemKeyboardTarget = textField
            return
        }

        target = textField
        acceptCallback = onAccept
        shift = false
        row = 0
        column = 0

        if (!opened) {
            // We need arrow keys to move between our keys
            previousUiNavMode = SdlGamepadKeyNavigation.getUiNavMode()
            SdlGamepadKeyNavigation.setUiNavMode(false)
            open()
        }
    }

    // Close the system keyboard along with the dialog
    readonly property bool systemKeyboardNeeded: systemKeyboardTarget !== null && systemKeyboardTarget.visible
    onSystemKeyboardNeededChanged: {
        if (!systemKeyboardNeeded) {
            SdlGamepadKeyNavigation.hideSystemKeyboard()
            systemKeyboardTarget = null
        }
    }

    function labelFor(key) {
        switch (key) {
        case "shift":
            return "\u21e7"
        case "space":
            return qsTr("Space")
        case "backspace":
            return "\u232b"
        case "accept":
            return qsTr("Done")
        default:
            return shift ? key.toUpperCase() : key
        }
    }

    function insertText(text) {
        target.insert(target.cursorPosition, text)
    }

    function eraseText() {
        if (target.cursorPosition > 0) {
            target.remove(target.cursorPosition - 1, target.cursorPosition)
        }
    }

    function accept() {
        var callback = acceptCallback
        close()
        if (callback) {
            callback()
        }
    }

    function pressKey(key) {
        switch (key) {
        case "shift":
            shift = !shift
            break
        case "space":
            insertText(" ")
            break
        case "backspace":
            eraseText()
            break
        case "accept":
            accept()
            break
        default:
            insertText(labelFor(key))
            shift = false
            break
        }
    }

    function moveRow(delta) {
        var newRow = (row + delta + rows.length) % rows.length

        // Rows can have a different number of keys, so keep the relative position
        column = Math.min(rows[newRow].length - 1,
                          Math.floor((column + 0.5) * rows[newRow].length / rows[row].length))
        row = newRow
    }

    function moveColumn(delta) {
        column = (column + delta + rows[row].length) % rows[row].length
    }

    onOpened: keyArea.forceActiveFocus()

    onAboutToHide: {
        SdlGamepadKeyNavigation.setUiNavMode(previousUiNavMode)
    }

    onClosed: {
        // The dialog may have been closed too, in which case it manages the focus
        if (target && target.visible) {
            target.forceActiveFocus()
        }
    }

    background: Rectangle {
        color: "#202020"
        radius: 8
    }

    contentItem: FocusScope {
        implicitHeight: keyColumn.implicitHeight

        Item {
            id: keyArea
            focus: true

            Keys.onPressed: {
                event.accepted = true
                switch (event.key) {
                case Qt.Key_Up:
                    keyboard.moveRow(-1)
                    break
                case Qt.Key_Down:
                    keyboard.moveRow(1)
                    break
                case Qt.Key_Left:
                    keyboard.moveColumn(-1)
                    break
                case Qt.Key_Right:
                    keyboard.moveColumn(1)
                    break
                case Qt.Key_Return:
                case Qt.Key_Enter:
                    // The gamepad's A button is sent as Return without any text
                    if (event.text === "") {
                        keyboard.pressKey(keyboard.rows[keyboard.row][keyboard.column])
                    }
                    else {
                        keyboard.accept()
                    }
                    break
                case Qt.Key_Menu: // X button
                case Qt.Key_Backspace:
                    keyboard.eraseText()
                    break
                case Qt.Key_Hangup: // Y and Start buttons
                    keyboard.accept()
                    break
                case Qt.Key_PageUp: // LB button
                    keyboard.shift = !keyboard.shift
                    break
                case Qt.Key_Escape:
                    // Handled by the popup
                    event.accepted = false
                    break
                default:
                    if (event.text !== "" && event.text.charCodeAt(0) >= 32) {
                        keyboard.insertText(event.text)
                    }
                    else {
                        event.accepted = false
                    }
                    break
                }
            }
        }

        Column {
            id: keyColumn
            width: parent.width
            spacing: 6

            Label {
                width: parent.width
                height: 40
                font.pixelSize: 24
                horizontalAlignment: Text.AlignHCenter
                verticalAlignment: Text.AlignVCenter
                elide: Text.ElideLeft
                text: keyboard.target ? (keyboard.target.text !== "" ? keyboard.target.text : keyboard.target.placeholderText) : ""
                opacity: keyboard.target && keyboard.target.text !== "" ? 1.0 : 0.5
            }

            Repeater {
                model: keyboard.rows

                Row {
                    readonly property int rowIndex: index
                    readonly property var keys: modelData

                    spacing: 6

                    Repeater {
                        model: keys

                        Rectangle {
                            readonly property bool selected: keyboard.row === rowIndex && keyboard.column === index

                            width: (keyColumn.width - (keys.length - 1) * 6) / keys.length
                            height: 50
                            radius: 6
                            color: selected ? "skyblue" : keyMouseArea.pressed ? "#606060" : "#404040"
                            border.width: modelData === "shift" && keyboard.shift ? 2 : 0
                            border.color: "skyblue"

                            Label {
                                anchors.centerIn: parent
                                text: keyboard.labelFor(modelData)
                                font.pixelSize: 20
                                color: parent.selected ? "black" : "white"
                            }

                            MouseArea {
                                id: keyMouseArea
                                anchors.fill: parent
                                onClicked: {
                                    keyboard.row = rowIndex
                                    keyboard.column = index
                                    keyboard.pressKey(modelData)
                                }
                            }
                        }
                    }
                }
            }

            Row {
                anchors.horizontalCenter: parent.horizontalCenter
                topPadding: 4
                spacing: 16

                GamepadHint { button: "A"; text: qsTr("Type") }
                GamepadHint { button: "B"; text: qsTr("Close") }
                GamepadHint { button: "X"; text: qsTr("Erase") }
                GamepadHint { button: "Y"; text: qsTr("Done") }
            }
        }
    }
}
