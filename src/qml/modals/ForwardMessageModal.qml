pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Templates as T
import QtQuick.Layouts
import Zalos

Item {
    id: root
    visible: ZaloClient.ui.showForwardModal
    anchors.fill: parent
    z: 220

    property string filterText: ""
    readonly property string mode: ZaloClient.ui.forwardMode
    property var sentIds: ({})

    Timer {
        id: filterTimer
        interval: 150
        onTriggered: root.filterText = filterInput.text.trim().toLowerCase()
    }

    function closeModal(): void {
        ZaloClient.ui.closeForwardModal()
        filterInput.text = ""
    }


    property var pendingIds: ({})

    Connections {
        target: ZaloClient
        function onForwardResult(threadId: string, ok: bool): void {
            const pending = Object.assign({}, root.pendingIds);
            delete pending[threadId];
            root.pendingIds = pending;
            if (!ok) return;
            const next = Object.assign({}, root.sentIds);
            next[threadId] = true;
            root.sentIds = next;
        }
    }

    function sendTo(id: string, name: string): void {
        if (id.length === 0 || root.sentIds[id] || root.pendingIds[id]) return;
        if (root.mode === "card") {
            ZaloClient.sendContactCard(id, ZaloClient.ui.forwardCardUid, "");
        } else if (root.mode === "pickContact") {
            ZaloClient.sendContactCard(ZaloClient.currentConversationId, id, name);
        } else {
            const pending = Object.assign({}, root.pendingIds);
            pending[id] = true;
            root.pendingIds = pending;
            if (root.mode === "messages") ZaloClient.forwardMessagesTo(id);
            else ZaloClient.forwardMessage(id, ZaloClient.ui.forwardSourceMsgId);
            return;
        }
        const next = Object.assign({}, root.sentIds);
        next[id] = true;
        root.sentIds = next;
        if (root.mode === "pickContact") root.closeModal();
    }

    Component.onCompleted: visibleChanged()
    onVisibleChanged: {
        if (visible) {
            filterTimer.stop()
            filterInput.text = ""
            root.filterText = ""
            root.sentIds = ({})
            filterInput.forceActiveFocus()
        } else {
            filterTimer.stop()
        }
    }

    ZModalScrim {
        shown: root.visible
        fadeDuration: 150
        onDismissed: root.closeModal()
    }

    Rectangle {
        id: card
        anchors.centerIn: parent
        width: Math.min(root.width - Theme.dp(32), Theme.dp(480))
        height: Math.min(root.height - Theme.dp(40), Theme.dp(560))
        scale: root.visible ? 1.0 : 0.94
        opacity: root.visible ? 1.0 : 0.0
        Behavior on scale { NumberAnimation { duration: 180; easing.type: Easing.OutBack } }
        Behavior on opacity { NumberAnimation { duration: 150 } }
        radius: Theme.dp(12)
        color: ThemeManager.surfaceColor
        border.color: ThemeManager.borderColor
        border.width: 1

        MouseArea { anchors.fill: parent }

        ColumnLayout {
            anchors.fill: parent
            anchors.margins: 20
            spacing: 12

            RowLayout {
                Layout.fillWidth: true
                spacing: 8

                Text {
                    textFormat: Text.PlainText
                    Layout.fillWidth: true
                    text: root.mode === "card" ? I18n.t("Chia sẻ danh thiếp", "Share contact card")
                          : root.mode === "pickContact" ? I18n.t("Gửi danh thiếp", "Send a contact card")
                          : I18n.t("Chuyển tiếp tin nhắn", "Forward message")
                    font.family: Theme.fontFamily
                    font.pixelSize: Theme.fontTitle
                    font.weight: Font.DemiBold
                    color: ThemeManager.textColor
                    elide: Text.ElideRight
                }

                ZIconButton {
                    width: Theme.dp(28)
                    height: Theme.dp(28)
                    iconName: "close"
                    iconSize: 16
                    iconColor: ThemeManager.secondaryTextColor
                    tooltip: I18n.t("Đóng", "Close")
                    onClicked: root.closeModal()
                }
            }

            Rectangle {
                Layout.fillWidth: true
                height: Math.min(68, previewCol.implicitHeight + 16)
                radius: 6
                color: ThemeManager.cardBackgroundColor
                border.color: ThemeManager.borderColor
                border.width: 1

                Rectangle {
                    anchors.left: parent.left
                    anchors.top: parent.top
                    anchors.bottom: parent.bottom
                    width: 3
                    radius: 1.5
                    color: ThemeManager.accentColor
                }

                ColumnLayout {
                    id: previewCol
                    anchors.fill: parent
                    anchors.leftMargin: 12
                    anchors.rightMargin: 12
                    anchors.topMargin: 8
                    anchors.bottomMargin: 8
                    spacing: 2

                    Text {
                        textFormat: Text.PlainText
                        text: root.mode === "message" || root.mode === "messages" ? I18n.t("Nội dung tin nhắn:", "Message content:")
                                                      : I18n.t("Danh thiếp:", "Contact card:")
                        font.family: Theme.fontFamily
                        font.pixelSize: Theme.fontCaption
                        color: ThemeManager.secondaryTextColor
                    }

                    Text {
                        Layout.fillWidth: true
                        text: ZaloClient.ui.forwardSourcePreview.length > 0
                              ? ZaloClient.ui.forwardSourcePreview
                              : I18n.t("[Tin nhắn / Tệp đính kèm]", "[Message / Attachment]")
                        textFormat: Text.PlainText
                        font.family: Theme.fontFamily
                        font.pixelSize: Theme.fontBody
                        color: ThemeManager.textColor
                        elide: Text.ElideRight
                        maximumLineCount: 2
                        wrapMode: Text.Wrap
                    }
                }
            }

            Rectangle {
                Layout.fillWidth: true
                Layout.preferredHeight: Theme.dp(36)
                radius: Theme.dp(6)
                color: ThemeManager.inputFillColor
                border.color: filterInput.activeFocus ? ThemeManager.accentColor : ThemeManager.borderColor
                border.width: 1

                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: Theme.dp(10)
                    anchors.rightMargin: Theme.dp(10)
                    spacing: Theme.dp(8)

                    ZIcon {
                        name: "search"
                        size: 16
                        color: ThemeManager.secondaryTextColor
                    }

                    TextInput {
                        id: filterInput
                        ZEditMenu {
                            id: filterInputEditMenu
                            target: filterInput
                        }
                        TapHandler {
                            acceptedButtons: Qt.RightButton

                            enabled: !mainWindow.isMobile
                            onTapped: (point) => filterInputEditMenu.openAt(point.position)
                        }
                        Layout.fillWidth: true
                        font.family: Theme.fontFamily
                        font.pixelSize: Theme.fontBody
                        color: ThemeManager.textColor
                        selectionColor: ThemeManager.accentColor
                        selectByMouse: true
                        clip: true
                        onTextChanged: {
                            if (text.trim().length === 0) {
                                filterTimer.stop()
                                root.filterText = ""
                            } else {
                                filterTimer.restart()
                            }
                        }

                        Text {
                            textFormat: Text.PlainText
                            anchors.fill: parent
                            text: root.mode === "pickContact" ? I18n.t("Tìm bạn bè...", "Search friends...")
                                                              : I18n.t("Tìm kiếm hội thoại hoặc liên hệ...", "Search conversations or contacts...")
                            font.family: Theme.fontFamily
                            font.pixelSize: Theme.fontBody
                            color: ThemeManager.secondaryTextColor
                            visible: !filterInput.text && !filterInput.activeFocus
                        }
                    }

                    ZIconButton {
                        visible: filterInput.text.length > 0
                        width: Theme.dp(18)
                        height: Theme.dp(18)
                        iconName: "close"
                        iconSize: 12
                        iconColor: ThemeManager.secondaryTextColor
                        tooltip: I18n.t("Xóa nội dung tìm kiếm", "Clear search")
                        onClicked: filterInput.text = ""
                    }
                }
            }

            Text {
                textFormat: Text.PlainText
                text: root.mode === "pickContact" ? I18n.t("Bạn bè", "Friends") : I18n.t("Gần đây", "Recent")
                font.family: Theme.fontFamily
                font.pixelSize: Theme.fontSmall
                font.weight: Font.DemiBold
                color: ThemeManager.secondaryTextColor
                Layout.topMargin: 4
            }

            component TargetRow: Rectangle {
                id: rowItem
                property string rowId: ""
                property string rowName: ""
                property string rowAvatar: ""
                property string rowSub: ""
                property bool rowIsGroup: false
                property var rowMembers: []
                property int rowMemberCount: 0
                property bool rowHidden: false
                readonly property bool sent: root.sentIds[rowItem.rowId] === true
                readonly property bool pending: root.pendingIds[rowItem.rowId] === true
                radius: 8
                color: rowHover.containsMouse ? ThemeManager.hoverColor : ThemeManager.hoverClearColor
                visible: !rowItem.rowHidden
                height: visible ? 52 : 0

                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 8
                    anchors.rightMargin: 8
                    spacing: 10
                    ZAvatar {
                        size: 38
                        avatarUrl: rowItem.rowAvatar
                        name: rowItem.rowName
                        isGroup: rowItem.rowIsGroup
                        memberCount: rowItem.rowMemberCount
                        memberAvatars: rowItem.rowMembers
                    }
                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 2
                        Text {
                            Layout.fillWidth: true
                            text: rowItem.rowName
                            textFormat: Text.PlainText
                            font.family: Theme.fontFamily
                            font.pixelSize: Theme.fontBody
                            font.weight: Font.DemiBold
                            color: ThemeManager.textColor
                            elide: Text.ElideRight
                        }
                        Text {
                            visible: rowItem.rowSub.length > 0
                            Layout.fillWidth: true
                            text: rowItem.rowSub.replace(/[\r\n\u2028\u2029]+/g, " ")
                            textFormat: Text.PlainText
                            font.family: Theme.fontFamily
                            font.pixelSize: Theme.fontCaption
                            color: ThemeManager.secondaryTextColor
                            elide: Text.ElideRight
                            wrapMode: Text.NoWrap
                            maximumLineCount: 1
                        }
                    }
                    ZButton {
                        variant: rowItem.sent ? "secondary" : "primary"
                        enabled: !rowItem.sent && !rowItem.pending
                        text: rowItem.sent ? I18n.t("Đã gửi", "Sent")
                              : rowItem.pending ? I18n.t("Đang gửi", "Sending") : I18n.t("Gửi", "Send")
                        onClicked: root.sendTo(rowItem.rowId, rowItem.rowName)
                    }
                }
                MouseArea {
                    id: rowHover
                    anchors.fill: parent
                    z: -1
                    hoverEnabled: true
                }
            }

            Item {
                Layout.fillWidth: true
                Layout.fillHeight: true

                ListView {
                    id: targetList
                    visible: root.mode !== "pickContact"
                    anchors.fill: parent
                    clip: true
                    model: (root.visible && root.mode !== "pickContact") ? ZaloClient.conversationsForForward(root.filterText) : null
                    spacing: 4
                    T.ScrollBar.vertical: ZScrollBar { active: true; width: 6 }
                    delegate: TargetRow {
                        required property var modelData
                        width: targetList.width
                        rowId: modelData.id || ""
                        rowName: modelData.name || (modelData.isGroup ? I18n.t("Nhóm", "Group") : I18n.t("Người dùng Zalo", "Zalo user"))
                        rowAvatar: modelData.avatarUrl || ""
                        rowIsGroup: !!modelData.isGroup
                        rowMemberCount: modelData.memberCount || 0
                        rowMembers: modelData.memberAvatars || []
                        rowSub: modelData.lastMessage || (modelData.isGroup ? I18n.t("Nhóm", "Group") : I18n.t("Cá nhân", "Direct"))
                    }
                }

                ZEmptyState {
                    anchors.centerIn: parent
                    visible: root.mode !== "pickContact" && targetList.count === 0
                    width: parent.width - 32
                    iconName: "search"
                    title: I18n.t("Không tìm thấy hội thoại phù hợp", "No matching conversations")
                }

                ListView {
                    id: friendList
                    visible: root.mode === "pickContact"
                    anchors.fill: parent
                    clip: true
                    model: (root.visible && root.mode === "pickContact") ? ZaloClient.friendsForCard(root.filterText) : 0
                    spacing: 4
                    T.ScrollBar.vertical: ZScrollBar { active: true; width: 6 }
                    delegate: TargetRow {
                        required property var modelData
                        width: friendList.width
                        rowId: modelData.id
                        rowName: modelData.name
                        rowAvatar: modelData.avatar || ""
                    }
                }

                ZEmptyState {
                    anchors.centerIn: parent
                    visible: root.mode === "pickContact" && friendList.count === 0
                    width: parent.width - 32
                    iconName: "user_add"
                    title: root.filterText.length > 0 ? I18n.t("Không tìm thấy bạn bè phù hợp", "No matching friends")
                                                      : I18n.t("Chưa có bạn bè nào", "No friends yet")
                }
            }

            RowLayout {
                Layout.fillWidth: true
                Layout.topMargin: 8

                Item { Layout.fillWidth: true }

                Rectangle {
                    width: 80
                    height: 32
                    radius: 6
                    color: closeBtnHover.containsMouse ? ThemeManager.hoverColor : ThemeManager.hoverClearColor
                    border.color: ThemeManager.borderColor
                    border.width: 1

                    Text {
                        anchors.centerIn: parent
                        text: I18n.t("Đóng", "Close")
                        font.family: Theme.fontFamily
                        font.pixelSize: Theme.fontBody
                        color: ThemeManager.textColor
                    }

                    MouseArea {
                        id: closeBtnHover
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: root.closeModal()
                    }
                }
            }
        }
    }
}
