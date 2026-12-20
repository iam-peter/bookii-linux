import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import IgittStyle as Styles
import Bookii

// Puts a backup back on the pen, with or without its firmware
Dialog {
    id: dialog

    property var backups: []
    readonly property var chosen: backups[list.currentIndex] ?? null
    readonly property bool otherFirmware: chosen !== null && chosen.hasFirmware && chosen.firmware !== PenManager.firmware

    function ask(backups) {
        dialog.backups = backups
        list.currentIndex = 0
        firmware.checked = false
        open()
    }

    title: qsTr("Restore a backup")
    modal: true
    parent: Overlay.overlay
    anchors.centerIn: parent
    width: 480
    closePolicy: Popup.CloseOnEscape

    onAccepted: PenManager.restoreBackup(chosen.folder, firmware.checked && otherFirmware)

    ColumnLayout {
        width: parent.width
        spacing: Styles.Primitives.spacing.sp150

        ComboBox {
            id: list
            Layout.fillWidth: true
            model: dialog.backups
            textRole: "label"
        }
        Label {
            Layout.fillWidth: true
            wrapMode: Text.Wrap
            text: qsTr("Files that are missing on the pen or differ from the backup are put back. What came to the pen later stays.")
        }
        CheckBox {
            id: firmware
            Layout.fillWidth: true
            enabled: dialog.otherFirmware
            text: dialog.chosen === null ? "" : qsTr("Put firmware %1 back, too").arg(dialog.chosen.firmware)
        }
        Hint {
            Layout.fillWidth: true
            text: dialog.chosen === null ? ""
                : !dialog.chosen.hasFirmware ? qsTr("The firmware could not be saved with this backup.")
                : !dialog.otherFirmware ? qsTr("The pen has this firmware already.")
                : qsTr("It is not known whether the pen installs an older version. It carries the same risk as any firmware update, and it needs a pen that still starts.")
        }
    }

    footer: DialogButtons {
        dialog: dialog
        action: qsTr("Restore")
        dangerous: firmware.checked && dialog.otherFirmware
    }
}
