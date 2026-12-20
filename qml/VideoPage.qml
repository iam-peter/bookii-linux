pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import IgittStyle as Styles
import Bookii

// Videos from books: the pen sends their address over Bluetooth
ColumnLayout {
    id: page

    spacing: Theme.gap

    Hint {
        Layout.fillWidth: true
        Layout.leftMargin: Styles.Primitives.spacing.sp050
        text: qsTr("Some books have video symbols. Unplug the pen, switch it on, connect, and tap a symbol: the video opens in your browser.")
    }

    Panel {
        Layout.fillWidth: true
        Layout.fillHeight: true
        padding: 1
        filled: true

        ColumnLayout {
            anchors.fill: parent
            spacing: 0

            ListView {
                id: list
                Layout.fillWidth: true
                Layout.fillHeight: true
                clip: true
                boundsBehavior: Flickable.StopAtBounds
                topMargin: Theme.listMargin
                bottomMargin: Theme.listMargin
                model: PenManager.videos
                ScrollBar.vertical: ScrollBar { }
                delegate: ItemDelegate {
                    required property string modelData
                    styles: [Styles.ItemStyle.listRow]
                    width: ListView.view.width
                    leftInset: Theme.rowInsetX
                    rightInset: Theme.rowInsetX
                    leftPadding: Theme.rowInsetX + 8
                    text: decodeURIComponent(modelData.split("/").pop() || modelData)
                    icon.source: Icons.source("film")
                    ToolTip.visible: hovered
                    ToolTip.delay: 500
                    ToolTip.text: modelData
                    onClicked: Qt.openUrlExternally(modelData)
                }
                EmptyNote {
                    anchors.centerIn: parent
                    visible: list.count === 0
                    iconName: "film"
                    title: qsTr("No videos yet")
                    text: qsTr("The videos you tap are listed here, so you can open them again.")
                }
            }
            Line { Layout.fillWidth: true }
            RowLayout {
                Layout.fillWidth: true
                Layout.margins: Theme.gap
                spacing: Styles.Primitives.spacing.sp150
                Button {
                    text: PenManager.videosRunning ? qsTr("Disconnect") : qsTr("Connect")
                    icon.source: Icons.source(PenManager.videosRunning ? "unplug" : "plug")
                    highlighted: !PenManager.videosRunning
                    onClicked: PenManager.videosRunning ? PenManager.disconnectVideos() : PenManager.connectVideos()
                }
                Label {
                    Layout.fillWidth: true
                    text: PenManager.videoState
                    color: Theme.textMuted
                    elide: Text.ElideRight
                }
            }
        }
    }
}
