import QtQuick
import QtQuick.Window
import ElevenToEight

Window {
    id: win
    objectName: "galleryWindow"
    width: 1200
    height: 860
    visible: true
    color: Expressive.paper
    title: "11To8 · Metro 组件"

    property bool toggleOn: true
    property bool toggleOff: false

    onClosing: App.requestQuit()

    Rectangle {
        anchors.fill: parent
        color: Expressive.paper

        Flickable {
            id: flick
            anchors.fill: parent
            contentHeight: col.height + 96
            clip: true

            Column {
                id: col
                x: 48
                y: 32
                width: flick.width - 96
                spacing: 20

                PageHeader {
                    width: parent.width
                    title: "11To8 · Metro 组件"
                    subtitle: "token 来自 Expressive.css · 直角 / 纯色 / 排版即层级"
                }

                Text {
                    text: "按钮"
                    color: Expressive.muted
                    font.family: Expressive.fontFamily
                    font.pixelSize: Expressive.type.caption.size
                }
                Row {
                    spacing: 12
                    Button { text: "标准" }
                    Button { text: "主操作"; buttonRole: 1 }
                    Button { text: "描边"; buttonRole: 2 }
                    Button { text: "文字"; buttonRole: 3 }
                }

                Text {
                    text: "开关 / 搜索"
                    color: Expressive.muted
                    font.family: Expressive.fontFamily
                    font.pixelSize: Expressive.type.caption.size
                }
                Row {
                    spacing: 24
                    Toggle {
                        anchors.verticalCenter: parent.verticalCenter
                        checked: win.toggleOn
                        onToggled: (c) => win.toggleOn = c
                    }
                    Toggle {
                        anchors.verticalCenter: parent.verticalCenter
                        checked: win.toggleOff
                        onToggled: (c) => win.toggleOff = c
                    }
                    SearchBox {
                        width: 320
                        placeholderText: "搜索应用"
                    }
                }

                Text {
                    text: "进度与徽标"
                    color: Expressive.muted
                    font.family: Expressive.fontFamily
                    font.pixelSize: Expressive.type.caption.size
                }
                Row {
                    spacing: 24
                    ProgressRing5 { anchors.verticalCenter: parent.verticalCenter }
                    ProgressBar {
                        width: 220
                        value: 0.62
                        anchors.verticalCenter: parent.verticalCenter
                    }
                    ProgressBar {
                        width: 220
                        value: -1
                        anchors.verticalCenter: parent.verticalCenter
                    }
                    Badge { text: "3"; anchors.verticalCenter: parent.verticalCenter }
                }

                Text {
                    text: "列表行"
                    color: Expressive.muted
                    font.family: Expressive.fontFamily
                    font.pixelSize: Expressive.type.caption.size
                }
                Column {
                    width: 560
                    ListRow { width: parent.width; title: "普通行"; subtitle: "15px 正文 + 12px 说明" }
                    ListRow { width: parent.width; title: "选中行"; subtitle: "整行强调色填充"; selected: true }
                    ListRow { width: parent.width; title: "无分隔线"; showDivider: false }
                }

                Text {
                    text: "磁贴（小 / 宽 / 大，可翻面）"
                    color: Expressive.muted
                    font.family: Expressive.fontFamily
                    font.pixelSize: Expressive.type.caption.size
                }
                Row {
                    spacing: Expressive.grid.gutter
                    Tile {
                        tileSize: "small"
                        title: "邮件"
                        glyph: "M"
                        badge: 2
                    }
                    Tile {
                        tileSize: "wide"
                        title: "显示器"
                        centerText: "1920 × 1080"
                        flipable: true
                        backTitle: "系统"
                        backText: "Windows 11 · 11To8"
                    }
                    Tile {
                        tileSize: "large"
                        title: "时钟"
                        centerText: "12:00"
                        flipable: true
                        backTitle: "日期"
                        backText: "2026-12-14"
                    }
                }

                Text {
                    text: "应用栏"
                    color: Expressive.muted
                    font.family: Expressive.fontFamily
                    font.pixelSize: Expressive.type.caption.size
                }
                AppBar {
                    width: 640
                    actions: [
                        { label: "固定", glyph: "\uE718" },
                        { label: "共享", glyph: "\uE72D" },
                        { label: "删除", glyph: "\uE74D" }
                    ]
                }

                Text {
                    text: "对话框"
                    color: Expressive.muted
                    font.family: Expressive.fontFamily
                    font.pixelSize: Expressive.type.caption.size
                }
                Button {
                    text: "打开对话框"
                    buttonRole: 2
                    onClicked: sampleDialog.open = true
                }
            }
        }

        Dialog {
            id: sampleDialog
            anchors.fill: parent
            title: "示例对话框"
            message: "右侧 140px 竖排按钮，55% 黑遮罩，入场 12px 上移。"
            acceptText: "确定"
            cancelText: "取消"
        }
    }
}
