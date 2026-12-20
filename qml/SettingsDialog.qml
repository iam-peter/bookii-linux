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
        ComboBox {
            Layout.fillWidth: true
            textRole: "name"
            valueRole: "id"
            model: [{id: "system", name: qsTr("System")}, {id: "light", name: qsTr("Light")}, {id: "dark", name: qsTr("Dark")}]
            currentIndex: count > 0 ? Math.max(0, indexOfValue(Styles.Themes.theme)) : -1
            onActivated: Styles.Themes.theme = currentValue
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
