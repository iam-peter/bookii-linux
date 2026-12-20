pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import IgittStyle as Styles
import Bookii

// Theme and font. Every setting takes effect at once.
Dialog {
    id: dialog

    title: qsTr("Settings")
    modal: true
    closeButton: true
    parent: Overlay.overlay
    anchors.centerIn: parent
    width: 480

    GridLayout {
        width: parent.width
        columns: 2
        columnSpacing: Styles.Primitives.spacing.sp150
        rowSpacing: Styles.Primitives.spacing.sp100

        Label { text: qsTr("Theme") }
        // The system's light or dark, then every theme by name
        ComboBox {
            Layout.fillWidth: true
            textRole: "name"
            valueRole: "id"
            model: [{id: "system", name: qsTr("System")}].concat(Styles.Themes.available)
            currentIndex: count > 0 ? Math.max(0, indexOfValue(Styles.Themes.theme)) : -1
            onActivated: Styles.Themes.theme = currentValue
        }

        Item { implicitWidth: 1; implicitHeight: 1 }
        ColumnLayout {
            Layout.fillWidth: true
            Hint {
                Layout.fillWidth: true
                text: qsTr("These are igitt's themes. Your own go in %1 as JSON files and are read again whenever they change.")
                          .arg(Styles.Themes.folder)
            }
            Label {
                Layout.fillWidth: true
                visible: Styles.Themes.errors.length > 0
                wrapMode: Text.Wrap
                color: Theme.s.danger_default
                text: Styles.Themes.errors.join("\n")
            }
            Button {
                text: qsTr("Open the theme folder")
                styles: [Styles.ButtonStyle.small]
                onClicked: Qt.openUrlExternally(Styles.Themes.openFolder())
            }
        }

        Label { text: qsTr("Interface font") }
        RowLayout {
            TextField {
                Layout.fillWidth: true
                text: Theme.prefs.uiFamily
                onEditingFinished: Theme.prefs.uiFamily = text
            }
            SpinBox {
                from: 7
                to: 20
                value: Theme.prefs.uiSize
                onValueModified: Theme.prefs.uiSize = value
            }
        }
    }
}
