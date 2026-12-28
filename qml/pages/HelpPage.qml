import QtQuick
import Tender

Rectangle {
    id: page
    color: Expressive.paper

    component KeyCap: Rectangle {
        property string label: ""
        width: keyLabel.implicitWidth + 18
        height: 28
        radius: 8
        color: Expressive.surfaceContainerHighLight
        border.width: 1
        border.color: Expressive.withAlpha(Expressive.outlineVariantLight, 0.55)
        Text {
            id: keyLabel
            anchors.centerIn: parent
            text: parent.label
            color: Expressive.contentLight
            font.family: "Consolas"
            font.pixelSize: 12
            font.weight: 600
        }
    }

    component KeyRow: Item {
        id: rowItem
        property var keys: []
        property string desc: ""
        width: parent ? parent.width : 0
        height: Math.max(30, descText.implicitHeight + 4)
        Row {
            id: keyFlow
            anchors.verticalCenter: parent.verticalCenter
            spacing: 6
            Repeater {
                model: rowItem.keys
                delegate: KeyCap { label: modelData }
            }
        }
        Text {
            id: descText
            anchors.left: keyFlow.right
            anchors.leftMargin: 16
            anchors.right: parent.right
            anchors.verticalCenter: parent.verticalCenter
            wrapMode: Text.Wrap
            text: rowItem.desc
            color: Expressive.contentVariantLight
            font.family: Expressive.fontFamily
            font.pixelSize: Expressive.type.bodyMedium.size
        }
    }

    component Bullet: Row {
        id: bulletRoot
        property string bodyText: ""
        width: parent ? parent.width : 0
        spacing: 10
        Rectangle {
            width: 6
            height: 6
            radius: 3
            color: App.accentColor
            anchors.top: parent.top
            anchors.topMargin: 7
        }
        Text {
            width: bulletRoot.width - 16
            wrapMode: Text.Wrap
            text: bulletRoot.bodyText
            color: Expressive.contentVariantLight
            font.family: Expressive.fontFamily
            font.pixelSize: Expressive.type.bodyMedium.size
            lineHeight: 1.25
        }
    }

    component InfoCard: Rectangle {
        id: card
        property string title: ""
        default property alias content: body.data
        width: parent ? parent.width : 0
        height: body.implicitHeight + 78
        radius: Expressive.shapeXl
        color: Expressive.surfaceContainerLowLight
        border.width: 1
        border.color: Expressive.withAlpha(Expressive.outlineVariantLight, 0.5)
        Text {
            x: 24
            y: 20
            text: card.title
            color: Expressive.contentLight
            font.family: Expressive.fontFamily
            font.pixelSize: Expressive.type.titleMedium.size
            font.weight: Expressive.type.titleMedium.weight
        }
        Column {
            id: body
            x: 24
            y: 54
            width: parent.width - 48
            spacing: 10
        }
    }

    Flickable {
        id: flick
        anchors.fill: parent
        contentHeight: col.height + 120
        clip: true

        Column {
            id: col
            x: 48
            y: 32
            width: flick.width - 96
            spacing: 16

            PageHeader {
                width: parent.width
                title: "上手指南"
                subtitle: "Tender 常用功能速查 · 第一次使用看这一页就够了"
                showBack: true
                onBackClicked: App.pageBack()
            }

            // Hero
            Rectangle {
                width: parent.width
                height: heroRow.implicitHeight + 44
                radius: Expressive.shapeXl
                color: Expressive.primaryContainer

                Row {
                    id: heroRow
                    x: 24
                    y: 22
                    width: parent.width - 48
                    spacing: 16

                    Rectangle {
                        width: 58
                        height: 58
                        radius: 18
                        color: Expressive.withAlpha(Expressive.contentPrimaryContainer, 0.12)
                        TenderGlyph {
                            anchors.centerIn: parent
                            width: 32
                            height: 32
                            kind: "help"
                            color: Expressive.contentPrimaryContainer
                            accentColor: Expressive.contentPrimaryContainer
                        }
                    }

                    Column {
                        width: parent.width - 58 - 16
                        spacing: 4

                        Text {
                            text: "Tender 是什么"
                            color: Expressive.contentPrimaryContainer
                            font.family: Expressive.fontFamily
                            font.pixelSize: Expressive.type.titleMedium.size
                            font.weight: Expressive.type.titleMedium.weight
                        }
                        Text {
                            width: parent.width
                            wrapMode: Text.Wrap
                            text: "Tender 是 Windows 11 上的子操作系统：把开始屏幕、任务栏、窗口切换、运行框、文件管理器、截屏录屏、本地语音输入、媒体查看器、附近传输与提醒工具收在一个原生应用里。不需要管理员权限、不注入其他程序、不改系统文件——每个功能都可以在设置里关掉，退回系统原生界面。"
                            color: Expressive.withAlpha(Expressive.contentPrimaryContainer, 0.88)
                            font.family: Expressive.fontFamily
                            font.pixelSize: Expressive.type.bodyMedium.size
                            lineHeight: 1.25
                        }
                    }
                }
            }

            InfoCard {
                title: "快捷键速查"
                KeyRow { keys: ["Win"]; desc: "打开开始屏幕（打开后直接打字就能搜索）" }
                KeyRow { keys: ["Win", "C"]; desc: "右侧动作条：搜索 / 共享 / 开始 / 设备 / 设置" }
                KeyRow { keys: ["Win", "R"]; desc: "运行框：输入程序名、命令或路径" }
                KeyRow { keys: ["Win", "S"]; desc: "打开 Tender 设置" }
                KeyRow { keys: ["Win", "T"]; desc: "任务管理器" }
                KeyRow { keys: ["Win", "N"]; desc: "通知历史（当前提醒与历史通知）" }
                KeyRow { keys: ["Win", "E"]; desc: "文件管理器" }
                KeyRow { keys: ["Win", "H"]; desc: "本地语音输入 / 听写（首次使用会下载语音模型）" }
                KeyRow { keys: ["PrtSc"]; desc: "截屏 / 录屏 / OCR / 滚动截屏（Alt+PrtSc 截取窗口）" }
                KeyRow { keys: ["Alt", "Tab"]; desc: "竖排卡片切换窗口" }
                KeyRow { keys: ["Win", "Tab"]; desc: "粘性卡片网格切换窗口" }
                KeyRow { keys: ["Win", "PgUp / PgDn"]; desc: "桌面翻页（需在设置 → 桌面里开启「桌面翻页」）" }
                KeyRow { keys: ["Win", "Shift", "P"]; desc: "立即进入 Tender 锁屏（需先设置主 PIN；Win+L 由 Windows 保留，无法接管）" }
                KeyRow { keys: ["Win", "Shift", "L"]; desc: "进入 / 退出 Tender 待机" }
                Text {
                    width: parent.width
                    wrapMode: Text.Wrap
                    text: "除待机 / 锁屏外，以上热键都能在「设置 → 热键与切换器」里单独关闭，关闭后使用 Windows 原生行为。按住 Ctrl 约 0.2 秒可临时放大光标附近（设置 → 鼠标）。"
                    color: Expressive.contentVariantLight
                    font.family: Expressive.fontFamily
                    font.pixelSize: Expressive.type.caption.size
                }
            }

            InfoCard {
                title: "开始屏幕"
                Bullet { bodyText: "打开开始屏幕后直接输入：支持应用名、拼音全拼或首字母（如 xj → 相机）、文件与文件夹关键词。" }
                Bullet { bodyText: "↑ / ↓ 在候选里移动，Enter 打开当前候选，Tab 只把候选补全到输入框，Ctrl+Enter 用浏览器搜索当前内容。" }
                Bullet { bodyText: "顶部卡片（时钟、提醒、天气、状态、铜雀、凤辣子、帮助）可按住拖动换位，也可以直接拖到下一行另起一行。" }
                Bullet { bodyText: "「已置顶」和下面的应用卡片都可以按住拖动排序。右键应用可以打开文件位置、置顶到开始屏、固定到任务栏，或为它设置应用锁。" }
            }

            InfoCard {
                title: "任务栏与托盘"
                Bullet { bodyText: "点开始按钮打开开始屏幕。点击正在运行的程序按钮可激活或最小化；滚轮可以切换窗口；右键弹菜单；按住可拖动调整顺序。" }
                Bullet { bodyText: "窗口太多时按钮会自动收缩并支持横向滚动，悬停可看到完整标题。" }
                Bullet { bodyText: "托盘区的网络、音量、亮度、电池图标可拖动排序；点击时间日期打开月历，可记录当天状态。" }
                Bullet { bodyText: "键盘音量 + / − / 静音键由 Tender 接管并显示自己的提示卡片，可在设置里关闭；亮度键仍由系统处理。" }
            }

            InfoCard {
                title: "文件管理器与桌面"
                Bullet { bodyText: "Win+E 打开文件窗口：面包屑导航、快速访问、搜索、显示隐藏文件、右键更多选项都在窗口里。" }
                Bullet { bodyText: "拖放规则：直接拖 = 移动；拖动开始后按 Ctrl = 复制；拖动开始后按 Alt = 创建快捷方式。桌面和文件窗口之间可以互相拖放。" }
                Bullet { bodyText: "桌面图标层需要在「设置 → 桌面」里开启。空白处直接拖 = 框选，Shift+拖 = 追加框选，Ctrl+拖 = 涂抹多选；Alt+拖 = 排序；Delete 删除有确认，拖进回收站不确认。" }
                Bullet { bodyText: "文件窗口和桌面拖到屏幕边缘可以贴靠半屏、四分之一屏或最大化。" }
            }

            InfoCard {
                title: "铜雀 · 应用锁"
                Bullet { bodyText: "从开始屏幕「铜雀」卡片进入管理页：设置 6 位 PIN、密保问题与备用恢复码，可锁普通程序或商店应用，也能为单个应用设置独立 PIN。" }
                Bullet { bodyText: "被锁程序切到前台时会盖上一层全屏遮罩：输入 PIN 即可解锁；如果录入了人脸，正对摄像头会自动识别并直接解锁（歪头、轻度侧脸也能识别，遮挡或背光时请用 PIN）。" }
                Bullet { bodyText: "人脸模型在首次使用时下载（约 39 MB），人脸模板使用当前 Windows 账户加密保存在本机，不保存照片或视频。" }
                Bullet { bodyText: "指纹解锁复用 Windows Hello 已录入的指纹（在 Windows 设置 → 账户 → 登录选项 中录入），Tender 不采集、不保存任何指纹数据；没有指纹设备或未录入时自动只用 PIN 与人脸。" }
                Bullet { bodyText: "忘记 PIN 可用密保问题或恢复码重置；「暂停」可在一段时间内临时关掉锁定。" }
                Bullet { bodyText: "应用锁只遮挡屏幕，不会让程序停止运行；紧急情况可以用任务管理器结束 Tender。" }
            }

            InfoCard {
                title: "闲置锁屏"
                Bullet { bodyText: "设置主 PIN 后，无操作达到设定时间（默认 10 分钟，可在铜雀页面调整或关闭）自动进入 Tender 锁屏：先以安静的封面页显示（清晰固定插画背景、大时钟日期、头像与名字；上滑时背景随进度渐进变模糊），点击、上滑、滚轮上滚、方向上键或按其他任意键才展开解锁面板（头像与玻璃卡片），展开后自动开始可用的人脸 / 指纹识别；按 Esc、下滑、滚轮下滚或方向下键可回到封面页并停止识别；按 Win+Shift+P 或点托盘菜单「锁定屏幕」可随时立即锁定。" }
                Bullet { bodyText: "锁屏支持主 PIN、主人脸与 Windows Hello 指纹三种解锁方式；封面页不会自动开启摄像头或指纹识别，展开解锁面板后才自动开始（直接键入 PIN 不启动），也可点击卡片上的识别图标或按空格键重新开始，输入 PIN 时自动取消识别。待机（默认 3 分钟纯黑画面）中继续无操作会在黑屏背后进入锁屏待命，待机不会自行退出或亮屏，唤醒后直接显示锁屏；锁屏界面无操作达到待机时间后也会进入待机，唤醒回到锁屏。" }
                Bullet { bodyText: "全屏应用、录屏 / 截屏遮罩、离开一下与铜雀应用锁激活期间不会自动锁屏；锁屏期间会隐藏 Tender 自己的窗口并拦截 Win 组合键、Alt+Tab、Alt+F4 等系统组合键。" }
                Bullet { bodyText: "自绘锁屏只遮挡屏幕，不是 Windows 安全锁屏：按 Ctrl+Alt+Del 可以打开 Windows 安全界面，也不会读取或替代 Windows 账户密码。" }
            }

            InfoCard {
                title: "截屏 · 录屏 · OCR · 滚动截屏"
                Bullet { bodyText: "PrtSc 打开截屏遮罩，顶部切换 截屏 / 录屏 / OCR / 滚动截屏；Alt+PrtSc 直接截取当前窗口。" }
                Bullet { bodyText: "截屏支持选区、窗口、标注、保存、复制和另存；录屏控制条可拖动，录屏中仍可截屏或 OCR。" }
                Bullet { bodyText: "滚动截屏会自动滚动目标窗口并拼成长图（可避开固定顶栏 / 底栏），最多 25 屏或 16000 px，进度条可随时停止。" }
                Bullet { bodyText: "OCR 使用 Windows 本地识别，仅支持印刷体，不保留表格结构；系统缺少对应语言包时请先在 Windows 设置里安装。" }
            }

            InfoCard {
                title: "Win+H 语音输入"
                Bullet { bodyText: "按 Win+H 开始本地听写，说话时文字会直接流进当前输入框，底部只显示跳动条形图；再按 Win+H 停止，Esc 取消。" }
                Bullet { bodyText: "使用离线 SenseVoice 模型并自动补逗号、句号；首次使用会下载约 300 MB 语音模型，之后离线可用。" }
                Bullet { bodyText: "可在「设置 → 语音输入」关闭接管、关闭自动标点，或手动下载模型。" }
            }

            InfoCard {
                title: "文件管理器 · 媒体查看器 · 桌面"
                Bullet { bodyText: "Win+E 打开文件窗口：支持多个文件窗口、面包屑导航、快速访问、搜索、显示隐藏文件、右键更多选项；Win+方向键按原生三态循环贴靠，拖到屏幕边缘可贴靠，双击标题栏可最大化。" }
                Bullet { bodyText: "拖放规则：直接拖 = 移动；拖动开始后按 Ctrl = 复制；拖动开始后按 Alt = 创建快捷方式。文件 / 文件夹可固定到任务栏，右键更多选项里有 WinRAR 压缩入口。" }
                Bullet { bodyText: "桌面图标层需要在「设置 → 桌面」里开启。空白处直接拖 = 框选，Shift+拖 = 追加框选，Ctrl+拖 = 涂抹多选；Alt+拖 = 排序；Delete 删除有确认，拖进回收站不确认。" }
                Bullet { bodyText: "Feel 媒体查看器：在「设置 → 媒体查看器」打开媒体文件接管后，双击常见图片 / 视频 / 音频会由 Feel 打开，支持媒体库、播放、旋转、OCR、收藏和回收站删除；关闭开关或退出 Tender 会恢复原关联。" }
            }

            InfoCard {
                title: "附近传输 · 离开一下"
                Bullet { bodyText: "附近传输：在「设置 → 附近传输」启用后，从开始屏「附近传输」卡片收发文件；会临时开启 Tender 热点并用 BLE / 局域网发现，传输支持断点续传，结束后自动恢复原热点与 Wi-Fi。" }
                Bullet { bodyText: "离开一下：开始屏「离开一下」卡片可让已信任设备在你离开时向你发起请求，由本地 LLM Agent 执行文件整理、移动、复制、删除等操作；默认写前备份、删除进回收站并记录审计日志。" }
                Bullet { bodyText: "「离开一下」需要先在设置里填好 OpenAI 兼容的 API 地址、模型名与密钥（可填本地端点完全离线），并在附近传输里配对信任设备。" }
            }

            InfoCard {
                title: "提醒 · 状态 · 天气 · 凤辣子"
                Bullet { bodyText: "提醒：在开始屏幕「提醒」卡片里添加，支持单次、每天、工作日、周末、自定义星期，以及不设时间的「随手备忘」；到点弹出 Tender 通知卡片并播放专属铃声，可以延后、Get It 完成或「下次别叫我」。" }
                Bullet { bodyText: "状态：点击任务栏时间打开月历，按天记录心情状态，月历日期下方会显示颜色点；开始屏幕显示本月统计。" }
                Bullet { bodyText: "通知：提醒、传输完成、截屏 / 录屏保存与低电量各有专属铃声，可在「设置 → 通知」试听；开启低电量接管后由 Tender 显示电池提醒卡片（设置 → 电池）。" }
                Bullet { bodyText: "天气：自动根据网络定位附近城市，也可以在设置里手动指定城市；天气卡片右上角可刷新。" }
                Bullet { bodyText: "凤辣子：统计每个应用的前台使用时长，开始屏幕卡片可看今日概览，点击进入统计页查看时段与占比，也可以暂停统计。" }
            }

            InfoCard {
                title: "设置与恢复原生"
                Bullet { bodyText: "Win+S 打开设置：主题与强调色、减少动效、热键开关、切换器、任务栏模式、开机自启、通知接管与铃声、低电量接管、语音输入、截屏 / 录屏、鼠标光标与放大镜、媒体查看器、附近传输、离开一下、动态壁纸、文件解锁都在这里。" }
                Bullet { bodyText: "想回到 Windows 原生界面：关闭对应热键开关，或把任务栏模式设为「原生」；退出托盘里的 Tender 也会恢复原生任务栏、通知与媒体文件关联。" }
                Bullet { bodyText: "本页只是常用功能的快速入门。开始屏幕上的「帮助」卡片可以随时回到这里。" }
            }
        }
    }

    ScrollBar {
        target: flick
        anchors.top: flick.top
        anchors.bottom: flick.bottom
        anchors.topMargin: 32
        anchors.bottomMargin: 32
        anchors.right: parent.right
        anchors.rightMargin: 24
    }
}
