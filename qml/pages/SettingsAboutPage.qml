import QtQuick
import Tender

Column {
    id: root
    spacing: 20
    width: parent ? parent.width : 0

    signal subpageRequested(string target)
    signal sectionRequested(string sectionId)
    signal taskbarConfirmRequested()
    signal desktopRestoreRequested()
    signal awayClearRequested()

    SettingSection {
        objectName: "about"
        title: "Tender"

        TenderText {
            role: "body"
            width: parent.width
            text: "Tender " + App.version
            color: Expressive.contentLight
        }

        TenderText {
            role: "caption"
            width: parent.width
            wrapMode: Text.Wrap
            text: "设计规格：Expressive.css（MIT）· Windows 8 Microsoft Design Language\n运行时：Qt " + App.qtVersion + "（LGPLv3，动态链接）"
            color: Expressive.muted
        }
    }
}
