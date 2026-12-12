pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Templates as T
import QtQuick.Layouts
import QtQuick.Window
import Zalos

Rectangle {
    id: root
    color: ThemeManager.backgroundColor

    readonly property string activeCategory: ZaloClient.contactModel.activeCategory
    readonly property bool compact: width < 620
    property string invitesTab: "received"
    readonly property bool showingSentRequests: root.activeCategory === "invites" && root.invitesTab === "sent"
    function listTitle(): string {
        if (root.activeCategory === "groups") return I18n.t("Nhóm", "Groups");
        if (root.activeCategory !== "invites") return I18n.t("Bạn bè", "Friends");
        if (root.invitesTab === "sent") return I18n.t("Đã gửi", "Sent");
        if (root.invitesTab === "group_invites") return I18n.t("Lời mời nhóm", "Group invites");
        if (root.invitesTab === "recommended") return I18n.t("Gợi ý kết bạn", "Recommended");
        return I18n.t("Lời mời đã nhận", "Received");
    }
    function subTabCount(k: string): int {
        if (k === "received") return ZaloClient.contactModel.inviteCount;
        if (k === "sent") return ZaloClient.sentFriendRequests.length;
        if (k === "group_invites") return ZaloClient.groupInvites.length;
        if (k === "recommended") return ZaloClient.friendRecommendations.length;
        return 0;
    }
    function listCount(): int {
        if (root.activeCategory === "invites") {
            if (root.invitesTab === "sent") return ZaloClient.sentFriendRequests.length;
            if (root.invitesTab === "group_invites") return ZaloClient.groupInvites.length;
            if (root.invitesTab === "recommended") return ZaloClient.friendRecommendations.length;
        }
        return ZaloClient.contactModel.count;
    }

    function hoverColor(): color {
        return (ThemeManager.hoverColor);
    }

    Connections {
        target: ZaloClient
        function onFriendRequestsOpened(): void {
            root.invitesTab = "received";
            ZaloClient.markFriendRequestsSeen();
        }
    }

    Component.onCompleted: {
        if (root.visible && root.activeCategory === "invites" && root.invitesTab === "received") {
            ZaloClient.markFriendRequestsSeen();
        }
    }

    onVisibleChanged: {
        if (root.visible && root.activeCategory === "invites" && root.invitesTab === "received") {
            ZaloClient.markFriendRequestsSeen();
        }
    }

    component CategoryItem: Rectangle {
        id: cat
        objectName: "contactCategory_" + cat.key
        property string key: ""
        property string icon: ""
        property string label: ""
        property int count: 0
        property bool highlightBadge: false
        readonly property bool selected: root.activeCategory === key

        Layout.fillWidth: true
        implicitHeight: Math.max(Theme.dp(48), categoryRow.implicitHeight + Theme.dp(12))
        radius: Theme.dp(8)
        color: "transparent"

        Rectangle {
            anchors.fill: parent
            radius: cat.radius
            color: root.hoverColor()
            opacity: catMouse.containsMouse && !cat.selected ? 1 : 0
            visible: opacity > 0
            Behavior on opacity { NumberAnimation { duration: 140 } }
        }
        Rectangle {
            anchors.fill: parent
            radius: cat.radius
            color: ThemeManager.selectedColor
            opacity: cat.selected ? 1 : 0
            visible: opacity > 0
            Behavior on opacity { NumberAnimation { duration: 140 } }
        }

        RowLayout {
            id: categoryRow
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.verticalCenter: parent.verticalCenter
            anchors.leftMargin: Theme.dp(12)
            anchors.rightMargin: Theme.dp(12)
            spacing: Theme.dp(12)

            ZIcon {
                name: cat.icon
                size: 20
                color: cat.selected ? Theme.zaloBlue : ThemeManager.secondaryTextColor
            }
            Text {
                textFormat: Text.PlainText
                Layout.fillWidth: true
                text: cat.label
                wrapMode: Text.WordWrap
                font.family: Theme.fontFamily
                font.pixelSize: Theme.fontBodyLarge
                font.weight: cat.selected ? Font.DemiBold : Font.Normal
                color: cat.selected ? Theme.zaloBlue : ThemeManager.textColor
            }
            Text {
                objectName: "catCountText_" + cat.key
                textFormat: Text.PlainText
                text: cat.count
                visible: cat.count > 0 && !cat.highlightBadge
                font.family: Theme.fontFamily
                font.pixelSize: Theme.fontSmall
                color: ThemeManager.secondaryTextColor
            }
            Rectangle {
                objectName: "catBadge_" + cat.key
                visible: cat.count > 0 && cat.highlightBadge
                height: Theme.dp(20)
                width: Math.max(Theme.dp(20), inviteCatBadgeText.implicitWidth + Theme.dp(10))
                radius: height / 2
                color: Theme.badgeRed
                Text {
                    id: inviteCatBadgeText
                    textFormat: Text.PlainText
                    anchors.centerIn: parent
                    text: cat.count > 99 ? "99+" : cat.count
                    font.family: Theme.fontFamily
                    font.pixelSize: Theme.fontSmall
                    font.weight: Font.Bold
                    color: Theme.textOnColor
                }
            }
        }

        MouseArea {
            id: catMouse
            anchors.fill: parent
            hoverEnabled: true
            cursorShape: Qt.PointingHandCursor
            onClicked: {
                ZaloClient.contactModel.setCategoryFilter(cat.key);
                if (cat.key === "invites") {
                    ZaloClient.markFriendRequestsSeen();
                    ZaloClient.refreshFriendRequests();
                }
            }
        }
    }

    RowLayout {
        anchors.fill: parent
        spacing: 0

        Rectangle {
            visible: !root.compact
            Layout.preferredWidth: Theme.sidebarWidth
            Layout.minimumWidth: 260
            Layout.maximumWidth: 360
            Layout.fillHeight: true
            color: ThemeManager.surfaceColor

            Rectangle {
                anchors.right: parent.right
                width: 1
                height: parent.height
                color: ThemeManager.borderColor
            }

            ColumnLayout {
                anchors.fill: parent
                anchors.rightMargin: 1
                spacing: 0

                RowLayout {
                    Layout.fillWidth: true
                    Layout.preferredHeight: Theme.dp(60)
                    Layout.leftMargin: Theme.dp(12)
                    Layout.rightMargin: Theme.dp(12)
                    spacing: Theme.dp(8)

                    Rectangle {
                        Layout.fillWidth: true
                        Layout.preferredHeight: Theme.dp(36)
                        radius: Theme.dp(8)
                        color: (ThemeManager.hoverColor)

                        RowLayout {
                            anchors.fill: parent
                            anchors.leftMargin: Theme.dp(10)
                            anchors.rightMargin: Theme.dp(10)
                            spacing: Theme.dp(6)

                            ZIcon { name: "search"; size: 14; color: ThemeManager.secondaryTextColor }

                            Timer {
                                id: contactSearchDebounce
                                interval: 150
                                property string targetText: ""
                                onTriggered: ZaloClient.contactModel.setSearchFilter(contactSearchDebounce.targetText)
                            }

                            ZTextField {
                                id: contactSearch
                                Layout.fillWidth: true
                                background: null
                                padding: 0
                                font.family: Theme.fontFamily
                                font.pixelSize: Theme.fontBody
                                color: ThemeManager.textColor
                                placeholderText: I18n.t("Tìm kiếm", "Search")
                                placeholderTextColor: ThemeManager.secondaryTextColor
                                onTextChanged: {
                                    contactSearchDebounce.targetText = text;
                                    if (text.length === 0) {
                                        contactSearchDebounce.stop()
                                        ZaloClient.contactModel.setSearchFilter("")
                                    } else {
                                        contactSearchDebounce.restart()
                                    }
                                }
                            }
                        }
                    }

                    Rectangle {
                        Layout.preferredWidth: Theme.dp(32)
                        Layout.preferredHeight: Theme.dp(32)
                        radius: width / 2
                        color: addMouse.containsMouse ? root.hoverColor() : ThemeManager.hoverClearColor
                        ZIcon { anchors.centerIn: parent; name: "user_add"; size: 18; color: ThemeManager.textColor }
                        MouseArea {
                            id: addMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onClicked: ZaloClient.ui.openAddFriend()
                        }
                        ZTip {
                            shown: addMouse.containsMouse
                            openDelay: 400
                            text: I18n.t("Thêm bạn", "Add friend")
                        }
                    }
                }

                ColumnLayout {
                    Layout.fillWidth: true
                    Layout.leftMargin: 8
                    Layout.rightMargin: 8
                    spacing: 2

                    CategoryItem {
                        key: "friends"
                        icon: "user"
                        label: I18n.t("Danh sách bạn bè", "Friends list")
                        count: ZaloClient.contactModel.friendCount
                    }
                    CategoryItem {
                        key: "groups"
                        icon: "group"
                        label: I18n.t("Danh sách nhóm và cộng đồng", "Joined groups and communities")
                        count: ZaloClient.contactModel.groupCount
                    }
                    CategoryItem {
                        key: "invites"
                        icon: "user_check"
                        label: I18n.t("Lời mời kết bạn", "Friend requests")
                        count: ZaloClient.contactModel.inviteCount
                        highlightBadge: ZaloClient.unreadFriendRequestCount > 0
                    }
                }

                Item { Layout.fillHeight: true }
            }
        }

        Rectangle {
            Layout.fillWidth: true
            Layout.fillHeight: true
            color: ThemeManager.chatBackgroundColor

            ColumnLayout {
                anchors.fill: parent
                spacing: 0

                Rectangle {
                    Layout.fillWidth: true
                    implicitHeight: Math.max(Theme.dp(64), headerRow.implicitHeight + Theme.dp(12))
                    color: ThemeManager.surfaceColor

                    Rectangle {
                        anchors.bottom: parent.bottom
                        width: parent.width
                        height: 1
                        color: ThemeManager.borderColor
                    }

                    RowLayout {
                        id: headerRow
                        anchors.left: parent.left
                        anchors.right: parent.right
                        anchors.verticalCenter: parent.verticalCenter
                        anchors.leftMargin: 20
                        anchors.rightMargin: 12
                        spacing: 10

                        ZIcon {
                            name: root.activeCategory === "groups" ? "group"
                                  : root.activeCategory === "invites" ? "user_check" : "user"
                            size: 22
                            color: ThemeManager.textColor
                        }
                        Text {
                            textFormat: Text.PlainText
                            Layout.fillWidth: true
                            text: root.activeCategory === "groups" ? I18n.t("Danh sách nhóm và cộng đồng", "Joined groups and communities")
                                  : root.activeCategory === "invites" ? I18n.t("Lời mời kết bạn", "Friend requests")
                                  : I18n.t("Danh sách bạn bè", "Friends list")
                            wrapMode: Text.WordWrap
                            Layout.minimumWidth: Theme.dp(72)
                            font.family: Theme.fontFamily
                            font.pixelSize: Theme.fontTitle
                            font.weight: Font.DemiBold
                            color: ThemeManager.textColor
                        }

                        Flow {
                            visible: root.compact
                            Layout.fillWidth: true
                            spacing: Theme.dp(4)
                            ListModel {
                                id: categoryChipModel
                                ListElement { key: "friends"; vi: "Bạn bè"; en: "Friends" }
                                ListElement { key: "groups"; vi: "Nhóm"; en: "Groups" }
                                ListElement { key: "invites"; vi: "Lời mời"; en: "Requests" }
                            }
                            Repeater {
                                model: categoryChipModel
                                Rectangle {
                                    id: chipItem
                                    objectName: "contactCategoryChip_" + chipItem.key
                                    required property string key
                                    required property string vi
                                    required property string en
                                    readonly property bool selected: root.activeCategory === chipItem.key
                                    readonly property bool showBadge: chipItem.key === "invites" && ZaloClient.unreadFriendRequestCount > 0
                                    width: chipRow.implicitWidth + Theme.dp(20)
                                    height: Math.max(Theme.dp(28), chipRow.implicitHeight + Theme.dp(10))
                                    radius: height / 2
                                    color: selected ? Theme.zaloBlue : root.hoverColor()
                                    Row {
                                        id: chipRow
                                        anchors.centerIn: parent
                                        spacing: Theme.dp(6)
                                        Text {
                                            id: chipText
                                            textFormat: Text.PlainText
                                            anchors.verticalCenter: parent.verticalCenter
                                            text: chipItem.key === "invites" && !chipItem.showBadge && ZaloClient.contactModel.inviteCount > 0
                                                  ? I18n.t(chipItem.vi, chipItem.en) + " (" + ZaloClient.contactModel.inviteCount + ")"
                                                  : I18n.t(chipItem.vi, chipItem.en)
                                            font.family: Theme.fontFamily
                                            font.pixelSize: Theme.fontSmall
                                            color: chipItem.selected ? "#FFFFFF" : ThemeManager.textColor
                                        }
                                        Rectangle {
                                            visible: chipItem.showBadge
                                            anchors.verticalCenter: parent.verticalCenter
                                            height: Theme.dp(18)
                                            width: Math.max(Theme.dp(18), chipBadgeText.implicitWidth + Theme.dp(8))
                                            radius: height / 2
                                            color: Theme.badgeRed
                                            Text {
                                                id: chipBadgeText
                                                textFormat: Text.PlainText
                                                anchors.centerIn: parent
                                                text: ZaloClient.contactModel.inviteCount > 99 ? "99+" : ZaloClient.contactModel.inviteCount
                                                font.family: Theme.fontFamily
                                                font.pixelSize: Theme.fontCaption
                                                font.weight: Font.Bold
                                                color: Theme.textOnColor
                                            }
                                        }
                                    }
                                    MouseArea {
                                        anchors.fill: parent
                                        cursorShape: Qt.PointingHandCursor
                                        onClicked: {
                                            ZaloClient.contactModel.setCategoryFilter(chipItem.key);
                                            if (chipItem.key === "invites") {
                                                ZaloClient.markFriendRequestsSeen();
                                                ZaloClient.refreshFriendRequests();
                                            }
                                        }
                                    }
                                }
                            }
                        }
                    }
                }

                RowLayout {
                    Layout.fillWidth: true
                    Layout.preferredHeight: Math.max(Theme.dp(44), subTabsRow.implicitHeight + Theme.dp(12))
                    Layout.leftMargin: Theme.dp(20)
                    Layout.rightMargin: Theme.dp(20)
                    spacing: Theme.dp(12)

                    Text {
                        textFormat: Text.PlainText
                        visible: root.activeCategory !== "invites"
                        text: root.listTitle() + " (" + root.listCount() + ")"
                        Layout.maximumWidth: Theme.dp(140)
                        wrapMode: Text.WordWrap
                        font.family: Theme.fontFamily
                        font.pixelSize: Theme.fontBody
                        font.weight: Font.DemiBold
                        color: ThemeManager.textColor
                    }

                    Flickable {
                        id: subTabsFlick
                        objectName: "inviteSubTabsBar"
                        visible: root.activeCategory === "invites"
                        Layout.fillWidth: true
                        Layout.preferredHeight: subTabsRow.implicitHeight + Theme.dp(4)
                        clip: true
                        contentWidth: subTabsRow.implicitWidth
                        contentHeight: subTabsRow.implicitHeight
                        flickableDirection: Flickable.HorizontalFlick
                        boundsBehavior: Flickable.StopAtBounds
                        interactive: contentWidth > width

                        Row {
                            id: subTabsRow
                            height: implicitHeight
                            anchors.verticalCenter: parent.verticalCenter
                            spacing: Theme.dp(6)
                            Repeater {
                                model: ListModel {
                                    ListElement { k: "received"; vi: "Đã nhận"; en: "Received" }
                                    ListElement { k: "sent"; vi: "Đã gửi"; en: "Sent" }
                                    ListElement { k: "group_invites"; vi: "Lời mời nhóm"; en: "Group invites" }
                                    ListElement { k: "recommended"; vi: "Gợi ý kết bạn"; en: "Recommended" }
                                }
                                Rectangle {
                                    id: subTabChip
                                    objectName: "inviteSubTab_" + subTabChip.k
                                    required property string k
                                    required property string vi
                                    required property string en
                                    readonly property bool on: root.invitesTab === subTabChip.k
                                    height: Math.max(Theme.dp(28), subTabText.implicitHeight + Theme.dp(10))
                                    width: subTabText.implicitWidth + Theme.dp(20)
                                    radius: height / 2
                                    color: subTabChip.on ? Theme.zaloBlueLight : ThemeManager.hoverColor
                                    Text {
                                        id: subTabText
                                        textFormat: Text.PlainText
                                        anchors.centerIn: parent
                                        text: I18n.t(subTabChip.vi, subTabChip.en) + " (" + root.subTabCount(subTabChip.k) + ")"
                                        font.family: Theme.fontFamily
                                        font.pixelSize: Theme.fontSmall
                                        font.weight: subTabChip.on ? Font.DemiBold : Font.Normal
                                        color: subTabChip.on ? Theme.zaloBlueTonalText : ThemeManager.textColor
                                    }
                                    MouseArea {
                                        anchors.fill: parent
                                        cursorShape: Qt.PointingHandCursor
                                        onClicked: {
                                            root.invitesTab = subTabChip.k;
                                            if (subTabChip.k === "received") {
                                                ZaloClient.markFriendRequestsSeen();
                                                ZaloClient.refreshFriendRequests();
                                            } else if (subTabChip.k === "sent") ZaloClient.refreshSentFriendRequests();
                                            else if (subTabChip.k === "group_invites") ZaloClient.refreshGroupInvites();
                                            else if (subTabChip.k === "recommended") ZaloClient.refreshFriendRecommendations();
                                        }
                                    }
                                }
                            }
                        }
                    }

                    Item {
                        visible: root.activeCategory !== "invites" && !root.compact
                        Layout.fillWidth: true
                    }
                    ZTextField {
                        visible: root.compact
                        Layout.preferredWidth: Math.min(Theme.dp(200), root.width * 0.45)
                        Layout.preferredHeight: Theme.dp(32)
                        placeholderText: I18n.t("Tìm kiếm", "Search")
                        font.pixelSize: Theme.fontSmall
                        leftPadding: Theme.dp(8)
                        rightPadding: Theme.dp(8)
                        onTextChanged: {
                            contactSearchDebounce.targetText = text;
                            if (text.length === 0) {
                                contactSearchDebounce.stop();
                                ZaloClient.contactModel.setSearchFilter("");
                            } else {
                                contactSearchDebounce.restart();
                            }
                        }
                    }
                }

                Rectangle {
                    id: pendingInvitesBanner
                    objectName: "pendingInvitesBanner"
                    visible: root.activeCategory === "friends" && ZaloClient.unreadFriendRequestCount > 0
                    Layout.fillWidth: true
                    Layout.leftMargin: Theme.dp(20)
                    Layout.rightMargin: Theme.dp(20)
                    Layout.bottomMargin: Theme.dp(8)
                    implicitHeight: Math.max(Theme.dp(44), pendingBannerRow.implicitHeight + Theme.dp(14))
                    radius: Theme.radiusMedium
                    color: Theme.zaloBlueLight

                    RowLayout {
                        id: pendingBannerRow
                        anchors.left: parent.left
                        anchors.right: parent.right
                        anchors.verticalCenter: parent.verticalCenter
                        anchors.leftMargin: Theme.dp(14)
                        anchors.rightMargin: Theme.dp(10)
                        spacing: Theme.dp(10)

                        ZIcon {
                            name: "user_check"
                            size: 18
                            color: Theme.zaloBlueTonalText
                        }
                        Text {
                            textFormat: Text.PlainText
                            Layout.fillWidth: true
                            text: I18n.t("Bạn có %1 lời mời kết bạn đang chờ", "You have %1 pending friend request(s)").arg(ZaloClient.contactModel.inviteCount)
                            wrapMode: Text.WordWrap
                            font.family: Theme.fontFamily
                            font.pixelSize: Theme.fontBody
                            font.weight: Font.Medium
                            color: Theme.zaloBlueTonalText
                        }
                        ZButton {
                            variant: "tonal"
                            text: I18n.t("Xem lời mời", "View requests")
                            onClicked: {
                                root.invitesTab = "received";
                                ZaloClient.markFriendRequestsSeen();
                                ZaloClient.contactModel.setCategoryFilter("invites");
                                ZaloClient.refreshFriendRequests();
                            }
                        }
                    }

                    MouseArea {
                        anchors.fill: parent
                        z: -1
                        cursorShape: Qt.PointingHandCursor
                        onClicked: {
                            root.invitesTab = "received";
                            ZaloClient.markFriendRequestsSeen();
                            ZaloClient.contactModel.setCategoryFilter("invites");
                            ZaloClient.refreshFriendRequests();
                        }
                    }
                }

                Item {
                    Layout.fillWidth: true
                    Layout.fillHeight: true

                    ListView {
                        id: sentList
                        visible: root.showingSentRequests
                        anchors.fill: parent
                        anchors.leftMargin: 12
                        anchors.rightMargin: 12
                        clip: true
                        spacing: 4
                        model: ZaloClient.social.sentRequests
                        boundsBehavior: Flickable.StopAtBounds
                        T.ScrollBar.vertical: ZScrollBar {}
                        delegate: Rectangle {
                            id: sentRow
                            required property SocialUserView modelData
                            width: sentList.width
                            height: Theme.dp(60)
                            radius: Theme.dp(8)
                            color: sentRowMouse.containsMouse ? ThemeManager.hoverColor : ThemeManager.hoverClearColor
                            MouseArea {
                                id: sentRowMouse
                                anchors.fill: parent
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                onClicked: {
                                    if (sentRow.modelData.uid.length > 0)
                                        ZaloClient.viewProfile(sentRow.modelData.uid);
                                }
                            }
                            RowLayout {
                                anchors.fill: parent
                                anchors.leftMargin: Theme.dp(10)
                                anchors.rightMargin: Theme.dp(10)
                                spacing: Theme.dp(10)
                                ZAvatar {
                                    size: 40
                                    avatarUrl: sentRow.modelData.avatar
                                    name: sentRow.modelData.name
                                    showStatusDot: false
                                }
                                ColumnLayout {
                                    Layout.fillWidth: true
                                    spacing: 2
                                    Text {
                                        Layout.fillWidth: true
                                        text: sentRow.modelData.name
                                        textFormat: Text.PlainText
                                        elide: Text.ElideRight
                                        font.family: Theme.fontFamily
                                        font.pixelSize: Theme.fontBody
                                        font.weight: Font.DemiBold
                                        color: ThemeManager.textColor
                                    }
                                    Text {
                                        Layout.fillWidth: true
                                        visible: sentRow.modelData.message.length > 0
                                        id: sentMsgText
                                        text: ZaloClient.linkifyText(sentRow.modelData.message)
                                        textFormat: Text.StyledText
                                        linkColor: Theme.linkColor
                                        onLinkActivated: function(link) { ZaloClient.openLink(link); }
                                        HoverHandler { cursorShape: sentMsgText.hoveredLink.length > 0 ? Qt.PointingHandCursor : Qt.ArrowCursor }
                                        elide: Text.ElideRight
                                        font.family: Theme.fontFamily
                                        font.pixelSize: Theme.fontSmall
                                        color: ThemeManager.secondaryTextColor
                                    }
                                }
                                Rectangle {
                                    Layout.preferredWidth: cancelReqText.implicitWidth + 20
                                    Layout.preferredHeight: 30
                                    radius: 6
                                    color: "transparent"
                                    border.color: ThemeManager.borderColor
                                    border.width: 1
                                    Text {
                                        id: cancelReqText
                                        anchors.centerIn: parent
                                        text: I18n.t("Thu hồi", "Cancel")
                                        font.family: Theme.fontFamily
                                        font.pixelSize: Theme.fontSmall
                                        color: Theme.badgeRed
                                    }
                                    MouseArea {
                                        anchors.fill: parent
                                        cursorShape: Qt.PointingHandCursor
                                        onClicked: ZaloClient.cancelSentFriendRequest(sentRow.modelData.uid)
                                    }
                                }
                            }
                        }
                    }

                    ZEmptyState {
                        id: sentRequestsEmpty
                        objectName: "sentRequestsEmptyState"
                        anchors.centerIn: parent
                        width: Math.min(sentList.width - 48, 360)
                        visible: root.showingSentRequests && sentList.count === 0
                        busy: ZaloClient.sentRequestsLoading
                        iconName: "user_add"
                        title: ZaloClient.sentRequestsLoading
                               ? I18n.t("Đang tải lời mời đã gửi…", "Loading sent requests…")
                               : I18n.t("Bạn chưa gửi lời mời kết bạn nào", "You haven't sent any friend requests")
                    }

                    ZKeyList {
                        id: contactsList
                        objectName: "contactsList"
                        visible: !root.showingSentRequests && !(root.activeCategory === "invites" && (root.invitesTab === "group_invites" || root.invitesTab === "recommended"))
                        anchors.fill: parent
                        anchors.leftMargin: 12
                        anchors.rightMargin: 12
                        clip: true
                        model: ZaloClient.contactModel
                        boundsBehavior: Flickable.StopAtBounds
                        T.ScrollBar.vertical: ZScrollBar {}
                        reuseItems: true
                        cacheBuffer: 160
                        onActivated: function(index) {
                            const id = ZaloClient.contactModel.idAtRow(index);
                            if (id !== "") ZaloClient.openConversationWithContact(id, ZaloClient.contactModel.nameAtRow(index), ZaloClient.contactModel.avatarAtRow(index));
                        }

                        section.property: "name"
                        section.criteria: ViewSection.FirstCharacter
                        section.delegate: Item {
                            id: sectionHost
                            required property string section
                            width: contactsList.width
                            height: root.activeCategory !== "invites" ? Theme.dp(32) : 0
                            clip: true

                            Text {
                                objectName: "contactSectionHeader"
                                textFormat: Text.PlainText
                                visible: root.activeCategory !== "invites"
                                width: sectionHost.width
                                height: visible ? Theme.dp(32) : 0
                                leftPadding: Theme.dp(8)
                                verticalAlignment: Text.AlignVCenter
                                text: visible ? TextUtils.upper(sectionHost.section) : ""
                                font.family: Theme.fontFamily
                                font.pixelSize: Theme.fontBody
                                font.weight: Font.DemiBold
                                color: ThemeManager.textColor
                            }
                        }

                        delegate: Rectangle {
                            id: contactRow
                            objectName: "contactListRow"
                            HoverHandler { id: contactRowHover }
                            required property string id
                            required property string name
                            required property string avatarUrl
                            required property bool isGroup
                            required property int memberCount
                            required property bool isOnline
                            required property string category
                            required property string subtitle
                            property bool reusing: false
                            ListView.onPooled: contactRow.reusing = true
                            ListView.onReused: contactRow.reusing = false

                            width: contactsList.width
                            radius: 8
                            color: (rowMouse.containsMouse || (ListView.isCurrentItem && contactsList.activeFocus)) ? root.hoverColor() : ThemeManager.hoverClearColor
                            Behavior on color { enabled: !contactRow.reusing; ColorAnimation { duration: 140 } }

                            MouseArea {
                                id: rowMouse
                                anchors.fill: parent
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                onClicked: ZaloClient.openConversationWithContact(contactRow.id, contactRow.name, contactRow.avatarUrl)
                            }
                            readonly property bool isInvite: contactRow.category === "invites"
                            height: isInvite ? Math.max(Theme.dp(76), contactRowLayout.implicitHeight + Theme.dp(16)) : Theme.dp(64)

                            RowLayout {
                                id: contactRowLayout
                                anchors.left: parent.left
                                anchors.right: parent.right
                                anchors.verticalCenter: parent.verticalCenter
                                anchors.leftMargin: Theme.dp(8)
                                anchors.rightMargin: Theme.dp(8)
                                spacing: Theme.dp(12)

                                Item {
                                    Layout.preferredWidth: Theme.dp(44)
                                    Layout.preferredHeight: Theme.dp(44)

                                    ZAvatar {
                                        anchors.fill: parent
                                        size: 44
                                        avatarUrl: contactRow.avatarUrl || ""
                                        name: contactRow.name
                                        isGroup: contactRow.isGroup
                                        memberCount: contactRow.memberCount
                                        memberAvatars: contactRow.isGroup ? ZaloClient.groupComposite(contactRow.id, contactRow.memberCount) : ZaloClient.social.noMembers
                                        isOnline: contactRow.isOnline
                                        showStatusDot: true
                                    }

                                    MouseArea {
                                        id: mouseAreaTip1
                                        anchors.fill: parent
                                        cursorShape: !contactRow.isGroup ? Qt.PointingHandCursor : Qt.ArrowCursor
                                        onClicked: {
                                            if (!contactRow.isGroup) {
                                                ZaloClient.viewProfile(contactRow.id);
                                            } else {
                                                ZaloClient.openConversationWithContact(contactRow.id, contactRow.name, contactRow.avatarUrl);
                                            }
                                        }
                                        ZTip {
                                            shown: mouseAreaTip1.containsMouse && !contactRow.isGroup
                                            text: I18n.t("Xem thông tin", "View profile")
                                        }
                                    }
                                }

                                ColumnLayout {
                                    Layout.fillWidth: true
                                    spacing: 2

                                    Text {
                                        Layout.fillWidth: true
                                        text: contactRow.name
                                        textFormat: Text.PlainText
                                        elide: Text.ElideRight
                                        font.family: Theme.fontFamily
                                        font.pixelSize: Theme.fontBodyLarge
                                        color: ThemeManager.textColor
                                    }
                                    Text {
                                        Layout.fillWidth: true
                                        visible: contactRow.isInvite && (contactRow.subtitle || "").length > 0
                                        text: contactRow.subtitle || ""
                                        textFormat: Text.PlainText
                                        elide: Text.ElideRight
                                        maximumLineCount: 2
                                        wrapMode: Text.Wrap
                                        font.family: Theme.fontFamily
                                        font.pixelSize: Theme.fontSmall
                                        color: ThemeManager.secondaryTextColor
                                    }
                                    Text {
                                        textFormat: Text.PlainText
                                        Layout.fillWidth: true
                                        visible: contactRow.isGroup && contactRow.memberCount > 0
                                        text: contactRow.memberCount + I18n.t(" thành viên", " members")
                                        font.family: Theme.fontFamily
                                        font.pixelSize: Theme.fontSmall
                                        color: ThemeManager.secondaryTextColor
                                    }
                                }

                                Row {
                                    visible: contactRow.isInvite
                                    spacing: Theme.dp(6)
                                    ZButton {
                                        variant: "secondary"
                                        text: I18n.t("Từ chối", "Decline")
                                        onClicked: ZaloClient.rejectFriendRequest(contactRow.id)
                                    }
                                    ZButton {
                                        variant: "primary"
                                        text: I18n.t("Chấp nhận", "Accept")
                                        onClicked: ZaloClient.acceptFriendRequest(contactRow.id)
                                    }
                                }

                                Loader {
                                    active: !contactRow.reusing && contactRowHover.hovered && !contactRow.isInvite
                                    visible: active
                                    sourceComponent: Row {
                                        spacing: Theme.dp(4)

                                        Rectangle {
                                            visible: contactRow.id !== ZaloClient.myCloudId && !contactRow.isGroup
                                            width: Theme.dp(32)
                                            height: Theme.dp(32)
                                            radius: width / 2
                                            color: actVoiceMouse.pressed ? ThemeManager.selectedColor :
                                                   (actVoiceMouse.containsMouse ? ThemeManager.hoverColor : ThemeManager.hoverClearColor)
                                            scale: actVoiceMouse.pressed ? 0.92 : 1.0
                                            Behavior on scale { enabled: !contactRow.reusing; NumberAnimation { duration: 100 } }

                                            ZIcon {
                                                anchors.centerIn: parent
                                                name: "phone"
                                                size: 16
                                                color: ThemeManager.textColor
                                            }

                                            MouseArea {
                                                id: actVoiceMouse
                                                anchors.fill: parent
                                                cursorShape: Qt.PointingHandCursor
                                                hoverEnabled: true
                                                onClicked: {
                                                    ZaloClient.openConversationWithContact(contactRow.id, contactRow.name, contactRow.avatarUrl);
                                                    ZaloClient.startVoiceCall();
                                                }
                                                ZTip {
                                                    shown: actVoiceMouse.containsMouse
                                                    openDelay: 350
                                                    text: I18n.t("Cuộc gọi thoại", "Voice call")
                                                }
                                            }
                                        }

                                        Rectangle {
                                            visible: contactRow.id !== ZaloClient.myCloudId
                                            width: Theme.dp(32)
                                            height: Theme.dp(32)
                                            radius: width / 2
                                            color: actVideoMouse.pressed ? ThemeManager.selectedColor :
                                                   (actVideoMouse.containsMouse ? ThemeManager.hoverColor : ThemeManager.hoverClearColor)
                                            scale: actVideoMouse.pressed ? 0.92 : 1.0
                                            Behavior on scale { enabled: !contactRow.reusing; NumberAnimation { duration: 100 } }

                                            ZIcon {
                                                anchors.centerIn: parent
                                                name: "video"
                                                size: 16
                                                color: ThemeManager.textColor
                                            }

                                            MouseArea {
                                                id: actVideoMouse
                                                anchors.fill: parent
                                                cursorShape: Qt.PointingHandCursor
                                                hoverEnabled: true
                                                onClicked: {
                                                    ZaloClient.openConversationWithContact(contactRow.id, contactRow.name, contactRow.avatarUrl);
                                                    if (contactRow.isGroup) ZaloClient.ui.openGroupCallPicker(contactRow.id);
                                                    else ZaloClient.startVideoCall();
                                                }
                                                ZTip {
                                                    shown: actVideoMouse.containsMouse
                                                    openDelay: 350
                                                    text: contactRow.isGroup
                                                              ? I18n.t("Cuộc gọi video nhóm", "Group video call")
                                                              : I18n.t("Cuộc gọi video", "Video call")
                                                }
                                            }
                                        }

                                        Rectangle {
                                            width: Theme.dp(32)
                                            height: Theme.dp(32)
                                            radius: width / 2
                                            color: actChatMouse.pressed ? ThemeManager.selectedColor :
                                                   (actChatMouse.containsMouse ? ThemeManager.hoverColor : ThemeManager.hoverClearColor)
                                            scale: actChatMouse.pressed ? 0.92 : 1.0
                                            Behavior on scale { enabled: !contactRow.reusing; NumberAnimation { duration: 100 } }

                                            ZIcon {
                                                anchors.centerIn: parent
                                                name: "chat"
                                                size: 16
                                                color: ThemeManager.textColor
                                            }

                                            MouseArea {
                                                id: actChatMouse
                                                anchors.fill: parent
                                                cursorShape: Qt.PointingHandCursor
                                                hoverEnabled: true
                                                onClicked: ZaloClient.openConversationWithContact(contactRow.id, contactRow.name, contactRow.avatarUrl)
                                                ZTip {
                                                    shown: actChatMouse.containsMouse
                                                    openDelay: 350
                                                    text: I18n.t("Nhắn tin", "Chat")
                                                }
                                            }
                                        }
                                    }
                                }
                            }
                        }
                    }

                    ListView {
                        id: groupInviteList
                        T.ScrollBar.vertical: ZScrollBar { policy: T.ScrollBar.AsNeeded }
                        anchors.fill: parent
                        clip: true
                        visible: root.activeCategory === "invites" && root.invitesTab === "group_invites"
                        model: ZaloClient.social.groupInvites
                        delegate: Item {
                            id: grpInvRow
                            required property GroupInviteView modelData
                            readonly property string grpId: grpInvRow.modelData.groupId
                            readonly property string grpName: grpInvRow.modelData.name.length > 0 ? grpInvRow.modelData.name : grpInvRow.grpId
                            readonly property string grpAvatar: grpInvRow.modelData.avatar
                            readonly property string inviterName: grpInvRow.modelData.inviterName
                            readonly property int memberCount: grpInvRow.modelData.memberCount
                            width: groupInviteList.width
                            height: Theme.dp(68)
                            RowLayout {
                                anchors.fill: parent
                                anchors.leftMargin: Theme.dp(16)
                                anchors.rightMargin: Theme.dp(16)
                                spacing: Theme.dp(12)
                                ZAvatar {
                                    size: 40
                                    avatarUrl: grpInvRow.grpAvatar
                                    name: grpInvRow.grpName
                                    isGroup: true
                                }
                                ColumnLayout {
                                    Layout.fillWidth: true
                                    spacing: 2
                                    Text {
                                        Layout.fillWidth: true
                                        text: grpInvRow.grpName
                                        textFormat: Text.PlainText
                                        elide: Text.ElideRight
                                        font.family: Theme.fontFamily
                                        font.weight: Font.DemiBold
                                        font.pixelSize: Theme.fontBody
                                        color: ThemeManager.textColor
                                    }
                                    Text {
                                        Layout.fillWidth: true
                                        text: (grpInvRow.inviterName.length > 0 ? I18n.t("Người mời: ", "Invited by: ") + grpInvRow.inviterName + " · " : "")
                                              + grpInvRow.memberCount + " " + I18n.t("thành viên", "members")
                                        textFormat: Text.PlainText
                                        elide: Text.ElideRight
                                        font.family: Theme.fontFamily
                                        font.pixelSize: Theme.fontCaption
                                        color: ThemeManager.secondaryTextColor
                                    }
                                }
                                ZButton {
                                    variant: "primary"
                                    text: I18n.t("Tham gia", "Join")
                                    onClicked: ZaloClient.joinGroupInvite(grpInvRow.grpId)
                                }
                                ZButton {
                                    variant: "danger"
                                    text: I18n.t("Xóa", "Delete")
                                    onClicked: ZaloClient.deleteGroupInvite(grpInvRow.grpId, false)
                                }
                            }
                        }
                    }

                    ListView {
                        id: recommList
                        T.ScrollBar.vertical: ZScrollBar { policy: T.ScrollBar.AsNeeded }
                        anchors.fill: parent
                        clip: true
                        visible: root.activeCategory === "invites" && root.invitesTab === "recommended"
                        model: ZaloClient.social.friendRecommendations
                        delegate: Item {
                            id: recRow
                            required property SocialUserView modelData
                            readonly property string uid: recRow.modelData.uid
                            readonly property string userName: recRow.modelData.name.length > 0 ? recRow.modelData.name : recRow.uid
                            readonly property string userAvatar: recRow.modelData.avatar
                            readonly property string recMsg: recRow.modelData.message
                            readonly property bool reqSent: recRow.modelData.isSent
                            width: recommList.width
                            height: Theme.dp(68)
                            RowLayout {
                                anchors.fill: parent
                                anchors.leftMargin: Theme.dp(16)
                                anchors.rightMargin: Theme.dp(16)
                                spacing: Theme.dp(12)
                                ZAvatar {
                                    size: 40
                                    avatarUrl: recRow.userAvatar
                                    name: recRow.userName
                                }
                                ColumnLayout {
                                    Layout.fillWidth: true
                                    spacing: 2
                                    Text {
                                        Layout.fillWidth: true
                                        text: recRow.userName
                                        textFormat: Text.PlainText
                                        elide: Text.ElideRight
                                        font.family: Theme.fontFamily
                                        font.weight: Font.DemiBold
                                        font.pixelSize: Theme.fontBody
                                        color: ThemeManager.textColor
                                    }
                                    Text {
                                        Layout.fillWidth: true
                                        visible: recRow.recMsg.length > 0
                                        id: recMsgText
                                        text: ZaloClient.linkifyText(recRow.recMsg)
                                        textFormat: Text.StyledText
                                        linkColor: Theme.linkColor
                                        onLinkActivated: function(link) { ZaloClient.openLink(link); }
                                        HoverHandler { cursorShape: recMsgText.hoveredLink.length > 0 ? Qt.PointingHandCursor : Qt.ArrowCursor }
                                        elide: Text.ElideRight
                                        font.family: Theme.fontFamily
                                        font.pixelSize: Theme.fontCaption
                                        color: ThemeManager.secondaryTextColor
                                    }
                                }
                                ZButton {
                                    variant: "primary"
                                    enabled: !recRow.reqSent
                                    text: recRow.reqSent ? I18n.t("Đã gửi", "Sent") : I18n.t("Kết bạn", "Add friend")
                                    onClicked: ZaloClient.sendFriendRequest(recRow.uid, I18n.t("Xin chào, kết bạn với mình nhé!", "Hi, let's connect on Zalo!"))
                                }
                            }
                        }
                    }

                    ZEmptyState {
                        objectName: "contactsEmptyState"
                        anchors.centerIn: parent
                        width: Math.min(parent.width - 48, 360)
                        visible: !root.showingSentRequests && contactsList.count === 0 && !(root.activeCategory === "invites" && (root.invitesTab === "group_invites" || root.invitesTab === "recommended"))
                        busy: ZaloClient.isSyncing
                        iconName: ZaloClient.contactModel.searchQuery.length > 0 ? "search"
                                  : root.activeCategory === "groups" ? "group_add"
                                  : root.activeCategory === "invites" ? "user_add"
                                  : "contacts"
                        title: ZaloClient.isSyncing ? I18n.t("Đang tải danh bạ…", "Loading contacts…")
                            : ZaloClient.contactModel.searchQuery.length > 0 ? I18n.t("Không tìm thấy kết quả phù hợp", "No matching results")
                            : root.activeCategory === "groups" ? I18n.t("Bạn chưa tham gia nhóm nào", "You haven't joined any groups")
                            : root.activeCategory === "invites" ? I18n.t("Không có lời mời kết bạn nào", "No friend requests")
                            : I18n.t("Danh bạ chưa có bạn bè", "No friends yet")
                        actionText: !ZaloClient.isSyncing && ZaloClient.isLoggedIn && root.activeCategory !== "invites" ? I18n.t("Tải lại", "Reload") : ""
                        onActionTriggered: {
                            ZaloClient.refreshContacts();
                            ZaloClient.refreshFriendRequests();
                        }
                    }

                    ZEmptyState {
                        id: inviteEmpty
                        objectName: "inviteListsEmptyState"
                        readonly property bool groupTab: root.invitesTab === "group_invites"
                        readonly property bool loadingNow: inviteEmpty.groupTab ? ZaloClient.groupInvitesLoading : ZaloClient.recommendationsLoading
                        anchors.centerIn: parent
                        width: Math.min(contactsList.width - 48, 360)
                        visible: root.activeCategory === "invites"
                                 && ((inviteEmpty.groupTab && ZaloClient.groupInvites.length === 0)
                                     || (root.invitesTab === "recommended" && ZaloClient.friendRecommendations.length === 0))
                        busy: inviteEmpty.loadingNow
                        iconName: inviteEmpty.groupTab ? "group_add" : "user_add"
                        title: inviteEmpty.loadingNow
                               ? (inviteEmpty.groupTab ? I18n.t("Đang tải lời mời vào nhóm…", "Loading group invitations…")
                                                       : I18n.t("Đang tải gợi ý kết bạn…", "Loading friend suggestions…"))
                               : (inviteEmpty.groupTab ? I18n.t("Không có lời mời vào nhóm nào", "No group invitations")
                                                       : I18n.t("Chưa có gợi ý kết bạn", "No friend suggestions yet"))
                        actionText: !inviteEmpty.loadingNow && ZaloClient.isLoggedIn ? I18n.t("Tải lại", "Reload") : ""
                        onActionTriggered: {
                            if (inviteEmpty.groupTab) ZaloClient.refreshGroupInvites();
                            else ZaloClient.refreshFriendRecommendations();
                        }
                    }
                }
            }
        }
    }
}
