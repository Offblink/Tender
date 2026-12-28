import QtQuick
import Tender

Rectangle {
    id: page
    color: Expressive.paper

    property string modalMode: ""
    property string modalTitle: ""
    property string modalContext: ""
    property var pendingAction: null
    property string rulePinId: ""
    property string rulePinName: ""
    property int setupQuestionIndex: 0
    property bool setupCustom: false
    property string selectedQuestion: Lock.questionPresets[0]
    property bool questionCustom: false
    property var runningApps: []
    property string runningQuery: ""
    property string modalError: ""
    property string idleCustomError: ""
    property string faceTargetId: ""
    property string faceTargetName: ""
    property string seenFaceState: ""
    property string seenFingerprintState: ""

    function openModal(mode, title) {
        modalMode = mode
        modalTitle = title
        modalError = ""
        Lock.clearActionError()
        if (mode === "pin") {
            page.seenFaceState = Lock.faceState
            page.seenFingerprintState = Lock.fingerprintState
            pinBioIndicator.pinned = false
            pinBioIndicator.pinnedMode = ""
            pinBioIndicator.lastActivityMode = "face"
            pinBioIndicator.lastFailureMode = "face"
            pinBioTimer.stop()
            if (Lock.faceMainUsable) {
                Qt.callLater(function() {
                    if (page.modalMode === "pin")
                        Lock.beginFaceVerify("")
                })
            }
            if (Lock.fingerprintUsable) {
                Qt.callLater(function() {
                    if (page.modalMode === "pin")
                        Lock.beginFingerprintVerify()
                })
            }
        }
    }

    function closeModal() {
        if (modalMode === "pin") {
            Lock.cancelFaceVerify()
            Lock.cancelFingerprintVerify()
            pinBioIndicator.pinned = false
            pinBioIndicator.pinnedMode = ""
            pinBioTimer.stop()
        } else if (modalMode === "faceEnroll")
            Lock.cancelFaceEnroll()
        modalMode = ""
        pendingAction = null
        modalError = ""
        Lock.clearActionError()
    }

    function openFaceEnroll(targetId, targetName) {
        page.faceTargetId = targetId
        page.faceTargetName = targetName
        page.openModal("faceEnroll", targetId.length === 0 ? "录入主人脸" : ("录入人脸 · " + targetName))
        Lock.beginFaceEnroll(targetId)
    }

    function askPin(context, action) {
        modalContext = context
        pendingAction = action
        pinModalField.clear()
        openModal("pin", "验证 PIN")
    }

    function openRunningApps() {
        runningApps = Lock.runningApps()
        runningQuery = ""
        runningSearch.clear()
        openModal("running", "从运行中选择程序")
    }

    function filteredRunning() {
        var q = runningQuery.toLowerCase()
        var out = []
        for (var i = 0; i < runningApps.length; ++i) {
            var a = runningApps[i]
            if (q.length === 0 || String(a.name).toLowerCase().indexOf(q) >= 0
                || String(a.path).toLowerCase().indexOf(q) >= 0)
                out.push(a)
        }
        return out
    }

    function activeError() {
        return modalError.length > 0 ? modalError : Lock.actionError
    }

    function fingerprintReady() {
        return Lock.fingerprintEnabled && Lock.fingerprintAvailable && Lock.fingerprintEnrolled
    }

    function fingerprintStateLabel() {
        if (!Lock.fingerprintEnabled)
            return "已关闭"
        if (!Lock.fingerprintAvailable)
            return "无指纹设备"
        if (!Lock.fingerprintEnrolled)
            return "未录入指纹"
        return "已启用"
    }

    function applyIdleCustom() {
        var mins = parseInt(idleCustomField.text, 10)
        if (isNaN(mins) || mins < 1 || mins > 1440) {
            page.idleCustomError = "请输入 1–1440 分钟"
            return
        }
        page.idleCustomError = ""
        Lock.setIdleLockTimeoutSec(mins * 60)
    }

    function handleTrayAction() {
        var action = App.lockTrayAction
        if (action.length === 0)
            return
        App.clearLockTrayAction()
        if (action === "exit")
            askPin("退出 Tender 需要 PIN。", function() { App.quitNow() })
    }

    Component.onCompleted: Qt.callLater(handleTrayAction)
    Component.onDestruction: {
        Lock.cancelFaceVerify()
        Lock.cancelFingerprintVerify()
        Lock.cancelFaceEnroll()
    }

    Connections {
        target: App
        function onLockTrayActionChanged() {
            page.handleTrayAction()
        }
    }

    Connections {
        target: Lock
        function onFaceGranted() {
            if (page.modalMode !== "pin")
                return
            var action = page.pendingAction
            page.closeModal()
            if (action)
                action("")
            Lock.clearFaceGrant()
            Lock.clearFingerprintGrant()
        }
        function onFingerprintGranted() {
            if (page.modalMode !== "pin")
                return
            var action = page.pendingAction
            page.closeModal()
            if (action)
                action("")
            Lock.clearFaceGrant()
            Lock.clearFingerprintGrant()
        }
        function onFaceChanged() {
            var st = Lock.faceState
            if (st === page.seenFaceState)
                return
            page.seenFaceState = st
            var failed = st === "mismatch" || st === "timeout" || st === "error"
            if (st === "starting" || st === "scanning" || st === "matched" || failed)
                pinBioIndicator.lastActivityMode = "face"
            if (failed && page.modalMode === "pin" && Lock.faceMainUsable) {
                pinBioIndicator.lastFailureMode = "face"
                if (!App.reducedMotion)
                    pinBioShakeAnim.restart()
            }
        }
        function onFingerprintChanged() {
            var st = Lock.fingerprintState
            if (st === page.seenFingerprintState)
                return
            page.seenFingerprintState = st
            var failed = st === "mismatch" || st === "error" || st === "unavailable"
            if (st === "starting" || st === "scanning" || st === "matched" || failed)
                pinBioIndicator.lastActivityMode = "fingerprint"
            if (failed && page.modalMode === "pin" && Lock.fingerprintUsable) {
                pinBioIndicator.lastFailureMode = "fingerprint"
                if (!App.reducedMotion)
                    pinBioShakeAnim.restart()
            }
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
                title: "铜雀 · 应用锁"
                subtitle: "只遮挡屏幕的应用锁，可单独为某些程序设置 PIN"
                showBack: true
                onBackClicked: App.pageBack()
            }

            // Status card
            Rectangle {
                width: parent.width
                height: statusCol.implicitHeight + 40
                radius: Expressive.shapeXl
                color: Expressive.surfaceContainerLowLight
                border.width: 1
                border.color: Expressive.withAlpha(Expressive.outlineVariantLight, 0.5)

                Column {
                    id: statusCol
                    x: 20
                    y: 20
                    width: parent.width - 40
                    spacing: 10

                    Row {
                        spacing: 10
                        Text {
                            text: "\uE72E"
                            color: App.accentColor
                            font.family: "Segoe MDL2 Assets"
                            font.pixelSize: 22
                        }
                        Text {
                            text: Lock.statusText
                            color: Expressive.contentLight
                            font.family: Expressive.fontFamily
                            font.pixelSize: Expressive.type.titleMedium.size
                            font.weight: Expressive.type.titleMedium.weight
                        }
                    }

                    Text {
                        width: parent.width
                        wrapMode: Text.Wrap
                        text: !Lock.configured
                            ? "尚未设置 PIN。完成设置后，被锁程序出现在前台时会盖住整个屏幕，输入 PIN 才放行。"
                            : (Lock.paused
                                ? "锁定已暂停（" + Lock.pauseText + "）。恢复后继续生效。"
                                : (Lock.enabledRuleCount > 0
                                    ? "正在待命：" + Lock.enabledRuleCount + " 个程序已启用锁定。"
                                    : "还没有启用任何锁定规则。"))
                        color: Expressive.contentVariantLight
                        font.family: Expressive.fontFamily
                        font.pixelSize: Expressive.type.bodyMedium.size
                    }

                    Row {
                        visible: Lock.configured
                        spacing: 8

                        Button {
                            visible: !Lock.paused
                            text: "暂停 15 分钟"
                            buttonRole: 2
                            onClicked: askPin("暂停锁定需要 PIN。", function(pin) { Lock.pause(15, pin) })
                        }
                        Button {
                            visible: !Lock.paused
                            text: "暂停 1 小时"
                            buttonRole: 2
                            onClicked: askPin("暂停锁定需要 PIN。", function(pin) { Lock.pause(60, pin) })
                        }
                        Button {
                            visible: !Lock.paused
                            text: "直到重启"
                            buttonRole: 2
                            onClicked: askPin("暂停锁定需要 PIN。", function(pin) { Lock.pause(0, pin) })
                        }
                        Button {
                            visible: Lock.paused
                            text: "恢复锁定"
                            buttonRole: 1
                            onClicked: askPin("恢复锁定需要 PIN。", function(pin) { Lock.resume(pin) })
                        }
                    }

                    Text {
                        width: parent.width
                        wrapMode: Text.Wrap
                        text: "只遮挡屏幕，不会让程序停止运行；任务管理器可以结束 Tender。忘记 PIN 可用密保问题或恢复码重置。"
                        color: Expressive.contentVariantLight
                        font.family: Expressive.fontFamily
                        font.pixelSize: Expressive.type.caption.size
                    }

                    Text {
                        visible: Lock.migratedFromTongQue
                        width: parent.width
                        wrapMode: Text.Wrap
                        text: "已从铜雀导入现有 PIN、密保问题与规则。"
                        color: Expressive.contentVariantLight
                        font.family: Expressive.fontFamily
                        font.pixelSize: Expressive.type.caption.size
                    }
                }
            }

            // First-run setup
            Rectangle {
                visible: !Lock.configured
                width: parent.width
                height: setupCol.implicitHeight + 40
                radius: Expressive.shapeXl
                color: Expressive.surfaceContainerLowLight
                border.width: 1
                border.color: Expressive.withAlpha(Expressive.outlineVariantLight, 0.5)

                Column {
                    id: setupCol
                    x: 20
                    y: 20
                    width: parent.width - 40
                    spacing: 12

                    Text {
                        text: "设置 PIN 与密保问题"
                        color: Expressive.contentLight
                        font.family: Expressive.fontFamily
                        font.pixelSize: Expressive.type.titleMedium.size
                        font.weight: Expressive.type.titleMedium.weight
                    }
                    Text {
                        width: parent.width
                        wrapMode: Text.Wrap
                        text: "PIN 为 6 位数字或英文字母。密保问题用于锁定时忘记 PIN 的重置。完成设置后会同时启用闲置锁屏（默认 10 分钟无操作进入），可在下方调整。"
                        color: Expressive.contentVariantLight
                        font.family: Expressive.fontFamily
                        font.pixelSize: Expressive.type.caption.size
                    }
                    Row {
                        width: parent.width
                        spacing: 12
                        InputField {
                            id: setupPinField
                            width: (parent.width - 12) / 2
                            placeholderText: "PIN（6 位数字或英文字母）"
                            echoMode: TextInput.Password
                            maxLength: 6
                            onEdited: Lock.clearActionError()
                        }
                        InputField {
                            id: setupConfirmField
                            width: (parent.width - 12) / 2
                            placeholderText: "再输一次 PIN"
                            echoMode: TextInput.Password
                            maxLength: 6
                            onEdited: Lock.clearActionError()
                        }
                    }

                    Text {
                        text: "密保问题"
                        color: Expressive.contentLight
                        font.family: Expressive.fontFamily
                        font.pixelSize: Expressive.type.labelLarge.size
                    }
                    Flow {
                        width: parent.width
                        spacing: 8
                        Repeater {
                            model: Lock.questionPresets
                            delegate: Rectangle {
                                width: Math.min(parent.width, qLabel.implicitWidth + 28)
                                height: 36
                                radius: Expressive.shapeFull
                                color: page.setupQuestionIndex === index
                                    ? App.accentColor : Expressive.surfaceContainerHighLight
                                Text {
                                    id: qLabel
                                    anchors.centerIn: parent
                                    width: Math.min(page.width - 200, implicitWidth)
                                    elide: Text.ElideRight
                                    text: modelData
                                    color: page.setupQuestionIndex === index
                                        ? App.onAccentColor : Expressive.contentLight
                                    font.family: Expressive.fontFamily
                                    font.pixelSize: Expressive.type.caption.size
                                }
                                MouseArea {
                                    anchors.fill: parent
                                    onClicked: page.setupQuestionIndex = index
                                }
                            }
                        }
                        Rectangle {
                            width: customLabel.implicitWidth + 28
                            height: 36
                            radius: Expressive.shapeFull
                            color: page.setupCustom ? App.accentColor : Expressive.surfaceContainerHighLight
                            Text {
                                id: customLabel
                                anchors.centerIn: parent
                                text: "自定义"
                                color: page.setupCustom ? App.onAccentColor : Expressive.contentLight
                                font.family: Expressive.fontFamily
                                font.pixelSize: Expressive.type.caption.size
                            }
                            MouseArea { anchors.fill: parent; onClicked: page.setupCustom = true }
                        }
                    }
                    InputField {
                        id: setupCustomQuestionField
                        visible: page.setupCustom
                        width: parent.width
                        placeholderText: "输入密保问题"
                        maxLength: 80
                        onEdited: Lock.clearActionError()
                    }
                    InputField {
                        id: setupAnswerField
                        width: parent.width
                        placeholderText: "密保答案"
                        maxLength: 64
                        onEdited: Lock.clearActionError()
                    }
                    Text {
                        width: parent.width
                        wrapMode: Text.Wrap
                        visible: Lock.actionError.length > 0
                        text: Lock.actionError
                        color: Expressive.error
                        font.family: Expressive.fontFamily
                        font.pixelSize: Expressive.type.caption.size
                    }
                    Button {
                        text: "完成设置"
                        buttonRole: 1
                        onClicked: {
                            var q = page.setupCustom ? setupCustomQuestionField.text
                                                     : Lock.questionPresets[page.setupQuestionIndex]
                            Lock.completeSetup(setupPinField.text, setupConfirmField.text, q,
                                               setupAnswerField.text)
                        }
                    }
                }
            }

            // Security section
            Column {
                visible: Lock.configured
                width: parent.width
                spacing: 12

                Text {
                    text: "安全"
                    color: Expressive.contentLight
                    font.family: Expressive.fontFamily
                    font.pixelSize: Expressive.type.titleMedium.size
                    font.weight: Expressive.type.titleMedium.weight
                }

                Rectangle {
                    width: parent.width
                    height: securityRow.implicitHeight + 32
                    radius: Expressive.shapeLg
                    color: Expressive.surfaceContainerLowLight
                    border.width: 1
                    border.color: Expressive.withAlpha(Expressive.outlineVariantLight, 0.5)

                    Column {
                        id: securityRow
                        x: 16
                        y: 16
                        width: parent.width - 32
                        spacing: 12

                        Row {
                            width: parent.width
                            spacing: 8
                            Button {
                                text: "修改 PIN"
                                buttonRole: 2
                                onClicked: {
                                    oldPinField.clear(); newPinField.clear(); newPinConfirmField.clear()
                                    openModal("changePin", "修改 PIN")
                                }
                            }
                            Button {
                                text: "修改密保问题"
                                buttonRole: 2
                                onClicked: askPin("修改密保问题需要 PIN。", function() {
                                    questionAnswerField.clear(); customQuestionField.clear()
                                    page.selectedQuestion = Lock.securityQuestion.length > 0
                                        ? Lock.securityQuestion : Lock.questionPresets[0]
                                    page.questionCustom = Lock.questionPresets.indexOf(Lock.securityQuestion) < 0
                                        && Lock.securityQuestion.length > 0
                                    openModal("question", "修改密保问题")
                                })
                            }
                            Button {
                                text: Lock.hasRecovery ? "重新生成恢复码" : "生成恢复码"
                                buttonRole: 2
                                onClicked: askPin("生成恢复码需要 PIN。", function() {
                                    Lock.regenerateRecovery()
                                    openModal("recoveryCode", "备用恢复码")
                                })
                            }
                        }
                        Text {
                            width: parent.width
                            wrapMode: Text.Wrap
                            text: "当前密保问题：" + (Lock.securityQuestion.length > 0 ? Lock.securityQuestion : "未设置")
                            color: Expressive.contentVariantLight
                            font.family: Expressive.fontFamily
                            font.pixelSize: Expressive.type.caption.size
                        }
                        Text {
                            width: parent.width
                            wrapMode: Text.Wrap
                            text: Lock.hasRecovery ? "已设置 8 位备用恢复码（旧码在重新生成后失效）。" : "尚未生成备用恢复码。"
                            color: Expressive.contentVariantLight
                            font.family: Expressive.fontFamily
                            font.pixelSize: Expressive.type.caption.size
                        }

                        Rectangle {
                            width: parent.width
                            height: 1
                            color: Expressive.withAlpha(Expressive.outlineVariantLight, 0.35)
                        }

                        // Face recognition (convenience factor, PIN remains the fallback)
                        Column {
                            width: parent.width
                            spacing: 8

                            Row {
                                spacing: 8
                                Text {
                                    text: "人脸识别"
                                    color: Expressive.contentLight
                                    font.family: Expressive.fontFamily
                                    font.pixelSize: Expressive.type.bodyMedium.size
                                    font.weight: 600
                                }
                                Rectangle {
                                    height: 20
                                    width: faceStateLabel.implicitWidth + 14
                                    radius: Expressive.shapeFull
                                    color: Lock.faceMainEnrolled && Lock.faceEnabled && Lock.faceCameraAvailable
                                        && Lock.faceModelReady
                                        ? Expressive.withAlpha(App.accentColor, 0.18)
                                        : Expressive.surfaceContainerHighLight
                                    Text {
                                        id: faceStateLabel
                                        anchors.centerIn: parent
                                        text: !Lock.faceCameraAvailable ? "无摄像头"
                                            : (!Lock.faceModelReady
                                                ? (Lock.faceModelDownloading
                                                    ? ("下载中 " + Lock.faceModelProgress + "%")
                                                    : "模型未下载")
                                                : (!Lock.faceMainEnrolled ? "未录入"
                                                    : (Lock.faceEnabled ? "已启用" : "已关闭")))
                                        color: Expressive.contentVariantLight
                                        font.family: Expressive.fontFamily
                                        font.pixelSize: 11
                                    }
                                }
                            }

                            Text {
                                width: parent.width
                                wrapMode: Text.Wrap
                                text: !Lock.faceCameraAvailable
                                    ? "未检测到摄像头。锁定时仍可直接输入 PIN 解锁。"
                                    : (!Lock.faceModelReady
                                        ? Lock.faceModelStatusText
                                        : (!Lock.faceMainEnrolled
                                            ? "录入人脸后，被锁程序出现时会自动识别并解锁；PIN、密保与恢复码始终可用。"
                                            : "应用锁遮罩出现时正对摄像头即可自动解锁；Tender 闲置锁屏不会自动开启摄像头，需点击识别图标或按空格键才开始人脸识别。模板以当前 Windows 用户加密保存，不保存照片。"))
                                color: Expressive.contentVariantLight
                                font.family: Expressive.fontFamily
                                font.pixelSize: Expressive.type.caption.size
                            }

                            Row {
                                spacing: 8
                                Button {
                                    visible: Lock.faceCameraAvailable
                                    text: Lock.faceMainEnrolled
                                        ? "重新录入"
                                        : (Lock.faceModelReady ? "录入人脸" : "下载模型并录入人脸")
                                    buttonRole: 2
                                    onClicked: page.askPin("录入人脸需要先验证主 PIN。", function() {
                                        page.openFaceEnroll("", "主人脸")
                                    })
                                }
                                Button {
                                    visible: Lock.faceMainEnrolled
                                    text: "删除人脸"
                                    buttonRole: 3
                                    onClicked: page.askPin("删除人脸需要验证主 PIN。", function() {
                                        Lock.deleteFace("")
                                    })
                                }
                            }

                            Item {
                                width: parent.width
                                height: 32
                                Toggle {
                                    id: faceEnabledToggle
                                    anchors.left: parent.left
                                    anchors.verticalCenter: parent.verticalCenter
                                    checked: Lock.faceEnabled
                                    onToggled: (c) => Lock.setFaceEnabled(c)
                                }
                                Text {
                                    anchors.left: faceEnabledToggle.right
                                    anchors.leftMargin: 8
                                    anchors.verticalCenter: parent.verticalCenter
                                    text: "启用人脸解锁（应用锁自动识别，锁屏点击开始）"
                                    color: Expressive.contentLight
                                    font.family: Expressive.fontFamily
                                    font.pixelSize: Expressive.type.bodyMedium.size
                                }
                            }

                            Item {
                                width: parent.width
                                height: 32
                                Toggle {
                                    id: faceInheritToggle
                                    anchors.left: parent.left
                                    anchors.verticalCenter: parent.verticalCenter
                                    checked: Lock.faceInheritMain
                                    onToggled: (c) => Lock.setFaceInheritMain(c)
                                }
                                Text {
                                    anchors.left: faceInheritToggle.right
                                    anchors.leftMargin: 8
                                    anchors.right: parent.right
                                    anchors.verticalCenter: parent.verticalCenter
                                    wrapMode: Text.Wrap
                                    text: "未单独录入人脸的应用使用主人脸"
                                    color: Expressive.contentLight
                                    font.family: Expressive.fontFamily
                                    font.pixelSize: Expressive.type.bodyMedium.size
                                }
                            }
                        }

                        Rectangle {
                            width: parent.width
                            height: 1
                            color: Expressive.withAlpha(Expressive.outlineVariantLight, 0.35)
                        }

                        // Fingerprint (Windows Hello, verified through WinBio; Tender stores nothing)
                        Column {
                            width: parent.width
                            spacing: 8

                            Row {
                                spacing: 8
                                Text {
                                    text: "指纹解锁"
                                    color: Expressive.contentLight
                                    font.family: Expressive.fontFamily
                                    font.pixelSize: Expressive.type.bodyMedium.size
                                    font.weight: 600
                                }
                                Rectangle {
                                    height: 20
                                    width: fpStateLabel.implicitWidth + 14
                                    radius: Expressive.shapeFull
                                    color: page.fingerprintReady()
                                        ? Expressive.withAlpha(App.accentColor, 0.18)
                                        : Expressive.surfaceContainerHighLight
                                    Text {
                                        id: fpStateLabel
                                        anchors.centerIn: parent
                                        text: page.fingerprintStateLabel()
                                        color: Expressive.contentVariantLight
                                        font.family: Expressive.fontFamily
                                        font.pixelSize: 11
                                    }
                                }
                            }

                            Text {
                                width: parent.width
                                wrapMode: Text.Wrap
                                text: "使用 Windows Hello 已录入的指纹，Tender 不采集也不保存任何指纹数据。请在 Windows 设置 → 账户 → 登录选项 中录入指纹。"
                                color: Expressive.contentVariantLight
                                font.family: Expressive.fontFamily
                                font.pixelSize: Expressive.type.caption.size
                            }

                            Text {
                                width: parent.width
                                wrapMode: Text.Wrap
                                text: "指纹按当前 Windows 账户识别，对所有应用锁规则与闲置锁屏生效；应用锁遮罩会自动开始识别，闲置锁屏需点击识别图标或按空格键才开始。没有指纹设备或未录入时，锁界面自动只使用 PIN 与人脸。"
                                color: Expressive.contentVariantLight
                                font.family: Expressive.fontFamily
                                font.pixelSize: Expressive.type.caption.size
                            }

                            Item {
                                width: parent.width
                                height: 32
                                Toggle {
                                    id: fingerprintEnabledToggle
                                    anchors.left: parent.left
                                    anchors.verticalCenter: parent.verticalCenter
                                    checked: Lock.fingerprintEnabled
                                    onToggled: (c) => Lock.setFingerprintEnabled(c)
                                }
                                Text {
                                    anchors.left: fingerprintEnabledToggle.right
                                    anchors.leftMargin: 8
                                    anchors.verticalCenter: parent.verticalCenter
                                    text: "启用指纹解锁（应用锁自动识别，锁屏点击开始）"
                                    color: Expressive.contentLight
                                    font.family: Expressive.fontFamily
                                    font.pixelSize: Expressive.type.bodyMedium.size
                                }
                            }

                            Row {
                                spacing: 8
                                Button {
                                    text: "打开 Windows 登录选项"
                                    buttonRole: 2
                                    onClicked: App.openSystemSettings("signinoptions")
                                }
                            }
                        }

                    }
                }
            }

            // Idle lock section
            Text {
                text: "闲置锁屏"
                color: Expressive.contentLight
                font.family: Expressive.fontFamily
                font.pixelSize: Expressive.type.titleMedium.size
                font.weight: Expressive.type.titleMedium.weight
            }

            Rectangle {
                width: parent.width
                height: idleLockCol.implicitHeight + 32
                radius: Expressive.shapeLg
                color: Expressive.surfaceContainerLowLight
                border.width: 1
                border.color: Expressive.withAlpha(Expressive.outlineVariantLight, 0.5)

                Column {
                    id: idleLockCol
                    x: 16
                    y: 16
                    width: parent.width - 32
                    spacing: 10

                    Row {
                        spacing: 8
                        Text {
                            text: "闲置后自动锁屏"
                            color: Expressive.contentLight
                            font.family: Expressive.fontFamily
                            font.pixelSize: Expressive.type.bodyMedium.size
                            font.weight: 600
                        }
                        Rectangle {
                            height: 20
                            width: idleStateLabel.implicitWidth + 14
                            radius: Expressive.shapeFull
                            color: Lock.idleLockEnabled
                                ? Expressive.withAlpha(App.accentColor, 0.18)
                                : Expressive.surfaceContainerHighLight
                            Text {
                                id: idleStateLabel
                                anchors.centerIn: parent
                                text: Lock.idleLockEnabled ? "已启用" : "已关闭"
                                color: Expressive.contentVariantLight
                                font.family: Expressive.fontFamily
                                font.pixelSize: 11
                            }
                        }
                    }

                    Text {
                        width: parent.width
                        wrapMode: Text.Wrap
                        text: "无操作达到设定时间后进入 Tender 锁屏：先是安静的封面页（清晰固定插画背景、大时钟、头像与名字；上滑时背景渐进变模糊），点击、上滑、滚轮上滚、方向上键或按其他任意键才展开解锁面板（头像与玻璃卡片），展开后自动开始可用的人脸 / 指纹识别，支持 PIN、人脸与指纹解锁，界面与铜雀应用锁区分。封面页不会自动开启摄像头或指纹识别，直接输入 PIN 不启动识别；点击卡片上的识别图标或按空格键可重新开始；按 Esc、下滑、滚轮下滚或方向下键回到封面页并停止识别。直接输入 PIN 即可解锁。待机（默认 3 分钟）中继续无操作时锁屏会在黑屏背后待命，待机不会自行退出或亮屏，移动鼠标或按键唤醒后直接显示锁屏；锁屏界面无操作达到待机时间后同样进入待机，唤醒回到锁屏。全屏应用、录屏 / 截屏遮罩、离开一下与铜雀应用锁激活时自动跳过。"
                        color: Expressive.contentVariantLight
                        font.family: Expressive.fontFamily
                        font.pixelSize: Expressive.type.caption.size
                    }

                    Item {
                        width: parent.width
                        height: 32
                        Toggle {
                            id: idleLockEnabledToggle
                            anchors.left: parent.left
                            anchors.verticalCenter: parent.verticalCenter
                            checked: Lock.idleLockEnabled
                            onToggled: (c) => Lock.setIdleLockEnabled(c)
                        }
                        Text {
                            anchors.left: idleLockEnabledToggle.right
                            anchors.leftMargin: 8
                            anchors.verticalCenter: parent.verticalCenter
                            text: "闲置后自动进入锁屏（需先设置 PIN）"
                            color: Expressive.contentLight
                            font.family: Expressive.fontFamily
                            font.pixelSize: Expressive.type.bodyMedium.size
                        }
                    }

                    Row {
                        spacing: 8
                        Repeater {
                            model: [5, 10, 15, 30]
                            delegate: Rectangle {
                                height: 34
                                width: idleChipLabel.implicitWidth + 26
                                radius: Expressive.shapeFull
                                readonly property bool selected: Lock.idleLockTimeoutSec === modelData * 60
                                color: selected ? App.accentColor : Expressive.surfaceContainerHighLight
                                Text {
                                    id: idleChipLabel
                                    anchors.centerIn: parent
                                    text: modelData + " 分钟"
                                    color: parent.selected ? App.onAccentColor : Expressive.contentLight
                                    font.family: Expressive.fontFamily
                                    font.pixelSize: Expressive.type.caption.size
                                }
                                MouseArea {
                                    anchors.fill: parent
                                    onClicked: Lock.setIdleLockTimeoutSec(modelData * 60)
                                }
                            }
                        }
                    }

                    Row {
                        spacing: 8
                        Text {
                            anchors.verticalCenter: parent.verticalCenter
                            text: "自定义（分钟）"
                            color: Expressive.contentVariantLight
                            font.family: Expressive.fontFamily
                            font.pixelSize: Expressive.type.caption.size
                        }
                        InputField {
                            id: idleCustomField
                            width: 96
                            placeholderText: "1–1440"
                            maxLength: 4
                            text: String(Math.round(Lock.idleLockTimeoutSec / 60))
                            onEdited: page.idleCustomError = ""
                            onAccepted: page.applyIdleCustom()
                        }
                        Button {
                            text: "应用"
                            buttonRole: 2
                            onClicked: page.applyIdleCustom()
                        }
                    }

                    Text {
                        width: parent.width
                        wrapMode: Text.Wrap
                        visible: page.idleCustomError.length > 0
                        text: page.idleCustomError
                        color: Expressive.error
                        font.family: Expressive.fontFamily
                        font.pixelSize: Expressive.type.caption.size
                    }

                    Button {
                        text: "立即锁定屏幕"
                        buttonRole: 1
                        onClicked: App.lockNow()
                    }

                    Text {
                        width: parent.width
                        wrapMode: Text.Wrap
                        text: "全局快捷键：Win+Shift+P 可随时立即锁屏（Win+L 由 Windows 保留，无法被接管）。"
                        color: Expressive.contentVariantLight
                        font.family: Expressive.fontFamily
                        font.pixelSize: Expressive.type.caption.size
                    }

                    Text {
                        width: parent.width
                        wrapMode: Text.Wrap
                        text: "自绘锁屏只遮挡屏幕，按 Ctrl+Alt+Del 可打开 Windows 安全界面；它不会替代 Windows 登录锁屏，也不读取 Windows 账户密码。"
                        color: Expressive.contentVariantLight
                        font.family: Expressive.fontFamily
                        font.pixelSize: Expressive.type.caption.size
                    }

                    Connections {
                        target: Lock
                        function onChanged() {
                            if (!idleCustomField.inputFocus)
                                idleCustomField.text = String(Math.round(Lock.idleLockTimeoutSec / 60))
                        }
                    }
                }
            }

            // Rules section
            Column {
                width: parent.width
                spacing: 12

                Row {
                    width: parent.width
                    height: 40
                    Text {
                        anchors.verticalCenter: parent.verticalCenter
                        text: "要锁的程序"
                        color: Expressive.contentLight
                        font.family: Expressive.fontFamily
                        font.pixelSize: Expressive.type.titleMedium.size
                        font.weight: Expressive.type.titleMedium.weight
                    }
                    Item { width: parent.width - 220; height: 1 }
                    Button {
                        text: "从运行中选择…"
                        buttonRole: 2
                        onClicked: page.openRunningApps()
                    }
                }

                Text {
                    width: parent.width
                    wrapMode: Text.Wrap
                    text: "在开始屏幕右键应用 →「设置应用锁」，即可跳转到此页为该应用设置锁定。"
                    color: Expressive.contentVariantLight
                    font.family: Expressive.fontFamily
                    font.pixelSize: Expressive.type.caption.size
                }

                Text {
                    width: parent.width
                    wrapMode: Text.Wrap
                    visible: Lock.actionError.length > 0 && page.modalMode.length === 0
                    text: Lock.actionError
                    color: Expressive.error
                    font.family: Expressive.fontFamily
                    font.pixelSize: Expressive.type.caption.size
                }

                Text {
                    visible: Lock.rules.length === 0
                    width: parent.width
                    wrapMode: Text.Wrap
                    text: "还没有要锁的程序。可以添加 exe，或从正在运行的程序里选择。"
                    color: Expressive.contentVariantLight
                    font.family: Expressive.fontFamily
                    font.pixelSize: Expressive.type.bodyMedium.size
                }

                Repeater {
                    model: Lock.rules
                    delegate: Rectangle {
                        width: parent.width
                        height: ruleCol.implicitHeight + 28
                        radius: Expressive.shapeLg
                        color: Expressive.surfaceContainerLowLight
                        border.width: 1
                        border.color: Expressive.withAlpha(Expressive.outlineVariantLight, 0.5)

                        Column {
                            id: ruleCol
                            x: 16
                            y: 14
                            width: parent.width - 32
                            spacing: 8

                            Row {
                                width: parent.width
                                spacing: 10

                                Column {
                                    width: parent.width - 150
                                    spacing: 2
                                    Row {
                                        spacing: 8
                                        Text {
                                            text: modelData.name
                                            color: Expressive.contentLight
                                            font.family: Expressive.fontFamily
                                            font.pixelSize: Expressive.type.bodyMedium.size
                                            font.weight: 600
                                        }
                                        Rectangle {
                                            visible: modelData.hasOwnPin
                                            height: 20
                                            width: ownPinText.implicitWidth + 14
                                            radius: Expressive.shapeFull
                                            color: Expressive.withAlpha(App.accentColor, 0.18)
                                            Text {
                                                id: ownPinText
                                                anchors.centerIn: parent
                                                text: "独立 PIN"
                                                color: Expressive.contentLight
                                                font.family: Expressive.fontFamily
                                                font.pixelSize: 11
                                            }
                                        }
                                    }
                                    Text {
                                        width: parent.width
                                        elide: Text.ElideMiddle
                                        text: modelData.kind === "package" ? "商店应用 · " + modelData.match
                                                                           : modelData.match
                                        color: Expressive.contentVariantLight
                                        font.family: Expressive.fontFamily
                                        font.pixelSize: Expressive.type.caption.size
                                    }
                                }

                                Toggle {
                                    anchors.verticalCenter: parent.verticalCenter
                                    checked: modelData.enabled
                                    onToggled: (c) => {
                                        if (c) {
                                            Lock.setRuleEnabled(modelData.id, true)
                                        } else {
                                            page.askPin("关闭这条规则的锁定需要 PIN。", function() {
                                                Lock.setRuleEnabled(modelData.id, false)
                                            })
                                        }
                                    }
                                }
                            }

                            Row {
                                spacing: 8
                                Button {
                                    text: modelData.hasOwnPin ? "修改独立 PIN" : "设置独立 PIN"
                                    buttonRole: 3
                                    onClicked: page.askPin("设置独立 PIN 需要先验证主 PIN。", function() {
                                        page.rulePinId = modelData.id
                                        page.rulePinName = modelData.name
                                        rulePinField.clear()
                                        page.openModal("rulePin", "独立 PIN · " + modelData.name)
                                    })
                                }
                                Button {
                                    visible: Lock.faceCameraAvailable
                                    text: "录入人脸"
                                    buttonRole: 3
                                    onClicked: page.askPin("录入人脸需要先验证主 PIN。", function() {
                                        page.openFaceEnroll(modelData.id, modelData.name)
                                    })
                                }
                                Button {
                                    visible: modelData.hasFace
                                    text: "删除人脸"
                                    buttonRole: 3
                                    onClicked: page.askPin("删除该规则的人脸需要验证主 PIN。", function() {
                                        Lock.deleteFace(modelData.id)
                                    })
                                }
                                Button {
                                    text: "删除"
                                    buttonRole: 3
                                    onClicked: {
                                        var id = modelData.id
                                        var name = modelData.name
                                        page.askPin("删除规则「" + name + "」需要 PIN。", function() {
                                            Lock.removeRule(id)
                                        })
                                    }
                                }
                            }

                            Text {
                                width: parent.width
                                wrapMode: Text.Wrap
                                text: modelData.hasFace
                                    ? "人脸：已单独录入（正对摄像头自动解锁）"
                                    : (modelData.faceInherited
                                        ? "人脸：使用主人脸自动解锁"
                                        : "人脸：未录入（仅 PIN 解锁）")
                                color: Expressive.contentVariantLight
                                font.family: Expressive.fontFamily
                                font.pixelSize: Expressive.type.caption.size
                            }
                        }
                    }
                }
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

    // ---------------- Modal ----------------
    Item {
        anchors.fill: parent
        visible: page.modalMode.length > 0
        z: 1000

        Rectangle {
            anchors.fill: parent
            color: Expressive.withAlpha("#000000", 0.5)
            MouseArea {
                anchors.fill: parent
                onClicked: page.closeModal()
            }
        }

        Rectangle {
            id: modalCard
            width: 520
            height: Math.min(page.height - 120, modalCol.implicitHeight + 48)
            anchors.centerIn: parent
            radius: Expressive.shapeXl
            color: Expressive.surfaceContainerHighLight
            border.width: 1
            border.color: Expressive.withAlpha(Expressive.outlineVariantLight, 0.4)

            Column {
                id: modalCol
                x: 24
                y: 24
                width: parent.width - 48
                spacing: 12

                Text {
                    width: parent.width
                    text: page.modalTitle
                    wrapMode: Text.Wrap
                    color: Expressive.contentLight
                    font.family: Expressive.fontFamily
                    font.pixelSize: Expressive.type.subtitle.size
                    font.weight: Expressive.type.subtitle.weight
                }

                Text {
                    visible: page.modalContext.length > 0 && page.modalMode === "pin"
                    width: parent.width
                    wrapMode: Text.Wrap
                    text: page.modalContext
                    color: Expressive.contentVariantLight
                    font.family: Expressive.fontFamily
                    font.pixelSize: Expressive.type.bodyMedium.size
                }

                // PIN prompt
                Column {
                    visible: page.modalMode === "pin"
                    width: parent.width
                    spacing: 10

                    // Unified biometric loader: one ring, face/fingerprint glyph
                    // distinguishes the current method. Both recognitions still run.
                    Row {
                        visible: Lock.faceMainUsable || Lock.fingerprintUsable
                        width: parent.width
                        spacing: 12

                        Rectangle {
                            id: pinBioIndicator
                            width: 48
                            height: 48
                            radius: 12
                            color: Expressive.surfaceContainerLowLight
                            border.width: 1
                            border.color: pinBioIndicator.matched
                                ? App.accentColor
                                : Expressive.withAlpha(Expressive.outlineVariantLight, 0.35)

                            property string pinnedMode: ""
                            property bool pinned: false
                            property string lastFailureMode: "face"
                            property string lastActivityMode: "face"

                            readonly property bool faceScanning: Lock.faceState === "starting"
                                || Lock.faceState === "scanning"
                            readonly property bool faceFailed: Lock.faceState === "mismatch"
                                || Lock.faceState === "timeout" || Lock.faceState === "error"
                            readonly property bool faceMatched: Lock.faceState === "matched"
                            readonly property bool fpScanning: Lock.fingerprintState === "starting"
                                || Lock.fingerprintState === "scanning"
                            readonly property bool fpFailed: Lock.fingerprintState === "mismatch"
                                || Lock.fingerprintState === "error"
                                || Lock.fingerprintState === "unavailable"
                            readonly property bool fpMatched: Lock.fingerprintState === "matched"

                            function modeUsable(mode) {
                                return mode === "face" ? Lock.faceMainUsable : Lock.fingerprintUsable
                            }
                            function resolveMode() {
                                var faceUsable = Lock.faceMainUsable
                                var fpUsable = Lock.fingerprintUsable
                                if (!faceUsable && !fpUsable)
                                    return ""
                                if (!faceUsable)
                                    return "fingerprint"
                                if (!fpUsable)
                                    return "face"
                                if (faceMatched)
                                    return "face"
                                if (fpMatched)
                                    return "fingerprint"
                                if (pinned && modeUsable(pinnedMode))
                                    return pinnedMode
                                if (faceFailed && !fpFailed && !faceScanning)
                                    return "face"
                                if (fpFailed && !faceFailed && !fpScanning)
                                    return "fingerprint"
                                if (faceFailed && fpFailed)
                                    return lastFailureMode
                                if (faceScanning && !fpScanning)
                                    return "face"
                                if (fpScanning && !faceScanning)
                                    return "fingerprint"
                                if (faceScanning && fpScanning)
                                    return "face"
                                return lastActivityMode === "fingerprint" ? "fingerprint" : "face"
                            }

                            readonly property string mode: resolveMode()
                            readonly property bool matched: mode === "face" ? faceMatched
                                : (mode === "fingerprint" ? fpMatched : false)
                            readonly property bool scanning: mode === "face" ? faceScanning
                                : (mode === "fingerprint" ? fpScanning : false)
                            readonly property bool failed: mode === "face" ? faceFailed
                                : (mode === "fingerprint" ? fpFailed : false)
                            readonly property bool retryable: mode === "fingerprint"
                                ? (fpFailed || Lock.fingerprintState === "idle")
                                : (faceFailed || Lock.faceState === "idle")
                            readonly property string glyphKind: matched ? "check"
                                : (mode === "fingerprint" ? "fingerprint" : "face")
                            readonly property string statusLine: mode === "fingerprint"
                                ? (Lock.fingerprintStatusText.length > 0
                                    ? Lock.fingerprintStatusText
                                    : (Lock.fingerprintState === "idle" ? "指纹验证已暂停，请输入 PIN 或重试"
                                                                        : "请将手指放在指纹传感器上"))
                                : (Lock.faceStatusText.length > 0
                                    ? Lock.faceStatusText
                                    : (Lock.faceState === "idle" ? "人脸识别已暂停，请输入 PIN 或重试"
                                                                 : "正在识别人脸…"))

                            function retry() {
                                var m = mode
                                if (m.length === 0)
                                    return
                                pinnedMode = m
                                pinned = true
                                pinBioTimer.restart()
                                if (m === "face")
                                    Lock.retryFaceVerify()
                                else
                                    Lock.retryFingerprintVerify()
                            }

                            transform: Translate { id: pinBioShakeShift }

                            TenderGlyph {
                                anchors.centerIn: parent
                                width: 32
                                height: 32
                                kind: pinBioIndicator.glyphKind
                                color: pinBioIndicator.matched ? App.accentColor
                                    : (pinBioIndicator.failed ? Expressive.contentVariantLight : App.accentColor)
                                accentColor: App.accentColor
                                active: pinBioIndicator.scanning && !pinBioIndicator.matched
                                hovered: pinBioIndicator.scanning && !pinBioIndicator.matched
                            }

                            MouseArea {
                                anchors.fill: parent
                                enabled: !pinBioIndicator.matched
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                onClicked: pinBioIndicator.retry()
                            }
                        }

                        Column {
                            width: parent.width - 48 - 12
                            spacing: 6

                            Text {
                                width: parent.width
                                wrapMode: Text.Wrap
                                text: pinBioIndicator.statusLine
                                color: Expressive.contentLight
                                font.family: Expressive.fontFamily
                                font.pixelSize: Expressive.type.bodyMedium.size
                            }

                            Rectangle {
                                visible: !pinBioIndicator.matched && pinBioIndicator.retryable
                                width: pinBioRetryText.implicitWidth + 24
                                height: 32
                                radius: Expressive.shapeFull
                                color: pinBioRetryMouse.containsMouse
                                    ? Expressive.withAlpha(App.accentColor, 0.22)
                                    : Expressive.surfaceContainerLowLight
                                border.width: 1
                                border.color: Expressive.withAlpha(Expressive.outlineVariantLight, 0.5)

                                Text {
                                    id: pinBioRetryText
                                    anchors.centerIn: parent
                                    text: pinBioIndicator.mode === "fingerprint" ? "重试指纹" : "重试人脸"
                                    color: Expressive.contentLight
                                    font.family: Expressive.fontFamily
                                    font.pixelSize: Expressive.type.labelMedium.size
                                }

                                MouseArea {
                                    id: pinBioRetryMouse
                                    anchors.fill: parent
                                    hoverEnabled: true
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: pinBioIndicator.retry()
                                }
                            }
                        }
                    }

                    Timer {
                        id: pinBioTimer
                        interval: 3000
                        repeat: false
                        onTriggered: {
                            pinBioIndicator.pinned = false
                            pinBioIndicator.pinnedMode = ""
                        }
                    }

                    SequentialAnimation {
                        id: pinBioShakeAnim
                        NumberAnimation { target: pinBioShakeShift; property: "x"; to: 9; duration: 55 }
                        NumberAnimation { target: pinBioShakeShift; property: "x"; to: -9; duration: 90 }
                        NumberAnimation { target: pinBioShakeShift; property: "x"; to: 7; duration: 70 }
                        NumberAnimation { target: pinBioShakeShift; property: "x"; to: -7; duration: 70 }
                        NumberAnimation { target: pinBioShakeShift; property: "x"; to: 0; duration: 60 }
                    }

                    InputField {
                        id: pinModalField
                        width: parent.width
                        placeholderText: "输入 PIN（也可使用人脸或指纹）"
                        echoMode: TextInput.Password
                        maxLength: 6
                        onAccepted: page.confirmModal()
                        onEdited: {
                            page.modalError = ""
                            Lock.clearActionError()
                            if (text.length > 0 && Lock.faceVerifyActive)
                                Lock.cancelFaceVerify()
                            if (text.length > 0 && Lock.fingerprintVerifyActive)
                                Lock.cancelFingerprintVerify()
                        }
                    }
                }

                // Change PIN
                Column {
                    visible: page.modalMode === "changePin"
                    width: parent.width
                    spacing: 10
                    InputField {
                        id: oldPinField
                        width: parent.width
                        placeholderText: "当前 PIN"
                        echoMode: TextInput.Password
                        maxLength: 6
                        onEdited: { page.modalError = ""; Lock.clearActionError() }
                    }
                    InputField {
                        id: newPinField
                        width: parent.width
                        placeholderText: "新 PIN（6 位数字或英文字母）"
                        echoMode: TextInput.Password
                        maxLength: 6
                        onEdited: { page.modalError = ""; Lock.clearActionError() }
                    }
                    InputField {
                        id: newPinConfirmField
                        width: parent.width
                        placeholderText: "再输一次新 PIN"
                        echoMode: TextInput.Password
                        maxLength: 6
                        onEdited: { page.modalError = ""; Lock.clearActionError() }
                    }
                }

                // Security question
                Column {
                    visible: page.modalMode === "question"
                    width: parent.width
                    spacing: 10
                    Flow {
                        width: parent.width
                        spacing: 8
                        Repeater {
                            model: Lock.questionPresets
                            delegate: Rectangle {
                                width: Math.min(parent.width, ql.implicitWidth + 24)
                                height: 34
                                radius: Expressive.shapeFull
                                color: page.selectedQuestion === modelData
                                    ? App.accentColor : Expressive.surfaceContainerLowLight
                                Text {
                                    id: ql
                                    anchors.centerIn: parent
                                    text: modelData
                                    color: page.selectedQuestion === modelData
                                        ? App.onAccentColor : Expressive.contentLight
                                    font.family: Expressive.fontFamily
                                    font.pixelSize: Expressive.type.caption.size
                                }
                                MouseArea {
                                    anchors.fill: parent
                                    onClicked: page.selectedQuestion = modelData
                                }
                            }
                        }
                    }
                    InputField {
                        id: customQuestionField
                        width: parent.width
                        placeholderText: "或者输入自定义问题"
                        maxLength: 80
                        onTextChanged: {
                            if (text.length > 0)
                                page.selectedQuestion = text
                        }
                        onEdited: { page.modalError = ""; Lock.clearActionError() }
                    }
                    InputField {
                        id: questionAnswerField
                        width: parent.width
                        placeholderText: "密保答案"
                        maxLength: 64
                        onEdited: { page.modalError = ""; Lock.clearActionError() }
                    }
                }

                // Recovery code display
                Column {
                    visible: page.modalMode === "recoveryCode"
                    width: parent.width
                    spacing: 10
                    Text {
                        width: parent.width
                        wrapMode: Text.Wrap
                        text: "请立即保存这串恢复码。它只显示这一次，重新生成后旧码失效。"
                        color: Expressive.contentVariantLight
                        font.family: Expressive.fontFamily
                        font.pixelSize: Expressive.type.bodyMedium.size
                    }
                    Rectangle {
                        width: parent.width
                        height: 64
                        radius: Expressive.shapeLg
                        color: Expressive.surfaceContainerLowLight
                        Text {
                            anchors.centerIn: parent
                            text: Lock.lastRecoveryCode
                            color: Expressive.contentLight
                            font.family: "Consolas"
                            font.pixelSize: 26
                            font.weight: 600
                            font.letterSpacing: 3
                        }
                    }
                }

                // Rule PIN
                Column {
                    visible: page.modalMode === "rulePin"
                    width: parent.width
                    spacing: 10
                    Text {
                        width: parent.width
                        wrapMode: Text.Wrap
                        text: "为「" + page.rulePinName + "」设置独立 PIN。设置后主 PIN 不能解锁它；留空并保存可清除独立 PIN。"
                        color: Expressive.contentVariantLight
                        font.family: Expressive.fontFamily
                        font.pixelSize: Expressive.type.caption.size
                    }
                    InputField {
                        id: rulePinField
                        width: parent.width
                        placeholderText: "独立 PIN（留空清除）"
                        echoMode: TextInput.Password
                        maxLength: 6
                        onEdited: { page.modalError = ""; Lock.clearActionError() }
                    }
                }

                // Face enrollment
                Column {
                    visible: page.modalMode === "faceEnroll"
                    width: parent.width
                    spacing: 12

                    Row {
                        anchors.horizontalCenter: parent.horizontalCenter
                        spacing: 14
                        FacePreview {
                            previewWidth: 230
                            previewHeight: 172
                            cornerRadius: 20
                            iconSize: 64
                        }
                    }

                    Row {
                        anchors.horizontalCenter: parent.horizontalCenter
                        spacing: 8
                        Repeater {
                            model: ["正面", "稍向左转", "稍向右转"]
                            Rectangle {
                                width: stageText.implicitWidth + 26
                                height: 30
                                radius: Expressive.shapeFull
                                property bool done: index < Lock.faceEnrollCaptured
                                property bool current: index === Lock.faceEnrollStage
                                    && Lock.faceState === "enrolling"
                                color: done || current ? App.accentColor
                                                       : Expressive.surfaceContainerLowLight
                                border.width: done || current ? 0 : 1
                                border.color: Expressive.withAlpha(Expressive.outlineVariantLight, 0.5)
                                Text {
                                    id: stageText
                                    anchors.centerIn: parent
                                    text: (parent.done ? "✓ " : "") + modelData
                                    color: parent.done || parent.current
                                        ? App.onAccentColor : Expressive.contentVariantLight
                                    font.family: Expressive.fontFamily
                                    font.pixelSize: Expressive.type.labelMedium.size
                                }
                            }
                        }
                    }

                    Text {
                        width: parent.width
                        horizontalAlignment: Text.AlignHCenter
                        wrapMode: Text.Wrap
                        text: Lock.faceState === "downloading"
                            ? (Lock.faceStatusText.length > 0
                                ? Lock.faceStatusText
                                : Lock.faceModelStatusText)
                            : (Lock.faceStatusText.length > 0
                                ? Lock.faceStatusText
                                : "按提示分别保持正面、稍向左转、稍向右转")
                        color: Lock.faceState === "error" || Lock.faceState === "unavailable"
                            ? Expressive.error : Expressive.contentLight
                        font.family: Expressive.fontFamily
                        font.pixelSize: Expressive.type.bodyMedium.size
                    }

                    Text {
                        width: parent.width
                        horizontalAlignment: Text.AlignHCenter
                        wrapMode: Text.Wrap
                        visible: Lock.faceState === "done"
                        text: "人脸模板已加密保存在本机，不会保存照片。"
                        color: Expressive.contentVariantLight
                        font.family: Expressive.fontFamily
                        font.pixelSize: Expressive.type.caption.size
                    }

                    Button {
                        anchors.horizontalCenter: parent.horizontalCenter
                        visible: Lock.faceState === "error" || Lock.faceState === "unavailable"
                        text: "重试"
                        buttonRole: 2
                        onClicked: Lock.beginFaceEnroll(page.faceTargetId)
                    }
                }

                // Running apps
                Column {
                    visible: page.modalMode === "running"
                    width: parent.width
                    spacing: 10
                    InputField {
                        id: runningSearch
                        width: parent.width
                        placeholderText: "搜索程序名称或路径"
                        onEdited: page.runningQuery = text
                    }
                    Flickable {
                        width: parent.width
                        height: 300
                        contentHeight: runningCol.height
                        clip: true
                        Column {
                            id: runningCol
                            width: parent.width
                            spacing: 6
                            Repeater {
                                model: page.filteredRunning()
                                delegate: Rectangle {
                                    width: parent.width
                                    height: 52
                                    radius: Expressive.shapeMd
                                    color: rowMouse.containsMouse
                                        ? Expressive.surfaceContainerHighLight
                                        : Expressive.surfaceContainerLowLight
                                    border.width: 1
                                    border.color: rowMouse.containsMouse
                                        ? Expressive.withAlpha(App.accentColor, 0.5)
                                        : Expressive.withAlpha(Expressive.outlineVariantLight, 0.4)
                                    scale: rowMouse.pressed ? 0.995 : (rowMouse.containsMouse ? 1.006 : 1.0)

                                    Behavior on color {
                                        ColorAnimation { duration: App.reducedMotion ? 1 : Expressive.motionExpressiveFastEffects }
                                    }
                                    Behavior on border.color {
                                        ColorAnimation { duration: App.reducedMotion ? 1 : Expressive.motionExpressiveFastEffects }
                                    }
                                    Behavior on scale {
                                        enabled: !App.reducedMotion
                                        NumberAnimation { duration: 160; easing.type: Easing.OutCubic }
                                    }
                                    Column {
                                        x: 12
                                        y: 8
                                        width: parent.width - 24
                                        spacing: 1
                                        Text {
                                            width: parent.width
                                            elide: Text.ElideRight
                                            text: modelData.name
                                            color: Expressive.contentLight
                                            font.family: Expressive.fontFamily
                                            font.pixelSize: Expressive.type.bodyMedium.size
                                            font.weight: 500
                                        }
                                        Text {
                                            width: parent.width
                                            elide: Text.ElideMiddle
                                            text: modelData.path.length > 0 ? modelData.path : modelData.aumid
                                            color: Expressive.contentVariantLight
                                            font.family: Expressive.fontFamily
                                            font.pixelSize: Expressive.type.caption.size
                                        }
                                    }
                                    MouseArea {
                                        id: rowMouse
                                        anchors.fill: parent
                                        hoverEnabled: true
                                        onClicked: {
                                            if (Lock.addRule(modelData.kind, modelData.match, modelData.name)) {
                                                page.closeModal()
                                            } else {
                                                page.modalError = Lock.actionError
                                            }
                                        }
                                    }
                                }
                            }
                            Text {
                                visible: page.filteredRunning().length === 0
                                text: "没有匹配的运行中程序"
                                color: Expressive.contentVariantLight
                                font.family: Expressive.fontFamily
                                font.pixelSize: Expressive.type.bodyMedium.size
                            }
                        }
                    }
                }

                Text {
                    width: parent.width
                    wrapMode: Text.Wrap
                    visible: activeError().length > 0
                    text: activeError()
                    color: Expressive.error
                    font.family: Expressive.fontFamily
                    font.pixelSize: Expressive.type.caption.size
                }

                Row {
                    anchors.right: parent.right
                    spacing: 8

                    Button {
                        text: page.modalMode === "recoveryCode"
                            ? "我已保存"
                            : (page.modalMode === "faceEnroll" && Lock.faceState === "done" ? "完成" : "取消")
                        buttonRole: 2
                        onClicked: {
                            if (page.modalMode === "recoveryCode")
                                Lock.clearRecoveryCode()
                            page.closeModal()
                        }
                    }
                    Button {
                        visible: page.modalMode !== "recoveryCode" && page.modalMode !== "running"
                            && page.modalMode !== "faceEnroll"
                        text: "确定"
                        buttonRole: 1
                        onClicked: page.confirmModal()
                    }
                }
            }
        }
    }

    function confirmModal() {
        modalError = ""
        if (modalMode === "pin") {
            var pin = pinModalField.text
            if (Lock.verifyPin(pin)) {
                var action = pendingAction
                closeModal()
                if (action)
                    action(pin)
            }
        } else if (modalMode === "changePin") {
            if (Lock.changePin(oldPinField.text, newPinField.text, newPinConfirmField.text))
                closeModal()
        } else if (modalMode === "question") {
            var selected = customQuestionField.text.trim().length > 0
                ? customQuestionField.text.trim() : page.selectedQuestion
            if (Lock.setSecurityQuestion(selected, questionAnswerField.text))
                closeModal()
        } else if (modalMode === "rulePin") {
            if (Lock.setRulePin(page.rulePinId, rulePinField.text))
                closeModal()
        }
    }
}
