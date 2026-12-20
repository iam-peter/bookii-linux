import QtCore
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import IgittStyle as Styles
import Bookii

ApplicationWindow {
    id: win

    property int page: 0
    property bool closing: false

    width: 1080
    height: 700
    minimumWidth: 820
    minimumHeight: 480
    visible: true
    title: "BOOKii"
    font: Theme.uiFont

    Settings {
        category: "window"
        property alias width: win.width
        property alias height: win.height
    }

    // Plain Text items use the application font
    readonly property font uiFont: Theme.uiFont
    onUiFontChanged: Fonts.setApplicationFont(uiFont)
    Component.onCompleted: Fonts.setApplicationFont(uiFont)

    onClosing: close => {
        if (!PenManager.busy)
            return
        close.accepted = false
        confirmDialog.ask(qsTr("Work is still going on"), qsTr("Stop it and close the window?"), qsTr("Stop and close"), true, () => {
            win.closing = true
            if (PenManager.busy)
                PenManager.cancel()
            else
                win.close()
        })
    }

    function askToRemove() {
        const names = PenManager.titles.selectedNames()
        confirmDialog.ask(names.length === 1 ? qsTr("Remove this title from the pen?") : qsTr("Remove %1 titles from the pen?").arg(names.length),
                    confirmDialog.some(names) + "\n\n" + (names.length === 1 ? qsTr("You can download it again later.")
                                                                      : qsTr("You can download them again later.")), qsTr("Remove"), true,
                    () => PenManager.removeSelected())
    }

    Connections {
        target: PenManager
        function onBusyChanged() {
            if (win.closing && !PenManager.busy)
                win.close()
        }
        function onFailed(title, text) { confirmDialog.tell(title, text) }
        function onFinished(text) { toast.show(text) }
        function onEjected() { confirmDialog.tell(qsTr("The pen is ready"), qsTr("You can unplug it now.")) }
        function onSyncPlanned(jobs, note) {
            const more = note === "" ? "" : "\n\n" + note
            if (jobs.length === 0)
                confirmDialog.tell(qsTr("Nothing to download"), qsTr("Every title on the pen is up to date.") + more)
            else
                confirmDialog.ask(jobs.length === 1 ? qsTr("Download this title?") : qsTr("Download %1 titles?").arg(jobs.length),
                            confirmDialog.some(jobs) + more, qsTr("Download"), false, () => PenManager.startSync())
        }
        function onFirmwareChecked(outdated, have, newest) {
            if (!outdated)
                confirmDialog.tell(qsTr("No update needed"), qsTr("The pen has the newest firmware (%1) already.").arg(newest))
            else
                confirmDialog.ask(qsTr("Update the firmware from %1 to %2?").arg(have).arg(newest),
                            qsTr("A few pens have been reported dead after a firmware update, and there is no known way to revive them. If yours works well, you can leave it as it is.\n\nFirst, everything on the pen is copied to this computer, together with the maker's file of firmware %1. That saves your files, but it does not help if the pen no longer starts.\n\nCharge the pen fully before you go ahead. The update is only put on the pen now; the pen installs it itself when you switch it on afterwards.").arg(have),
                            qsTr("Back up and update"), true, () => PenManager.startFirmware())
        }
        function onFirmwareStaged(steps) { confirmDialog.tell(qsTr("The firmware is on the pen, but not installed yet"), steps) }
        function onNoWayBack(reason) {
            confirmDialog.ask(qsTr("Update without a way back?"),
                        qsTr("The files on the pen are saved, but not its present firmware:") + " " + reason + "\n\n"
                        + qsTr("After the update you could not go back to it."),
                        qsTr("Update all the same"), true, () => PenManager.startFirmware(true))
        }
        function onBackupMade(folder, problem) {
            confirmDialog.tell(qsTr("The pen is backed up"), folder
                         + (problem === "" ? "" : "\n\n" + qsTr("The firmware is not in it:") + " " + problem))
        }
        function onUsageRead(uses) {
            if (uses.length === 0)
                confirmDialog.tell(qsTr("Nothing to send"), qsTr("The pen's usage log is empty."))
            else
                confirmDialog.ask(qsTr("Send the usage report to the maker of the pen?"),
                            qsTr("The numbers of these titles are sent, one for each use, and the log on the pen is emptied:") + "\n\n" + confirmDialog.some(uses),
                            qsTr("Send"), false, () => PenManager.sendUsage())
        }
        function onVideoFound(url) {
            toast.show(qsTr("Opening the video in your browser"))
            Qt.openUrlExternally(url)
        }
    }

    Shortcut { sequences: [StandardKey.Refresh]; onActivated: PenManager.refresh() }
    Shortcut { sequences: [StandardKey.Quit]; onActivated: win.close() }
    Shortcut { sequence: "Ctrl+,"; onActivated: settings.open() }

    component PageTab: TabButton {
        property string iconName
        styles: [Styles.TabStyle.segment]
        icon.source: Icons.source(iconName)
        width: implicitWidth
    }

    header: ToolBar {
        implicitHeight: Styles.Primitives.size.s32 + 2 * Styles.Primitives.spacing.sp075
        RowLayout {
            anchors.fill: parent
            anchors.leftMargin: Theme.gap
            anchors.rightMargin: 6
            spacing: Styles.Primitives.spacing.sp050

            TabBar {
                id: tabs
                currentIndex: win.page
                onCurrentIndexChanged: win.page = currentIndex
                PageTab { iconName: "hard-drive"; text: qsTr("On the pen") }
                PageTab { iconName: "book-open"; text: qsTr("Catalogue") }
                PageTab { iconName: "music"; text: qsTr("Music") }
                PageTab { iconName: "mic"; text: qsTr("Recordings") }
                PageTab { iconName: "film"; text: qsTr("Videos") }
            }
            Item { Layout.fillWidth: true }
            IconButton {
                iconName: "refresh-cw"
                toolTip: qsTr("Look for the pen and read it again (F5)")
                enabled: !PenManager.busy
                onClicked: PenManager.refresh()
            }
            IconButton {
                iconName: "ellipsis"
                toolTip: qsTr("Backup, firmware and usage report")
                quiet: moreMenu.visible
                onClicked: moreMenu.popup(this, 0, height)
                Menu {
                    id: moreMenu
                    MenuItem {
                        text: qsTr("Back up the pen")
                        icon.source: Icons.source("download")
                        enabled: PenManager.connected && !PenManager.busy
                        onTriggered: PenManager.makeBackup()
                    }
                    MenuItem {
                        text: qsTr("Restore a backup…")
                        icon.source: Icons.source("history")
                        enabled: PenManager.connected && !PenManager.busy
                        onTriggered: {
                            const backups = PenManager.backups()
                            if (backups.length === 0)
                                confirmDialog.tell(qsTr("No backups yet"), qsTr("Make one with \"Back up the pen\"."))
                            else
                                restoreDialog.ask(backups)
                        }
                    }
                    MenuSeparator { }
                    MenuItem {
                        text: qsTr("Update firmware…")
                        icon.source: Icons.source("cpu")
                        enabled: PenManager.connected && !PenManager.busy
                        onTriggered: PenManager.checkFirmware()
                    }
                    MenuItem {
                        text: qsTr("Send usage report…")
                        icon.source: Icons.source("chart-line")
                        enabled: PenManager.connected && !PenManager.busy
                        onTriggered: PenManager.readUsage()
                    }
                }
            }
            IconButton {
                iconName: "settings"
                toolTip: qsTr("Settings (Ctrl+,)")
                onClicked: settings.open()
            }
            ToolSeparator { Layout.fillHeight: true }
            IconButton {
                iconName: "unplug"
                text: qsTr("Eject")
                toolTip: qsTr("Detach the pen safely before unplugging it")
                enabled: PenManager.connected && !PenManager.busy
                onClicked: PenManager.eject()
            }
        }
    }

    StackLayout {
        anchors.fill: parent
        anchors.margins: Theme.gap
        currentIndex: win.page

        PenPage { onRemoveRequested: win.askToRemove() }
        CataloguePage { }
        AudioPage {
            folder: "music"
            rows: PenManager.music
            confirm: confirmDialog
            emptyTitle: qsTr("No music on the pen")
            hint: qsTr("Your own MP3 and WAV files. Press play twice on the pen to hear them.")
        }
        AudioPage {
            folder: "recordings"
            rows: PenManager.recordings
            confirm: confirmDialog
            emptyTitle: qsTr("No recordings on the pen")
            hint: qsTr("Recordings made with stickers. Keep the file names: they link each recording to its sticker.")
        }
        VideoPage { }
    }

    footer: StatusBar { }

    ConfirmDialog { id: confirmDialog }
    RestoreDialog { id: restoreDialog }
    SettingsDialog { id: settings }
    Toast {
        id: toast
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.bottom: parent.bottom
        anchors.bottomMargin: 20
        z: 10
    }
}
