import QtQuick
import Tender

                   Rectangle {
                       id: stateStatsCard
                       property Item dragRoot: null
                       property var host: null
                       readonly property var stats: host.monthStateStats
                       readonly property bool hovered: stateCardMouse.containsMouse
                           && dragRoot.dragId === ""
                       readonly property real naturalWidth: Math.max(240,
                           Math.max(stateCardTitle.implicitWidth,
                                    stateCardSubtitle.implicitWidth,
                                    stateCardCount.implicitWidth + 16
                                        + stateCardActive.implicitWidth,
                                    stateCardLegend.implicitWidth,
                                    stateCardFooter.implicitWidth) + 40)
                       x: dragRoot.dragId === "state"
                           ? dragRoot.dragX("state")
                           : dragRoot.visualSlotX("state")
                       y: dragRoot.dragId === "state"
                           ? dragRoot.dragY("state")
                           : dragRoot.visualSlotY("state")
                       width: dragRoot.fittedWidth("state")
                       visible: width >= 200
                       height: Expressive.grid.tileLarge
                       z: dragRoot.dragId === "state" ? 20 : (hovered ? 5 : 0)
                       radius: Expressive.shapeXl
                       color: Expressive.primaryContainer
                       clip: true
                       scale: hovered ? 1.014 : 1.0

                       Behavior on scale {
                           enabled: !App.reducedMotion
                           NumberAnimation { duration: 180; easing.type: Easing.OutCubic }
                       }

                       transform: Translate {
                           y: stateStatsCard.hovered ? -2 : 0
                           Behavior on y {
                               NumberAnimation {
                                   duration: App.reducedMotion ? 1 : Expressive.motionExpressiveFastEffects
                                   easing.type: Easing.OutCubic
                               }
                           }
                       }

                       Behavior on x {
                           enabled: dragRoot.dragId !== "state" && (dragRoot.shiftAnim || dragRoot.settleId === "state")
                           NumberAnimation {
                               duration: App.reducedMotion ? 1 : 180
                               easing.type: Easing.OutBack
                               easing.overshoot: 1.04
                           }
                       }

                       Behavior on y {
                           enabled: dragRoot.dragId !== "state" && (dragRoot.shiftAnim || dragRoot.settleId === "state")
                           NumberAnimation {
                               duration: App.reducedMotion ? 1 : 180
                               easing.type: Easing.OutBack
                               easing.overshoot: 1.04
                           }
                       }

MouseArea {
   id: stateCardMouse
   anchors.fill: parent
   hoverEnabled: true
   acceptedButtons: Qt.LeftButton
   preventStealing: true
   property bool dragged: false

                           onPressed: (mouse) => {
                               dragged = false
                               var p = mapToItem(dragRoot, mouse.x, mouse.y)
                               dragRoot.beginDrag("state", p)
                           }
                           onPositionChanged: (mouse) => {
                               if (!pressed)
                                   return
                               var p = mapToItem(dragRoot, mouse.x, mouse.y)
                               dragRoot.updateDrag("state", p)
                               if (dragRoot.didDrag)
                                   dragged = true
                           }
                           onReleased: (mouse) => {
                               if (dragRoot.didDrag)
                                   dragged = true
                               dragRoot.endDrag("state")
                               if (!dragged) {
                                   var origin = stateStatsCard.mapToItem(host.contentItem, 0, 0)
                                   App.openPageFromCover("states", host.x + origin.x, host.y + origin.y,
                                                         stateStatsCard.width, stateStatsCard.height,
                                                         stateStatsCard.radius, stateStatsCard.color, "状态")
                               }
                               dragged = false
                           }
                           onCanceled: {
                               dragRoot.endDrag("state")
                               dragged = false
                           }
                       }

                       CardHoverTint { hovered: stateStatsCard.hovered }

                       Item {
                           anchors.fill: parent
                           anchors.margins: 20

                           Text {
                               id: stateCardTitle
                               text: "状态"
                               color: Expressive.contentPrimaryContainer
                               font.family: Expressive.fontFamily
                               font.pixelSize: Expressive.type.titleMedium.size
                               font.weight: Expressive.type.titleMedium.weight
                           }

                           Text {
                               id: stateCardIcon
                               anchors.right: parent.right
                               anchors.top: parent.top
                               text: "\uE76C"
                               color: Expressive.contentPrimaryContainer
                               opacity: stateStatsCard.hovered ? 1.0 : 0.7
                               font.family: "Segoe MDL2 Assets"
                               font.pixelSize: 13
                               Behavior on opacity {
                                   NumberAnimation { duration: App.reducedMotion ? 1 : Expressive.motionExpressiveFastEffects }
                               }
                           }

                           SequentialAnimation {
                               id: stateIconBounce
                               NumberAnimation {
                                   target: stateCardIcon; property: "scale"
                                   from: 1; to: 1.35; duration: 140; easing.type: Easing.OutCubic
                               }
                               NumberAnimation {
                                   target: stateCardIcon; property: "scale"
                                   from: 1.35; to: 1; duration: 280
                                   easing.type: Easing.OutBack; easing.overshoot: 1.6
                               }
                           }

                           Connections {
                               target: stateCardMouse
                               function onContainsMouseChanged() {
                                   if (stateCardMouse.containsMouse && !App.reducedMotion
                                           && dragRoot.dragId === "")
                                       stateIconBounce.restart()
                               }
                           }

                           Text {
                               id: stateCardSubtitle
                               anchors.top: stateCardTitle.bottom
                               anchors.topMargin: 2
                               text: host.currentDate.getFullYear() + "年"
                                   + (host.currentDate.getMonth() + 1) + "月 · "
                                   + stateStatsCard.stats.count + " 条状态 · "
                                   + stateStatsCard.stats.activeDays + " 天"
                               color: Expressive.withAlpha(Expressive.contentPrimaryContainer, 0.78)
                               font.family: Expressive.fontFamily
                               font.pixelSize: Expressive.type.labelMedium.size
                           }

                           Text {
                               id: stateCardCount
                               anchors.top: stateCardTitle.bottom
                               anchors.topMargin: 26
                               text: stateStatsCard.stats.count + " 条"
                               color: Expressive.contentPrimaryContainer
                               font.family: Expressive.fontFamily
                               font.pixelSize: 34
                               font.weight: 500
                           }

                           Text {
                               id: stateCardActive
                               visible: stateStatsCard.stats.count > 0
                               anchors.right: parent.right
                               anchors.top: stateCardTitle.bottom
                               anchors.topMargin: 42
                               text: stateStatsCard.stats.activeStates + " 种状态"
                               color: Expressive.withAlpha(Expressive.contentPrimaryContainer, 0.78)
                               font.family: Expressive.fontFamily
                               font.pixelSize: Expressive.type.labelMedium.size
                           }

                           Rectangle {
                               visible: stateStatsCard.stats.count > 0
                               y: 122
                               width: parent.width
                               height: 10
                               radius: Expressive.shapeFull
                               color: Expressive.withAlpha(Expressive.contentPrimaryContainer, 0.14)
                               clip: true

                               Row {
                                   width: parent.width
                                   height: parent.height
                                   spacing: 0

                                   Repeater {
                                       model: stateStatsCard.stats.segments
                                       delegate: Rectangle {
                                           width: modelData.percent * parent.width
                                           height: parent.height
                                           color: modelData.color
                                       }
                                   }
                               }
                           }

                           Row {
                               id: stateCardLegend
                               visible: stateStatsCard.stats.top.length > 0
                               y: 146
                               spacing: 12

                               Repeater {
                                   model: stateStatsCard.stats.top
                                   delegate: Row {
                                       spacing: 5

                                       Rectangle {
                                           anchors.verticalCenter: parent.verticalCenter
                                           width: 8
                                           height: 8
                                           radius: Expressive.shapeFull
                                           color: modelData.color
                                       }

                                       Text {
                                           text: modelData.label + " "
                                               + Math.round(modelData.percent * 100) + "%"
                                           color: Expressive.withAlpha(Expressive.contentPrimaryContainer, 0.85)
                                           font.family: Expressive.fontFamily
                                           font.pixelSize: Expressive.type.caption.size
                                       }
                                   }
                               }
                           }

                           Text {
                               visible: stateStatsCard.stats.count === 0
                               y: 122
                               width: parent.width
                               text: "还没有状态\n点击查看统计"
                               color: Expressive.withAlpha(Expressive.contentPrimaryContainer, 0.75)
                               font.family: Expressive.fontFamily
                               font.pixelSize: Expressive.type.bodyMedium.size
                           }

                           Text {
                               id: stateCardFooter
                               anchors.bottom: parent.bottom
                               text: "查看统计"
                               color: Expressive.withAlpha(Expressive.contentPrimaryContainer, 0.72)
                               font.family: Expressive.fontFamily
                               font.pixelSize: Expressive.type.caption.size
                           }
                       }

                   }
