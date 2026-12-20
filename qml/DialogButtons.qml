import QtQuick
import QtQuick.Controls
import IgittStyle as Styles

// Cancel and the action, for the foot of a dialog. Not a DialogButtonBox: it
// keeps room for hidden buttons and puts a red one before Cancel.
Item {
    id: foot

    required property Dialog dialog
    property string action
    property bool dangerous: false
    property bool question: true

    function focusAction() { actionButton.forceActiveFocus() }

    implicitHeight: row.implicitHeight + Styles.Primitives.spacing.sp200

    Row {
        id: row
        anchors.right: parent.right
        anchors.rightMargin: Styles.Primitives.spacing.sp200
        spacing: Styles.Primitives.spacing.sp100
        Button {
            visible: foot.question
            text: qsTr("Cancel")
            onClicked: foot.dialog.reject()
        }
        Button {
            id: actionButton
            text: foot.action
            styles: [foot.dangerous ? Styles.ButtonStyle.destructive : Styles.ButtonStyle.primary]
            onClicked: foot.dialog.accept()
            Keys.onReturnPressed: click()
        }
    }
}
