import QtQuick
import QtQuick.Controls
import Bookii

// Asks before something is done, or just says something: tell().
Dialog {
    id: dialog

    property string action
    property bool dangerous: false
    property bool question: true
    property var callback

    function ask(title, text, action, dangerous, callback) {
        dialog.title = title
        dialog.action = action
        dialog.dangerous = dangerous
        dialog.callback = callback
        dialog.question = true
        message.text = text
        open()
    }
    function tell(title, text) {
        ask(title, text, qsTr("OK"), false, null)
        question = false
    }
    // The first lines of a list that may be long
    function some(lines) {
        const most = 12
        return lines.length <= most ? lines.join("\n")
                                    : lines.slice(0, most).join("\n") + "\n" + qsTr("… and %1 more").arg(lines.length - most)
    }

    modal: true
    parent: Overlay.overlay
    anchors.centerIn: parent
    width: Math.min(460, parent ? parent.width - 40 : 460)
    closePolicy: Popup.CloseOnEscape

    onAccepted: if (callback) callback()

    contentItem: Label {
        id: message
        wrapMode: Text.Wrap
    }

    footer: DialogButtons {
        id: buttons
        dialog: dialog
        action: dialog.action
        dangerous: dialog.dangerous
        question: dialog.question
    }
    // Enter goes ahead, but not with something that cannot be taken back
    onOpened: if (!dangerous) buttons.focusAction()
}
