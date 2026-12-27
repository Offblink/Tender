import QtQuick
import Tender

                   Rectangle {
                       id: weatherCard
                       property Item dragRoot: null
                       property var host: null
                       readonly property real naturalWidth: Math.max(280,
                           Math.max(weatherTempRow.implicitWidth, weatherDetailsRow.implicitWidth) + 40)
                       readonly property bool hovered: weatherCardMouse.containsMouse
                           && dragRoot.dragId === ""
                       x: dragRoot.dragId === "weather"
                           ? dragRoot.dragX("weather")
                           : dragRoot.visualSlotX("weather")
                       y: dragRoot.dragId === "weather"
                           ? dragRoot.dragY("weather")
                           : dragRoot.visualSlotY("weather")
                       width: dragRoot.fittedWidth("weather")
                       height: Expressive.grid.tileLarge
                       z: dragRoot.dragId === "weather" ? 20 : (hovered ? 5 : 0)
                       radius: Expressive.shapeXl
                       color: Expressive.tertiaryContainer
                       clip: true
                       scale: hovered ? 1.014 : 1.0

                       Behavior on scale {
                           enabled: !App.reducedMotion
                           NumberAnimation { duration: 180; easing.type: Easing.OutCubic }
                       }

                       transform: Translate {
                           y: weatherCard.hovered ? -2 : 0
                           Behavior on y {
                               NumberAnimation {
                                   duration: App.reducedMotion ? 1 : Expressive.motionExpressiveFastEffects
                                   easing.type: Easing.OutCubic
                               }
                           }
                       }

                       Behavior on x {
                           enabled: dragRoot.dragId !== "weather" && (dragRoot.shiftAnim || dragRoot.settleId === "weather")
                           NumberAnimation {
                               duration: App.reducedMotion ? 1 : 180
                               easing.type: Easing.OutBack
                               easing.overshoot: 1.04
                           }
                       }

                       Behavior on y {
                           enabled: dragRoot.dragId !== "weather" && (dragRoot.shiftAnim || dragRoot.settleId === "weather")
                           NumberAnimation {
                               duration: App.reducedMotion ? 1 : 180
                               easing.type: Easing.OutBack
                               easing.overshoot: 1.04
                           }
                       }

MouseArea {
   id: weatherCardMouse
   anchors.fill: parent
   hoverEnabled: true
   acceptedButtons: Qt.LeftButton | Qt.RightButton
   preventStealing: true
   property bool dragActive: false
                           property bool dragged: false

                           onPressed: (mouse) => {
                               dragActive = false
                               dragged = false
                               if (mouse.button === Qt.LeftButton) {
                                   var p = mapToItem(dragRoot, mouse.x, mouse.y)
                                   dragRoot.beginDrag("weather", p)
                                   dragActive = true
                               }
                           }
                           onPositionChanged: (mouse) => {
                               if (!dragActive || !pressed)
                                   return
                               var p = mapToItem(dragRoot, mouse.x, mouse.y)
                               dragRoot.updateDrag("weather", p)
                               if (dragRoot.didDrag)
                                   dragged = true
                           }
                           onReleased: (mouse) => {
                               if (dragActive) {
                                   if (dragRoot.didDrag)
                                       dragged = true
                                   dragRoot.endDrag("weather")
                                   dragActive = false
                               }
                               if (!dragged)
                                   Weather.refresh()
                               dragged = false
                           }
                           onCanceled: {
                               if (dragActive)
                                   dragRoot.endDrag("weather")
                               dragActive = false
                               dragged = false
                           }
                       }

                       CardHoverTint { hovered: weatherCard.hovered }

                       Item {
                           anchors.fill: parent
                           anchors.margins: 20

                           Row {
                               id: weatherTop
                               width: parent.width
                               spacing: 12

                               Text {
                                   anchors.verticalCenter: parent.verticalCenter
                                   text: Weather.hasData ? Weather.glyph : "\uE753"
                                   color: Expressive.contentTertiaryContainer
                                   font.family: "Segoe MDL2 Assets"
                                   font.pixelSize: 30
                               }

                               Column {
                                   anchors.verticalCenter: parent.verticalCenter
                                   width: parent.width - 30 - 12 - 34 - 12
                                   spacing: 2

                                   Text {
                                       width: parent.width
                                       text: Weather.city.length > 0 ? Weather.city : "天气"
                                       elide: Text.ElideRight
                                       color: Expressive.contentTertiaryContainer
                                       font.family: Expressive.fontFamily
                                       font.pixelSize: Expressive.type.titleMedium.size
                                       font.weight: Expressive.type.titleMedium.weight
                                   }

                                   Text {
                                       width: parent.width
                                       text: Weather.hasData
                                           ? Weather.type + " · 更新于 " + Weather.updated
                                           : (Weather.loading ? "正在定位并获取天气…"
                                              : (Weather.message.length > 0 ? Weather.message : "暂无数据"))
                                       elide: Text.ElideRight
                                       color: Expressive.withAlpha(Expressive.contentTertiaryContainer, 0.78)
                                       font.family: Expressive.fontFamily
                                       font.pixelSize: Expressive.type.labelMedium.size
                                   }
                               }

                               Item {
                                   width: 34
                                   height: 34
                                   anchors.verticalCenter: parent.verticalCenter

                                   Rectangle {
                                       anchors.fill: parent
                                       radius: Expressive.shapeFull
                                       color: weatherRefreshMouse.containsMouse
                                           ? Expressive.withAlpha(Expressive.content, 0.14)
                                           : "transparent"
                                       Behavior on color {
                                           ColorAnimation { duration: App.reducedMotion ? 1 : Expressive.motionExpressiveFastEffects }
                                       }
                                   }

                                   Text {
                                       anchors.centerIn: parent
                                       text: "\uE72C"
                                       color: Expressive.contentTertiaryContainer
                                       opacity: Weather.loading ? 0.4 : 1.0
                                       font.family: "Segoe MDL2 Assets"
                                       font.pixelSize: 14
                                       rotation: weatherRefreshMouse.containsMouse ? 360 : 0
                                       scale: weatherRefreshMouse.containsMouse ? 1.14 : 1.0
                                       Behavior on rotation {
                                           enabled: !App.reducedMotion
                                           NumberAnimation { duration: 420; easing.type: Easing.OutCubic }
                                       }
                                       Behavior on scale {
                                           enabled: !App.reducedMotion
                                           NumberAnimation { duration: 180; easing.type: Easing.OutBack; easing.overshoot: 1.12 }
                                       }
                                   }

                                   MouseArea {
                                       id: weatherRefreshMouse
                                       anchors.fill: parent
                                       hoverEnabled: true
                                       cursorShape: Qt.PointingHandCursor
                                       enabled: !Weather.loading
                                       onClicked: Weather.refresh()
                                   }
                               }
                           }

                           Row {
                               id: weatherTempRow
                               y: 48
                               spacing: 18

                               Text {
                                   text: Weather.hasData ? Weather.temp + "°" : "--°"
                                   color: Expressive.contentTertiaryContainer
                                   font.family: Expressive.fontFamily
                                   font.pixelSize: 54
                                   font.weight: 500
                               }

                               Column {
                                   anchors.verticalCenter: parent.verticalCenter
                                   spacing: 4

                                   Text {
                                       visible: Weather.hasData
                                       text: "最高 " + Weather.high + "°  ·  最低 " + Weather.low + "°"
                                       color: Expressive.contentTertiaryContainer
                                       font.family: Expressive.fontFamily
                                       font.pixelSize: Expressive.type.labelLarge.size
                                   }

                                   Text {
                                       visible: Weather.hasData && Weather.quality.length > 0
                                       text: "空气 " + Weather.quality
                                           + (Weather.pm25.length > 0 ? " · PM2.5 " + Weather.pm25 : "")
                                       color: Expressive.withAlpha(Expressive.contentTertiaryContainer, 0.78)
                                       font.family: Expressive.fontFamily
                                       font.pixelSize: Expressive.type.labelMedium.size
                                   }
                               }
                           }

                           Row {
                               id: weatherDetailsRow
                               visible: Weather.hasData
                               y: 128
                               spacing: 44

                               Column {
                                   spacing: 2

                                   Text {
                                       text: "湿度"
                                       color: Expressive.withAlpha(Expressive.contentTertiaryContainer, 0.72)
                                       font.family: Expressive.fontFamily
                                       font.pixelSize: Expressive.type.caption.size
                                   }

                                   Text {
                                       text: Weather.humidity.length > 0 ? Weather.humidity : "—"
                                       color: Expressive.contentTertiaryContainer
                                       font.family: Expressive.fontFamily
                                       font.pixelSize: Expressive.type.bodyMedium.size
                                   }
                               }

                               Column {
                                   spacing: 2

                                   Text {
                                       text: "风力风向"
                                       color: Expressive.withAlpha(Expressive.contentTertiaryContainer, 0.72)
                                       font.family: Expressive.fontFamily
                                       font.pixelSize: Expressive.type.caption.size
                                   }

                                   Text {
                                       text: Weather.wind.length > 0 ? Weather.wind : "—"
                                       color: Expressive.contentTertiaryContainer
                                       font.family: Expressive.fontFamily
                                       font.pixelSize: Expressive.type.bodyMedium.size
                                   }
                               }

                               Column {
                                   spacing: 2

                                   Text {
                                       text: "定位来源"
                                       color: Expressive.withAlpha(Expressive.contentTertiaryContainer, 0.72)
                                       font.family: Expressive.fontFamily
                                       font.pixelSize: Expressive.type.caption.size
                                   }

                                   Text {
                                       text: Weather.source.length > 0 ? Weather.source : "—"
                                       color: Expressive.contentTertiaryContainer
                                       font.family: Expressive.fontFamily
                                       font.pixelSize: Expressive.type.bodyMedium.size
                                   }
                               }
                           }

                           Text {
                               visible: Weather.notice.length > 0 && Weather.hasData
                               y: 184
                               width: parent.width
                               text: Weather.notice
                               wrapMode: Text.Wrap
                               elide: Text.ElideRight
                               maximumLineCount: 2
                               color: Expressive.withAlpha(Expressive.contentTertiaryContainer, 0.78)
                               font.family: Expressive.fontFamily
                               font.pixelSize: Expressive.type.labelMedium.size
                           }
                       }

                   }
