pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts
import Zalos

Item {
    id: root
    objectName: "addFriendModal"
    readonly property bool windowShowing: UiWindow.showing
    visible: ZaloClient.ui.showAddFriendModal
    anchors.fill: parent
    z: 200

    property bool searching: false
    property string searchMode: "auto"
    property bool hasResult: false
    readonly property SocialUserView foundProfile: SocialUserView {}
    readonly property string foundUid: root.foundProfile.uid
    readonly property string foundAvatar: root.foundProfile.avatar
    readonly property string foundName: root.foundProfile.name
    readonly property bool foundIsFriend: root.foundProfile.isFriend
    property string searchError: ""
    property bool requestPending: false
    property string requestMessage: ""
    property bool requestOk: false

    ListModel {
        id: modeModel
        ListElement { key: "auto"; vi: "Tự động"; en: "Auto" }
        ListElement { key: "phone"; vi: "Số điện thoại"; en: "Phone" }
        ListElement { key: "username"; vi: "Tên người dùng"; en: "Username" }
    }

    ListModel {
        id: localMatchesModel
    }

    function refreshLocalMatches(): void {
        localMatchesModel.clear();
        const q = TextUtils.trimmed(searchInput.text);
        if (q === "" || root.searchMode === "phone") return;
        if (root.searchMode === "auto" && (ZaloClient.social.looksLikePhone(q) || TextUtils.startsWith(q, "@"))) return;
        const hits = ZaloClient.searchLocalPeople(q);
        for (let i = 0; i < hits.length; ++i) {
            localMatchesModel.append({
                uid: String(hits[i].uid || ""),
                name: String(hits[i].name || ""),
                avatar: String(hits[i].avatar || ""),
                isFriend: !!hits[i].isFriend,
                subtitle: String(hits[i].subtitle || "")
            });
        }
    }

    function resetState(): void {
        root.searching = false;
        root.hasResult = false;
        root.foundProfile.clear();
        root.searchError = "";
        root.requestPending = false;
        root.requestMessage = "";
        root.requestOk = false;
        searchInput.text = "";
        greetingInput.text = "";
        localMatchesModel.clear();
    }

    function closeModal(): void {
        root.resetState();
        ZaloClient.ui.closeAddFriend();
    }

    function defaultGreeting(): string {
        return I18n.t("Xin chào, mình là ", "Hi, I'm ") + ZaloClient.currentUserName;
    }

    function searchByUsernameNow(rawText: string): void {
        const uname = ZaloClient.social.normalizeUsernameQuery(rawText);
        if (TextUtils.isBlank(uname)) {
            root.searchError = I18n.t("Vui lòng nhập tên người dùng để tìm kiếm.",
                                      "Please enter a username to search.");
            return;
        }
        root.hasResult = false;
        root.requestMessage = "";
        root.requestPending = false;
        root.requestOk = false;
        root.searchError = "";
        root.searching = true;
        ZaloClient.findUserByUsername(uname);
    }

    function triggerSearch(): void {
        root.hasResult = false;
        root.requestMessage = "";
        root.requestPending = false;
        root.requestOk = false;
        const inputText = TextUtils.trimmed(searchInput.text);
        if (inputText === "") {
            root.searchError = root.searchMode === "phone"
                               ? I18n.t("Vui lòng nhập số điện thoại để tìm kiếm.", "Please enter a phone number to search.")
                               : (root.searchMode === "username"
                                  ? I18n.t("Vui lòng nhập tên người dùng để tìm kiếm.", "Please enter a username to search.")
                                  : I18n.t("Nhập tên, số điện thoại hoặc @username để tìm.", "Enter a name, phone number, or @username to search."));
            return;
        }

        if (root.searchMode === "username") {
            root.searchByUsernameNow(inputText);
            return;
        }

        if (root.searchMode === "phone" || ZaloClient.social.looksLikePhone(inputText)) {
            const digits = ZaloClient.social.phoneDigits(inputText);
            if (ZaloClient.social.phoneDigitCount(digits) < 9) {
                root.searchError = I18n.t("Số điện thoại không hợp lệ (cần ít nhất 9 số).",
                                          "Invalid phone number (at least 9 digits required).");
                return;
            }
            root.searchError = "";
            root.searching = true;
            ZaloClient.findUserByPhone(digits);
            return;
        }

        if (TextUtils.startsWith(inputText, "@")) {
            root.searchByUsernameNow(inputText);
            return;
        }

        root.refreshLocalMatches();
        if (localMatchesModel.count === 0) {
            root.searchByUsernameNow(inputText);
        } else {
            root.searchError = "";
        }
    }

    Component.onCompleted: visibleChanged()
    onVisibleChanged: {
        if (visible) {
            root.resetState();
            searchInput.forceActiveFocus();
        }
    }

    Connections {
        target: ZaloClient
        function onUserSearchFinished(ok: bool, profile: var, message: string): void {
            if (!root.searching)
                return;
            root.searching = false;
            const loaded = ok && root.foundProfile.load(profile);
            if (loaded) {
                root.hasResult = true;
                root.searchError = "";
                root.requestMessage = "";
                greetingInput.text = root.defaultGreeting();
            } else {
                root.hasResult = false;
                root.searchError = (message && message.length > 0)
                        ? message
                        : I18n.t("Không tìm thấy người dùng phù hợp.", "No matching user found.");
            }
        }
        function onFriendRequestFinished(ok: bool, message: string): void {
            if (!root.requestPending)
                return;
            root.requestPending = false;
            root.requestOk = ok;
            root.requestMessage = (message && message.length > 0)
                    ? message
                    : (ok ? I18n.t("Đã gửi lời mời kết bạn.", "Friend request sent.")
                          : I18n.t("Không thể gửi lời mời kết bạn.", "Could not send friend request."));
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
        height: Math.min(root.height - Theme.dp(32), cardLayout.implicitHeight + Theme.dp(40))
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
            id: cardLayout
            anchors.fill: parent
            anchors.margins: Theme.dp(20)
            spacing: Theme.dp(14)

            RowLayout {
                Layout.fillWidth: true
                spacing: Theme.dp(10)

                Rectangle {
                    Layout.preferredWidth: Theme.dp(36)
                    Layout.preferredHeight: Theme.dp(36)
                    radius: Theme.radiusMedium
                    color: Theme.zaloBlueLight

                    ZIcon {
                        anchors.centerIn: parent
                        name: "user_add"
                        size: 18
                        color: Theme.zaloBlueTonalText
                    }
                }

                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: Theme.dp(2)

                    Text {
                        textFormat: Text.PlainText
                        Layout.fillWidth: true
                        text: I18n.t("Tìm & thêm bạn", "Find & add people")
                        font.family: Theme.fontFamily
                        font.pixelSize: Theme.fontTitle
                        font.weight: Font.DemiBold
                        color: ThemeManager.textColor
                        elide: Text.ElideRight
                    }

                    Text {
                        textFormat: Text.PlainText
                        Layout.fillWidth: true
                        text: I18n.t("Tìm theo tên trong danh bạ, hoặc số điện thoại / @username trên Zalo.",
                                     "Search contacts by name, or find anyone on Zalo by phone or @username.")
                        font.family: Theme.fontFamily
                        font.pixelSize: Theme.fontCaption
                        color: ThemeManager.secondaryTextColor
                        wrapMode: Text.WordWrap
                    }
                }

                ZIconButton {
                    Layout.alignment: Qt.AlignTop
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
                Layout.preferredHeight: 1
                color: ThemeManager.borderColor
            }

            ZScrollView {
                id: bodyScroll
                Layout.fillWidth: true
                Layout.fillHeight: true
                Layout.preferredHeight: bodyLayout.implicitHeight
                contentWidth: availableWidth
                clip: true

                ColumnLayout {
                    id: bodyLayout
                    width: bodyScroll.availableWidth
                    spacing: Theme.dp(12)

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: Theme.dp(6)

                        Repeater {
                            model: modeModel
                            delegate: Rectangle {
                                id: modePill
                                required property string key
                                required property string vi
                                required property string en
                                readonly property bool on: root.searchMode === modePill.key
                                Layout.fillWidth: true
                                Layout.preferredHeight: Theme.dp(32)
                                radius: Theme.radiusRound
                                color: modePill.on ? Theme.zaloBlueLight
                                                   : (modeMouse.containsMouse ? ThemeManager.hoverColor : ThemeManager.cardBackgroundColor)
                                border.color: modePill.on ? Theme.zaloBlue : ThemeManager.borderColor
                                border.width: 1

                                Text {
                                    textFormat: Text.PlainText
                                    anchors.centerIn: parent
                                    text: I18n.t(modePill.vi, modePill.en)
                                    font.family: Theme.fontFamily
                                    font.pixelSize: Theme.fontSmall
                                    font.weight: modePill.on ? Font.DemiBold : Font.Normal
                                    color: modePill.on ? Theme.zaloBlueTonalText : ThemeManager.textColor
                                }

                                MouseArea {
                                    id: modeMouse
                                    anchors.fill: parent
                                    hoverEnabled: true
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: {
                                        root.searchMode = modePill.key;
                                        root.hasResult = false;
                                        root.searchError = "";
                                        root.refreshLocalMatches();
                                        searchInput.forceActiveFocus();
                                    }
                                }
                            }
                        }
                    }

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: Theme.dp(8)

                        ZTextField {
                            id: searchInput
                            objectName: "addFriendSearchInput"
                            Layout.fillWidth: true
                            enabled: !root.searching
                            inputMethodHints: root.searchMode === "phone" ? Qt.ImhDialableCharactersOnly : Qt.ImhNone
                            placeholderText: root.searchMode === "phone"
                                             ? I18n.t("Nhập số điện thoại (vd: 0901234567 hoặc 901234567)", "Enter phone number")
                                             : (root.searchMode === "username"
                                                ? I18n.t("Nhập tên người dùng (@username)", "Enter username (@username)")
                                                : I18n.t("Tên, số điện thoại hoặc @username", "Name, phone number, or @username"))
                            onTextChanged: {
                                root.searchError = "";
                                root.refreshLocalMatches();
                            }
                            Keys.onReturnPressed: root.triggerSearch()
                            Keys.onEnterPressed: root.triggerSearch()
                        }

                        ZButton {
                            objectName: "addFriendSearchButton"
                            variant: "primary"
                            enabled: !root.searching
                            text: root.searching ? I18n.t("Đang tìm…", "Searching…") : I18n.t("Tìm kiếm", "Search")
                            onClicked: root.triggerSearch()
                        }
                    }

                    RowLayout {
                        visible: root.searching
                        Layout.fillWidth: true
                        spacing: Theme.dp(8)

                        ZBusyIndicator {
                            Layout.preferredWidth: Theme.dp(22)
                            Layout.preferredHeight: Theme.dp(22)
                            running: root.searching && root.windowShowing
                        }

                        Text {
                            textFormat: Text.PlainText
                            Layout.fillWidth: true
                            text: I18n.t("Đang tìm người dùng trên Zalo…", "Looking up user on Zalo…")
                            font.family: Theme.fontFamily
                            font.pixelSize: Theme.fontSmall
                            color: ThemeManager.secondaryTextColor
                            wrapMode: Text.WordWrap
                        }
                    }

                    Rectangle {
                        visible: root.searchError.length > 0 && !root.searching
                        Layout.fillWidth: true
                        implicitHeight: errorText.implicitHeight + Theme.dp(16)
                        radius: Theme.radiusSmall
                        color: ThemeManager.errorBackgroundColor
                        border.color: Theme.badgeRed
                        border.width: 1

                        Text {
                            id: errorText
                            textFormat: Text.PlainText
                            anchors.left: parent.left
                            anchors.right: parent.right
                            anchors.verticalCenter: parent.verticalCenter
                            anchors.margins: Theme.dp(10)
                            text: root.searchError
                            color: Theme.badgeRed
                            font.family: Theme.fontFamily
                            font.pixelSize: Theme.fontSmall
                            wrapMode: Text.WordWrap
                        }
                    }

                    ColumnLayout {
                        visible: localMatchesModel.count > 0
                        Layout.fillWidth: true
                        spacing: Theme.dp(6)

                        Text {
                            textFormat: Text.PlainText
                            Layout.fillWidth: true
                            text: I18n.t("Trong danh bạ & nhóm chung (%1)", "In contacts & shared groups (%1)").arg(localMatchesModel.count)
                            font.family: Theme.fontFamily
                            font.pixelSize: Theme.fontSmall
                            font.weight: Font.DemiBold
                            color: ThemeManager.secondaryTextColor
                        }

                        Repeater {
                            model: localMatchesModel
                            delegate: Rectangle {
                                id: localRow
                                objectName: "addFriendLocalRow"
                                required property string uid
                                required property string name
                                required property string avatar
                                required property bool isFriend
                                required property string subtitle

                                Layout.fillWidth: true
                                implicitHeight: localRowLayout.implicitHeight + Theme.dp(14)
                                radius: Theme.radiusMedium
                                color: localHover.containsMouse ? ThemeManager.hoverColor : ThemeManager.cardBackgroundColor
                                border.color: ThemeManager.borderColor
                                border.width: 1

                                MouseArea {
                                    id: localHover
                                    anchors.fill: parent
                                    hoverEnabled: true
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: ZaloClient.viewProfile(localRow.uid)
                                }

                                RowLayout {
                                    id: localRowLayout
                                    anchors.left: parent.left
                                    anchors.right: parent.right
                                    anchors.verticalCenter: parent.verticalCenter
                                    anchors.margins: Theme.dp(10)
                                    spacing: Theme.dp(10)

                                    ZAvatar {
                                        size: 38
                                        avatarUrl: localRow.avatar
                                        name: localRow.name
                                    }

                                    ColumnLayout {
                                        Layout.fillWidth: true
                                        spacing: Theme.dp(2)

                                        Text {
                                            textFormat: Text.PlainText
                                            Layout.fillWidth: true
                                            elide: Text.ElideRight
                                            text: localRow.name
                                            font.family: Theme.fontFamily
                                            font.pixelSize: Theme.fontBody
                                            font.weight: Font.DemiBold
                                            color: ThemeManager.textColor
                                        }

                                        Text {
                                            textFormat: Text.PlainText
                                            Layout.fillWidth: true
                                            elide: Text.ElideRight
                                            text: localRow.subtitle
                                            font.family: Theme.fontFamily
                                            font.pixelSize: Theme.fontCaption
                                            color: ThemeManager.secondaryTextColor
                                        }
                                    }

                                    ZButton {
                                        variant: "tonal"
                                        implicitHeight: Theme.dp(28)
                                        text: I18n.t("Nhắn tin", "Chat")
                                        onClicked: {
                                            ZaloClient.openConversationWithContact(localRow.uid, localRow.name, localRow.avatar);
                                            root.closeModal();
                                        }
                                    }
                                }
                            }
                        }

                        ZButton {
                            visible: root.searchMode === "auto" && TextUtils.trimmed(searchInput.text) !== "" && !root.searching
                            Layout.fillWidth: true
                            variant: "secondary"
                            iconName: "search"
                            text: I18n.t("Tìm tên người dùng «%1» trên Zalo", "Search username \"%1\" on Zalo")
                                  .arg(ZaloClient.social.normalizeUsernameQuery(searchInput.text))
                            onClicked: root.searchByUsernameNow(searchInput.text)
                        }
                    }

                    Rectangle {
                        visible: root.hasResult
                        Layout.fillWidth: true
                        implicitHeight: resultLayout.implicitHeight + Theme.dp(24)
                        radius: Theme.radiusMedium
                        color: ThemeManager.cardBackgroundColor
                        border.color: Theme.zaloBlue
                        border.width: 1

                        ColumnLayout {
                            id: resultLayout
                            anchors.left: parent.left
                            anchors.right: parent.right
                            anchors.verticalCenter: parent.verticalCenter
                            anchors.margins: Theme.dp(12)
                            spacing: Theme.dp(12)

                            Item {
                                Layout.fillWidth: true
                                implicitHeight: foundProfileRow.implicitHeight

                                RowLayout {
                                    id: foundProfileRow
                                    anchors.fill: parent
                                    spacing: Theme.dp(12)

                                    ZAvatar {
                                        size: 48
                                        avatarUrl: root.foundAvatar
                                        name: root.foundName
                                    }

                                    ColumnLayout {
                                        Layout.fillWidth: true
                                        spacing: Theme.dp(2)

                                        Text {
                                            textFormat: Text.PlainText
                                            Layout.fillWidth: true
                                            text: root.foundName
                                            font.family: Theme.fontFamily
                                            font.pixelSize: Theme.fontSubtitle
                                            font.weight: Font.DemiBold
                                            color: foundProfileMouse.containsMouse ? Theme.zaloBlue : ThemeManager.textColor
                                            elide: Text.ElideRight
                                        }

                                        Text {
                                            textFormat: Text.PlainText
                                            Layout.fillWidth: true
                                            text: root.foundIsFriend
                                                  ? I18n.t("Đã là bạn bè", "Already friends")
                                                  : (root.foundProfile.subtitle.length > 0
                                                     ? root.foundProfile.subtitle
                                                     : I18n.t("Người dùng Zalo", "Zalo user"))
                                            font.family: Theme.fontFamily
                                            font.pixelSize: Theme.fontCaption
                                            color: root.foundIsFriend ? Theme.onlineGreen : ThemeManager.secondaryTextColor
                                            elide: Text.ElideRight
                                        }
                                    }
                                }

                                MouseArea {
                                    id: foundProfileMouse
                                    anchors.fill: parent
                                    hoverEnabled: true
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: {
                                        if (root.foundUid.length > 0)
                                            ZaloClient.viewProfile(root.foundUid);
                                    }
                                }
                            }

                            ZTextField {
                                id: greetingInput
                                visible: !root.foundIsFriend
                                Layout.fillWidth: true
                                placeholderText: I18n.t("Lời chào kết bạn", "Greeting message")
                            }

                            Text {
                                textFormat: Text.PlainText
                                visible: root.requestMessage.length > 0
                                Layout.fillWidth: true
                                text: root.requestMessage
                                font.family: Theme.fontFamily
                                font.pixelSize: Theme.fontSmall
                                color: root.requestOk ? Theme.onlineGreen : Theme.badgeRed
                                wrapMode: Text.WordWrap
                            }

                            RowLayout {
                                Layout.fillWidth: true
                                spacing: Theme.dp(8)

                                Item { Layout.fillWidth: true }

                                ZButton {
                                    variant: root.foundIsFriend ? "primary" : "secondary"
                                    text: I18n.t("Nhắn tin", "Chat")
                                    onClicked: {
                                        ZaloClient.openConversationWithContact(root.foundUid, root.foundName, root.foundAvatar);
                                        root.closeModal();
                                    }
                                }

                                ZButton {
                                    visible: !root.foundIsFriend
                                    variant: "primary"
                                    enabled: !root.requestPending && !root.requestOk
                                    text: root.requestPending ? I18n.t("Đang gửi…", "Sending…")
                                          : (root.requestOk ? I18n.t("Đã gửi lời mời", "Request sent")
                                                            : I18n.t("Kết bạn", "Add friend"))
                                    onClicked: {
                                        root.requestMessage = "";
                                        root.requestPending = true;
                                        ZaloClient.sendFriendRequest(root.foundUid, greetingInput.text);
                                    }
                                }
                            }
                        }
                    }

                    Rectangle {
                        Layout.fillWidth: true
                        implicitHeight: searchTipRow.implicitHeight + Theme.dp(14)
                        radius: Theme.radiusSmall
                        color: ThemeManager.infoBackgroundColor

                        RowLayout {
                            id: searchTipRow
                            anchors.left: parent.left
                            anchors.right: parent.right
                            anchors.verticalCenter: parent.verticalCenter
                            anchors.margins: Theme.dp(10)
                            spacing: Theme.dp(8)

                            ZIcon {
                                Layout.alignment: Qt.AlignTop
                                name: "info"
                                size: 15
                                color: Theme.zaloBlueTonalText
                            }

                            Text {
                                textFormat: Text.PlainText
                                Layout.fillWidth: true
                                wrapMode: Text.WordWrap
                                text: I18n.t("Tìm theo tên sẽ lọc bạn bè và người quen trong nhóm chung. Để tìm người lạ trên Zalo, nhập số điện thoại hoặc @username.",
                                             "Name search covers friends and people in shared groups. To find new people on Zalo, enter a phone number or @username.")
                                font.family: Theme.fontFamily
                                font.pixelSize: Theme.fontCaption
                                color: ThemeManager.textColor
                            }
                        }
                    }
                }
            }
        }
    }
}
