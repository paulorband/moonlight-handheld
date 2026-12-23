import QtQuick 2.9
import QtQuick.Controls 2.2

// A gamepad button name followed by what it does
Row {
    property string button
    property string text

    spacing: 8

    Rectangle {
        anchors.verticalCenter: parent.verticalCenter
        height: 24
        width: Math.max(height, buttonLabel.implicitWidth + 14)
        radius: height / 2
        color: "#505050"

        Label {
            id: buttonLabel
            anchors.centerIn: parent
            text: parent.parent.button
            color: "skyblue"
            font.bold: true
            font.pixelSize: 14
        }
    }

    Label {
        anchors.verticalCenter: parent.verticalCenter
        text: parent.text
        font.pixelSize: 15
    }
}
