import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import IgittStyle as Styles
import Bookii

// The pen at a glance, or the work going on
Pane {
    implicitHeight: 40
    padding: 0

    background: Rectangle {
        color: Theme.s.background_default
        Line { anchors { left: parent.left; right: parent.right; top: parent.top } }
    }

    RowLayout {
        anchors.fill: parent
        anchors.leftMargin: 12
        anchors.rightMargin: 6
        visible: PenManager.busy
        spacing: Styles.Primitives.spacing.sp150

        Label {
            Layout.maximumWidth: 340
            text: PenManager.step
            elide: Text.ElideRight
        }
        ProgressBar {
            Layout.fillWidth: true
            indeterminate: PenManager.progress < 0
            value: Math.max(0, PenManager.progress)
        }
        Label {
            visible: text !== ""
            text: PenManager.progressText
            color: Theme.textMuted
        }
        IconButton {
            iconName: "x"
            text: qsTr("Cancel")
            onClicked: PenManager.cancel()
        }
    }

    RowLayout {
        anchors.fill: parent
        anchors.leftMargin: 12
        anchors.rightMargin: 12
        visible: !PenManager.busy
        spacing: Styles.Primitives.spacing.sp150

        Icon {
            name: PenManager.connected ? "hard-drive" : "unplug"
            size: 14
            color: Theme.textMuted
        }
        ProgressBar {
            visible: PenManager.connected
            Layout.preferredWidth: 120
            value: PenManager.used
        }
        Label {
            text: PenManager.connected ? PenManager.spaceText : qsTr("No pen connected")
            color: Theme.textMuted
        }
        Item { Layout.fillWidth: true }
        Label {
            visible: PenManager.connected && PenManager.firmware > 0
            color: PenManager.waitingFirmware > 0 ? Theme.s.warning_default : Theme.textMuted
            text: PenManager.waitingFirmware > 0
                  ? qsTr("Firmware %1 · %2 will be installed when you switch the pen on").arg(PenManager.firmware).arg(PenManager.waitingFirmware)
                  : qsTr("Firmware %1").arg(PenManager.firmware)
        }
    }
}
