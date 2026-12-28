import QtQuick
import QtQuick.Window
import Tender

Window {
    id: win
    objectName: "galleryWindow"
    width: 1200
    height: 860
    visible: true
    color: Expressive.paper
    title: "Tender · 组件库"

    property bool toggleOn: true
    property bool toggleOff: false
    property bool checkboxOn: true
    property bool exampleChecked: true
    property real sliderValue: 0.45
    property real scrubValue: 0.35
    property int segmentIndex: 0
    property int radioIndex: 0
    property bool chipAll: true
    property bool chipVideo: false

    onClosing: App.requestQuit()

    component SectionLabel: TenderText {
        role: "caption"
        color: Expressive.muted
    }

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
                    title: "Tender · 组件库"
                    subtitle: "TenderTheme 注入 + Expressive tokens · 全部组件在此预览"
                }

                // ---------------- Typography ----------------
                SectionLabel { text: "排版 TenderText · role = Expressive.type.<role>" }
                Row {
                    spacing: 24
                    TenderText { text: "标题 Title"; role: "title" }
                    TenderText { text: "副标题 Subtitle"; role: "subtitle" }
                    TenderText { text: "TitleMedium"; role: "titleMedium" }
                    TenderText { text: "Body"; role: "body" }
                    TenderText { text: "BodyMedium"; role: "bodyMedium" }
                    TenderText { text: "Caption"; role: "caption"; color: Expressive.contentVariant }
                    TenderText { text: "LabelLarge"; role: "labelLarge" }
                }

                // ---------------- Buttons ----------------
                SectionLabel { text: "按钮 Button / PillButton / IconButton" }
                Row {
                    spacing: 12
                    Button { text: "标准" }
                    Button { text: "主操作"; buttonRole: 1 }
                    Button { text: "描边"; buttonRole: 2 }
                    Button { text: "文字"; buttonRole: 3 }
                    PillButton { label: "Pill" }
                    PillButton { label: "Pill 主"; primary: true }
                    IconButton { glyph: "\uE718" }
                    IconButton { glyph: "\uE76B"; glyphSize: 12 }
                    IconButton { glyph: "\uE70D"; enabled: false }
                }

                // ---------------- Selection ----------------
                SectionLabel { text: "选择 Chip / SegmentedControl / Checkbox / RadioButton / Toggle" }
                Row {
                    spacing: 16
                    Chip { label: "全部"; selected: win.chipAll; onClicked: win.chipAll = !win.chipAll }
                    Chip { label: "视频"; selected: win.chipVideo; onClicked: win.chipVideo = !win.chipVideo }
                    SegmentedControl {
                        width: 260
                        model: ["定时提醒", "随手备忘"]
                        current: win.segmentIndex
                        onSelected: (i) => win.segmentIndex = i
                    }
                }
                Row {
                    spacing: 24
                    Checkbox {
                        label: "记住选择"
                        checked: win.checkboxOn
                        onToggled: (c) => win.checkboxOn = c
                    }
                    RadioButton {
                        label: "选项一"
                        checked: win.radioIndex === 0
                        onClicked: win.radioIndex = 0
                    }
                    RadioButton {
                        label: "选项二"
                        checked: win.radioIndex === 1
                        onClicked: win.radioIndex = 1
                    }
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
                }

                // ---------------- Inputs ----------------
                SectionLabel { text: "输入 / 滑块 InputField / SearchBox / Slider / ScrubSlider" }
                Row {
                    spacing: 20
                    InputField {
                        width: 220
                        placeholderText: "输入框"
                    }
                    SearchBox {
                        width: 280
                        placeholderText: "搜索应用"
                    }
                    Slider {
                        anchors.verticalCenter: parent.verticalCenter
                        width: 200
                        value: win.sliderValue
                        onValueRequested: (r) => win.sliderValue = r
                    }
                    ScrubSlider {
                        anchors.verticalCenter: parent.verticalCenter
                        width: 200
                        height: 22
                        value: win.scrubValue
                        marks: [0.25, 0.75]
                        onScrubMoved: (r) => win.scrubValue = r
                        onScrubFinished: (r) => win.scrubValue = r
                    }
                }

                // ---------------- Setting rows ----------------
                SectionLabel { text: "设置组 SettingSection / SettingRow / PathRow" }
                SettingSection {
                    width: 640
                    title: "常规"
                    SettingRow {
                        label: "开机自动启动"
                        subtitle: "登录 Windows 后自动运行 Tender"
                        checked: win.exampleChecked
                        onToggled: (c) => win.exampleChecked = c
                    }
                    SettingRow {
                        label: "减少动画"
                        checked: false
                        onToggled: (c) => console.log("reduced motion demo:", c)
                    }
                    PathRow {
                        label: "截图保存位置"
                        value: "C:\\Users\\Public\\Pictures\\Tender"
                        placeholder: "选择文件夹"
                        onBrowse: console.log("browse")
                    }
                }

                // ---------------- Cards / content ----------------
                SectionLabel { text: "卡片 InfoCard / GlassPanel / EmptyState / Breadcrumb / KeyCap" }
                Row {
                    spacing: 20
                    GlassPanel {
                        width: 360
                        title: "GlassPanel"
                        TenderText { text: "玻璃/表面卡片容器，子项进入内容列。"; role: "bodyMedium"; color: Expressive.contentVariant; width: parent.width; wrapMode: Text.Wrap }
                        Divider { width: parent.width }
                        Row {
                            spacing: 8
                            KeyCap { label: "Win" }
                            KeyCap { label: "E"; clickable: true; onClicked: console.log("keycap") }
                        }
                    }
                    InfoCard {
                        width: 360
                        title: "快捷键速查"
                        KeyRow { keys: ["Win", "E"]; desc: "打开文件管理器" }
                        Bullet { bodyText: "Bullet 段落：主色圆点 + 换行正文。" }
                    }
                }
                Row {
                    spacing: 20
                    Breadcrumb {
                        width: 400
                        height: 32
                        anchors.verticalCenter: parent.verticalCenter
                        path: "C:\\Users\\37549\\Desktop\\Tender\\qml\\components"
                        onNavigate: (p) => console.log("navigate", p)
                    }
                    EmptyState {
                        anchors.verticalCenter: parent.verticalCenter
                        title: "未打开文件"
                        subtitle: "选择一个媒体文件开始播放"
                        primaryText: "打开文件"
                        secondaryText: "打开文件夹"
                    }
                }

                // ---------------- Feedback ----------------
                SectionLabel { text: "进度 / 徽标 / 占位 ProgressRing5 / ProgressBar / Badge / Skeleton" }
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
                    Skeleton {
                        width: 180
                        height: 18
                        anchors.verticalCenter: parent.verticalCenter
                    }
                    ToastCard {
                        anchors.verticalCenter: parent.verticalCenter
                        message: "已复制到剪贴板"
                        actionText: "撤销"
                    }
                }
                Row {
                    spacing: 20
                    Column {
                        width: 360
                        KeyValueRow { label: "版本"; value: "Tender 0.2.0" }
                        KeyValueRow { label: "Qt"; value: "6.8.3"; mono: true }
                    }
                }

                // ---------------- Lists ----------------
                SectionLabel { text: "列表行 ListRow" }
                Column {
                    width: 560
                    ListRow { width: parent.width; title: "普通行"; subtitle: "15px 正文 + 12px 说明" }
                    ListRow { width: parent.width; title: "选中行"; subtitle: "整行强调色填充"; selected: true }
                    ListRow { width: parent.width; title: "无分隔线"; showDivider: false }
                }

                // ---------------- Tiles / AppBar ----------------
                SectionLabel { text: "磁贴（小 / 宽 / 大，可翻面）" }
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
                        backText: "Windows 11 · Tender"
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

                SectionLabel { text: "时间轮 / 应用栏 / 对话框 TimeWheel / AppBar / Dialog" }
                Row {
                    spacing: 24
                    TimeWheel {
                        values: ["08", "09", "10", "11", "12", "13"]
                        selectedIndex: 1
                    }
                    AppBar {
                        width: 400
                        actions: [
                            { label: "固定", glyph: "\uE718" },
                            { label: "共享", glyph: "\uE72D" },
                            { label: "删除", glyph: "\uE74D" }
                        ]
                    }
                    Button {
                        anchors.verticalCenter: parent.verticalCenter
                        text: "打开对话框"
                        buttonRole: 2
                        onClicked: sampleDialog.open = true
                    }
                }

                // ---------------- Icon facade / Select / Tooltip / Menu ----------------
                SectionLabel { text: "图标门面 Icon（tender / file / feel / font 自动分派）" }
                Row {
                    spacing: 16
                    Icon { name: "wifi"; size: 24 }
                    Icon { name: "folder"; size: 24; tone: "accent" }
                    Icon { name: "play"; size: 24 }
                    Icon { name: "\uE718"; size: 18; tone: "muted" }
                    Icon { name: "volume"; size: 24; tone: "error" }
                }

                SectionLabel { text: "下拉选择 Select / 提示 Tooltip / 菜单行 MenuItem" }
                Row {
                    spacing: 24
                    Select {
                        width: 220
                        model: ["甲：第一项", "乙：第二项", "丙：第三项"]
                        currentIndex: 0
                    }
                    Tooltip {
                        width: 220
                        height: 52
                        anchors.verticalCenter: parent.verticalCenter
                        text: "提示标题"
                        detail: "次要说明文字"
                    }
                    Rectangle {
                        width: 240
                        height: 108
                        radius: Expressive.shapeMd
                        color: Expressive.surfaceContainerHigh
                        Column {
                            anchors.fill: parent
                            anchors.margins: 6
                            spacing: 2
                            MenuItem {
                                width: parent.width
                                item: ({ label: "打开", checked: true, shortcut: "Enter" })
                                showCheck: true
                                boldWhenChecked: true
                            }
                            MenuItem {
                                width: parent.width
                                item: ({ label: "重命名", shortcut: "F2" })
                                showCheck: true
                            }
                            MenuItem {
                                width: parent.width
                                item: ({ separator: true })
                            }
                            MenuItem {
                                width: parent.width
                                item: ({ label: "删除", enabled: false })
                                showCheck: true
                            }
                        }
                    }
                }

                SectionLabel { text: "弹层卡片 PopupSurface" }
                PopupSurface {
                    width: 320
                    height: 64
                    hairline: true
                    TenderText {
                        anchors.centerIn: parent
                        role: "bodyMedium"
                        text: "PopupSurface · glassRegularBg + hairline"
                        color: Expressive.content
                    }
                }
            }
        }

        ConfirmDialog {
            id: sampleDialog
            anchors.fill: parent
            title: "示例对话框"
            message: "右侧 140px 竖排按钮，55% 黑遮罩，入场 12px 上移。"
            acceptText: "确定"
            cancelText: "取消"
        }
    }
}
