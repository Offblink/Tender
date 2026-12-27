import QtQuick
import Tender

                   Rectangle {
                       id: routineCard
                       property Item dragRoot: null
                       property var host: null
                       readonly property bool hovered: routineCardMouse.containsMouse
                           && dragRoot.dragId === ""
                       x: dragRoot.dragId === "reminder"
                           ? dragRoot.dragX("reminder")
                           : dragRoot.visualSlotX("reminder")
                       y: dragRoot.dragId === "reminder"
                           ? dragRoot.dragY("reminder")
                           : dragRoot.visualSlotY("reminder")
                       width: dragRoot.fittedWidth("reminder")
                       height: Expressive.grid.tileLarge
                       z: dragRoot.dragId === "reminder" ? 20 : (hovered ? 5 : 0)
                       radius: Expressive.shapeXl
                       color: Expressive.secondaryContainer
                       clip: true
                       scale: hovered ? 1.014 : 1.0

                       Behavior on scale {
                           enabled: !App.reducedMotion
                           NumberAnimation { duration: 180; easing.type: Easing.OutCubic }
                       }

                       transform: Translate {
                           y: routineCard.hovered ? -2 : 0
                           Behavior on y {
                               NumberAnimation {
                                   duration: App.reducedMotion ? 1 : Expressive.motionExpressiveFastEffects
                                   easing.type: Easing.OutCubic
                               }
                           }
                       }

                       Behavior on x {
                           enabled: dragRoot.dragId !== "reminder" && (dragRoot.shiftAnim || dragRoot.settleId === "reminder")
                           NumberAnimation {
                               duration: App.reducedMotion ? 1 : 180
                               easing.type: Easing.OutBack
                               easing.overshoot: 1.04
                           }
                       }

                       Behavior on y {
                           enabled: dragRoot.dragId !== "reminder" && (dragRoot.shiftAnim || dragRoot.settleId === "reminder")
                           NumberAnimation {
                               duration: App.reducedMotion ? 1 : 180
                               easing.type: Easing.OutBack
                               easing.overshoot: 1.04
                           }
                       }

MouseArea {
   id: routineCardMouse
   anchors.fill: parent
   acceptedButtons: Qt.LeftButton
   preventStealing: true
   onPressed: (mouse) => {
       var p = mapToItem(dragRoot, mouse.x, mouse.y)
       dragRoot.beginDrag("reminder", p)
                           }
                           onPositionChanged: (mouse) => {
                               if (!pressed)
                                   return
                               var p = mapToItem(dragRoot, mouse.x, mouse.y)
                               dragRoot.updateDrag("reminder", p)
                           }
                           onReleased: dragRoot.endDrag("reminder")
                           onCanceled: dragRoot.endDrag("reminder")
                       }

                       CardHoverTint { hovered: routineCard.hovered }

                       Item {
                           anchors.fill: parent
                           anchors.margins: 16

                           Item {
                               id: routineHeader
                               width: parent.width
                               height: 28

                               Text {
                                   anchors.left: parent.left
                                   anchors.verticalCenter: parent.verticalCenter
                                   text: "提醒"
                                   color: Expressive.contentSecondaryContainer
                                   font.family: Expressive.fontFamily
                                   font.pixelSize: Expressive.type.titleMedium.size
                                   font.weight: Expressive.type.titleMedium.weight
                               }

                               Item {
                                   id: routineAddButton
                                   anchors.right: parent.right
                                   anchors.verticalCenter: parent.verticalCenter
                                   width: 28
                                   height: 28

                                   Rectangle {
                                       anchors.fill: parent
                                       radius: Expressive.shapeFull
                                       color: routineAddMouse.containsMouse
                                           ? Expressive.withAlpha(Expressive.contentSecondaryContainer, 0.18)
                                           : Expressive.withAlpha(Expressive.contentSecondaryContainer, 0.08)
                                       Behavior on color {
                                           ColorAnimation { duration: App.reducedMotion ? 1 : Expressive.motionExpressiveFastEffects }
                                       }
                                   }

                                   Text {
                                       anchors.centerIn: parent
                                       text: "\uE710"
                                       color: Expressive.contentSecondaryContainer
                                       font.family: "Segoe MDL2 Assets"
                                       font.pixelSize: 11
                                       rotation: routineAddMouse.containsMouse ? 180 : 0
                                       scale: routineAddMouse.containsMouse ? 1.18 : 1.0
                                       Behavior on rotation {
                                           enabled: !App.reducedMotion
                                           NumberAnimation { duration: 260; easing.type: Easing.OutCubic }
                                       }
                                       Behavior on scale {
                                           enabled: !App.reducedMotion
                                           NumberAnimation { duration: 180; easing.type: Easing.OutBack; easing.overshoot: 1.15 }
                                       }
                                   }

                                   MouseArea {
                                       id: routineAddMouse
                                       anchors.fill: parent
                                       hoverEnabled: true
                                       cursorShape: Qt.PointingHandCursor
                                       onClicked: host.openRoutineAdd()
                                   }
                               }
                           }

                           Text {
                               id: routineSub
                               anchors.top: routineHeader.bottom
                               anchors.topMargin: 2
                               width: parent.width
                               text: App.routines.length > 0
                                   ? "按时间排序 · " + App.routines.length + " 条"
                                       + (host.routineMemoCount() > 0
                                           ? " · " + host.routineMemoCount() + " 条随手" : "")
                                   : "定时提醒或随手备忘"
                               elide: Text.ElideRight
                               color: Expressive.withAlpha(Expressive.contentSecondaryContainer, 0.72)
                               font.family: Expressive.fontFamily
                               font.pixelSize: Expressive.type.caption.size
                           }

                           ListView {
                               id: routineList
                               visible: App.routines.length > 0
                               anchors.top: routineSub.bottom
                               anchors.topMargin: 6
                               anchors.left: parent.left
                               anchors.right: parent.right
                               height: Math.min(contentHeight,
                                   Math.max(0, parent.height
                                       - (routineSub.y + routineSub.height + 6) - 4))
                               interactive: contentHeight > height
                               clip: true
                               spacing: 2
                               model: App.routines

                               delegate: Rectangle {
                                   id: routineRow
                                   readonly property bool done: host.routineDone(modelData)
                                   width: routineList.width - 10
                                   height: 40
                                   radius: Expressive.shapeMd
                                   color: routineRowMouse.containsMouse
                                       ? Expressive.withAlpha(Expressive.contentSecondaryContainer, 0.10)
                                       : "transparent"

                                   Behavior on color {
                                       ColorAnimation { duration: App.reducedMotion ? 1 : Expressive.motionExpressiveFastEffects }
                                   }

MouseArea {
   id: routineRowMouse
   anchors.fill: parent
   hoverEnabled: true
   preventStealing: true
   property bool dragged: false

                                       onPressed: (mouse) => {
                                           dragged = false
                                           var p = mapToItem(dragRoot, mouse.x, mouse.y)
                                           dragRoot.beginDrag("reminder", p)
                                       }
                                       onPositionChanged: (mouse) => {
                                           if (!pressed)
                                               return
                                           var p = mapToItem(dragRoot, mouse.x, mouse.y)
                                           dragRoot.updateDrag("reminder", p)
                                           if (dragRoot.didDrag)
                                               dragged = true
                                       }
                                       onReleased: (mouse) => {
                                           if (dragRoot.didDrag)
                                               dragged = true
                                           dragRoot.endDrag("reminder")
                                           if (!dragged)
                                               host.openRoutineEdit(modelData)
                                           dragged = false
                                       }
                                       onCanceled: {
                                           dragRoot.endDrag("reminder")
                                           dragged = false
                                       }
                                   }

                                   Rectangle {
                                       id: doneCircle
                                       x: 4
                                       anchors.verticalCenter: parent.verticalCenter
                                       width: 20
                                       height: 20
                                       radius: Expressive.shapeFull
                                       color: routineRow.done ? App.accentColor : "transparent"
                                       border.width: 1.5
                                       border.color: routineRow.done
                                           ? App.accentColor
                                           : (doneCircleMouse.containsMouse
                                              ? App.accentColor
                                              : Expressive.withAlpha(Expressive.contentSecondaryContainer, 0.5))
                                       scale: doneCircleMouse.containsMouse
                                           ? (doneCircleMouse.pressed ? 0.92 : 1.14) : 1.0

                                       Behavior on scale {
                                           enabled: !App.reducedMotion
                                           NumberAnimation {
                                               duration: doneCircleMouse.pressed ? 90 : 180
                                               easing.type: Easing.OutBack
                                               easing.overshoot: 1.12
                                           }
                                       }

                                       Text {
                                           anchors.centerIn: parent
                                           visible: routineRow.done
                                           text: "\uE73E"
                                           color: App.onAccentColor
                                           font.family: "Segoe MDL2 Assets"
                                           font.pixelSize: 10
                                       }

                                       MouseArea {
                                           id: doneCircleMouse
                                           anchors.fill: parent
                                           hoverEnabled: true
                                           cursorShape: Qt.PointingHandCursor
                                           onClicked: host.toggleRoutineDone(modelData)
                                       }
                                   }

                                   Column {
                                       x: 32
                                       anchors.verticalCenter: parent.verticalCenter
                                       width: parent.width - 32 - 2
                                       spacing: 0

                                       Row {
                                           width: parent.width
                                           spacing: 6

                                           Text {
                                               anchors.verticalCenter: parent.verticalCenter
                                               visible: modelData.repeat !== "memo"
                                               text: modelData.time
                                               color: routineRow.done
                                                   ? Expressive.withAlpha(Expressive.contentSecondaryContainer, 0.55)
                                                   : Expressive.contentSecondaryContainer
                                               font.family: Expressive.fontFamily
                                               font.pixelSize: Expressive.type.bodyMedium.size
                                               font.weight: 600
                                           }

                                           Text {
                                               anchors.verticalCenter: parent.verticalCenter
                                               width: parent.width
                                                   - (modelData.repeat === "memo" ? 0 : 46)
                                               text: modelData.title.length > 0 ? modelData.title : "提醒"
                                               elide: Text.ElideRight
                                               color: routineRow.done
                                                   ? Expressive.withAlpha(Expressive.contentSecondaryContainer, 0.55)
                                                   : Expressive.contentSecondaryContainer
                                               font.family: Expressive.fontFamily
                                               font.pixelSize: Expressive.type.bodyMedium.size
                                               font.strikeout: routineRow.done
                                           }
                                       }

                                       Text {
                                           width: parent.width
                                           text: host.routineBadge(modelData)
                                           elide: Text.ElideRight
                                           color: Expressive.withAlpha(Expressive.contentSecondaryContainer, 0.7)
                                           font.family: Expressive.fontFamily
                                           font.pixelSize: Expressive.type.caption.size
                                       }
                                   }
                               }
                           }

                           Text {
                               visible: App.routines.length === 0
                               anchors.top: routineSub.bottom
                               anchors.topMargin: 26
                               width: parent.width
                               horizontalAlignment: Text.AlignHCenter
                               text: "还没有提醒\n点右上角 + 添加"
                               color: Expressive.withAlpha(Expressive.contentSecondaryContainer, 0.72)
                               font.family: Expressive.fontFamily
                               font.pixelSize: Expressive.type.bodyMedium.size
                               lineHeight: 1.2
                           }

                           ScrollBar {
                               target: routineList
                               active: routineList.visible
                               anchors.top: routineList.top
                               anchors.bottom: routineList.bottom
                               anchors.right: parent.right
                               anchors.rightMargin: -10
                           }
                       }

                   }
