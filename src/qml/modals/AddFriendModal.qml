pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts
import Zalos

Item {
    id: root
    readonly property bool windowShowing: UiWindow.showing
    visible: ZaloClient.ui.showAddFriendModal
    anchors.fill: parent
    z: 200

    property bool searching: false
    property string searchMode: "phone"
    property bool hasResult: false
    property var foundProfile: ({})
    readonly property string foundUid: root.foundProfile.uid || ""
    readonly property string foundAvatar: root.foundProfile.avatar || ""
    readonly property string foundName: root.foundProfile.name || ""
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
        root.foundProfile = ({});
        root.searchError = "";
        root.requestPending = false;
        root.requestMessage = "";
        root.requestOk = false;
        phoneInput.text = "";
        greetingInput.text = "";
    }

    function closeModal(): void {
        root.resetState();
        ZaloClient.ui.closeAddFriend();
    }

    function defaultGreeting(): string {
        return I18n.t("Xin chào, mình là ", "Hi, I'm ") + ZaloClient.currentUserName;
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
            var uname = phoneInput.text.trim();
            if (uname.length === 0) {
                root.searchError = I18n.t("Vui lòng nhập tên người dùng để tìm kiếm.",
                                          "Please enter a username to search.");
                return;
            }
            root.searchError = "";
            root.searching = true;
            ZaloClient.findUserByUsername(uname);
            return;
        }
        var digits = phoneInput.text.replace(/[^0-9+]/g, "");
        if (digits.length === 0) {
            root.searchError = I18n.t("Vui lòng nhập số điện thoại để tìm kiếm.",
                                      "Please enter a phone number to search.");
            return;
        }
        if (digits.replace("+", "").length < 9) {
            root.searchError = I18n.t("Số điện thoại không hợp lệ (cần ít nhất 9 số).",
                                      "Invalid phone number (at least 9 digits required).");
            return;
        }
        root.searchError = "";
        root.searching = true;
        ZaloClient.findUserByPhone(digits);
    }

    Component.onCompleted: visibleChanged()
    onVisibleChanged: {
        if (visible) {
            root.resetState();
            phoneInput.forceActiveFocus();
        }
    }

    Connections {
        target: ZaloClient
        function onUserSearchFinished(ok: bool, profile: var, message: string): void {
            if (!root.searching)
                return;
            root.searching = false;
            if (ok && profile && profile.uid) {
                root.foundProfile = profile;
                root.hasResult = true;
                root.searchError = "";
                root.requestMessage = "";
                greetingInput.text = root.defaultGreeting();
            } else {
                root.hasResult = false;
                root.searchError = (message && message.length > 0)
                        ? message
                        : I18n.t("Không tìm thấy người dùng với số điện thoại này.",
                                 "No user found with this phone number.");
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
        width: Math.min(root.width - Theme.dp(32), Theme.dp(440))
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
            anchors.margins: 20
            spacing: 14

            RowLayout {
                Layout.fillWidth: true
                spacing: 8

                Text {
                    Layout.fillWidth: true
                    text: I18n.t("Thêm bạn", "Add friend")
                    font.family: Theme.fontFamily
                    font.pixelSize: Theme.fontTitle
                    font.weight: Font.DemiBold
                    color: ThemeManager.textColor
                    elide: Text.ElideRight
                }

                ZIconButton {
                    Layout.alignment: Qt.AlignRight | Qt.AlignVCenter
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
                    spacing: 14

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 8

                        Repeater {
                            model: [
                                { key: "phone", vi: "Số điện thoại", en: "Phone" },
                                { key: "username", vi: "Tên người dùng", en: "Username" }
                            ]
                            Rectangle {
                                id: modePill
                                required property var modelData
                                readonly property string modeKey: modePill.modelData.key || ""
                                readonly property string modeVi: modePill.modelData.vi || ""
                                readonly property string modeEn: modePill.modelData.en || ""
                                readonly property bool on: root.searchMode === modePill.modeKey
                                Layout.fillWidth: true
                                Layout.preferredHeight: 34
                                radius: 8
                                color: modePill.on ? Theme.zaloBlueLight : ThemeManager.hoverColor
                                border.color: modePill.on ? Theme.zaloBlue : ThemeManager.borderColor
                                border.width: 1
                                Text {
                                    anchors.centerIn: parent
                                    text: I18n.t(modePill.modeVi, modePill.modeEn)
                                    font.family: Theme.fontFamily
                                    font.pixelSize: Theme.fontBody
                                    font.weight: modePill.on ? Font.DemiBold : Font.Normal
                                    color: modePill.on ? Theme.zaloBlueTonalText : ThemeManager.textColor
                                }
                                MouseArea {
                                    anchors.fill: parent
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: {
                                        root.searchMode = modePill.modeKey;
                                        root.hasResult = false;
                                        root.searchError = "";
                                        phoneInput.text = "";
                                        phoneInput.forceActiveFocus();
                                    }
                                }
                            }
                        }
                    }

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 8

                        Rectangle {
                            visible: root.searchMode === "phone"
                            Layout.preferredWidth: root.searchMode === "phone" ? 64 : 0
                            Layout.preferredHeight: 38
                            radius: 8
                            color: (ThemeManager.hoverColor)
                            border.color: ThemeManager.borderColor
                            border.width: 1

                            Text {
                                anchors.centerIn: parent
                                text: "+84"
                                font.family: Theme.fontFamily
                                font.pixelSize: Theme.fontBody
                                font.weight: Font.DemiBold
                                color: ThemeManager.textColor
                            }
                        }

                        Rectangle {
                            Layout.fillWidth: true
                            Layout.minimumWidth: 80
                            Layout.preferredHeight: 38
                            radius: 8
                            color: (ThemeManager.hoverColor)
                            border.color: phoneInput.activeFocus ? Theme.zaloBlue : ThemeManager.borderColor
                            border.width: phoneInput.activeFocus ? 2 : 1

                            TextInput {
                                id: phoneInput
                                ZEditMenu {
                                    id: phoneInputEditMenu
                                    target: phoneInput
                                }
                                TapHandler {
                                    acceptedButtons: Qt.RightButton

                                    enabled: !mainWindow.isMobile
                                    onTapped: (point) => phoneInputEditMenu.openAt(point.position)
                                }
                                anchors.fill: parent
                                anchors.leftMargin: 10
                                anchors.rightMargin: 10
                                color: ThemeManager.textColor
                                font.family: Theme.fontFamily
                                font.pixelSize: Theme.fontBody
                                verticalAlignment: TextInput.AlignVCenter
                                inputMethodHints: root.searchMode === "username" ? Qt.ImhNone : Qt.ImhDialableCharactersOnly
                                selectByMouse: true
                                clip: true
                                enabled: !root.searching

                                Text {
                                    textFormat: Text.PlainText
                                    anchors.fill: parent
                                    verticalAlignment: Text.AlignVCenter
                                    text: root.searchMode === "username" ? I18n.t("Tên người dùng", "Username")
                                                                          : I18n.t("Số điện thoại", "Phone number")
                                    color: ThemeManager.secondaryTextColor
                                    font.family: Theme.fontFamily
                                    font.pixelSize: Theme.fontBody
                                    elide: Text.ElideRight
                                    visible: !phoneInput.text && !phoneInput.activeFocus
                                }

                                Keys.onReturnPressed: root.triggerSearch()
                                Keys.onEnterPressed: root.triggerSearch()
                            }
                        }

                        Rectangle {
                            Layout.preferredWidth: searchLabel.implicitWidth + 28
                            Layout.preferredHeight: 38
                            radius: 8
                            opacity: root.searching ? 0.7 : 1.0
                            color: btnSearchMouse.containsMouse && !root.searching ? Theme.zaloBlueHover : Theme.zaloBlue

                            Text {
                                textFormat: Text.PlainText
                                id: searchLabel
                                anchors.centerIn: parent
                                text: root.searching ? I18n.t("Đang tìm...", "Searching...")
                                                     : I18n.t("Tìm kiếm", "Search")
                                font.family: Theme.fontFamily
                                font.pixelSize: Theme.fontBody
                                font.weight: Font.DemiBold
                                color: "#FFFFFF"
                            }

                            MouseArea {
                                id: btnSearchMouse
                                anchors.fill: parent
                                enabled: !root.searching
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                onClicked: root.triggerSearch()
                            }
                        }
                    }

                    RowLayout {
                        visible: root.searching
                        Layout.fillWidth: true
                        spacing: 8

                        ZBusyIndicator {
                            Layout.preferredWidth: 22
                            Layout.preferredHeight: 22
                            running: root.searching && root.windowShowing
                        }

                        Text {
                            Layout.fillWidth: true
                            text: I18n.t("Đang tìm người dùng...", "Looking up user...")
                            font.family: Theme.fontFamily
                            font.pixelSize: Theme.fontSmall
                            color: ThemeManager.secondaryTextColor
                            wrapMode: Text.WordWrap
                        }
                    }

                    Rectangle {
                        visible: root.searchError.length > 0
                        Layout.fillWidth: true
                        Layout.preferredHeight: errorText.implicitHeight + 16
                        radius: 6
                        color: (ThemeManager.errorBackgroundColor)
                        border.color: Theme.badgeRed
                        border.width: 1

                        Text {
                            textFormat: Text.PlainText
                            id: errorText
                            anchors.fill: parent
                            anchors.margins: 8
                            verticalAlignment: Text.AlignVCenter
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
                        Layout.preferredHeight: resultLayout.implicitHeight + 24
                        radius: 10
                        color: (ThemeManager.cardBackgroundColor)
                        border.color: ThemeManager.borderColor
                        border.width: 1

                        ColumnLayout {
                            id: resultLayout
                            anchors.fill: parent
                            anchors.margins: 12
                            spacing: 12

                            Item {
                                Layout.fillWidth: true
                                implicitHeight: foundProfileRow.implicitHeight
                                RowLayout {
                                    id: foundProfileRow
                                    anchors.fill: parent
                                    spacing: 12

                                    ZAvatar {
                                        size: 48
                                        avatarUrl: root.foundAvatar
                                        name: root.foundName
                                    }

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

                            Rectangle {
                                Layout.fillWidth: true
                                Layout.preferredHeight: 38
                                radius: 8
                                color: (ThemeManager.surfaceColor)
                                border.color: greetingInput.activeFocus ? Theme.zaloBlue : ThemeManager.borderColor
                                border.width: greetingInput.activeFocus ? 2 : 1

                                TextInput {
                                    id: greetingInput
                                    ZEditMenu {
                                        id: greetingInputEditMenu
                                        target: greetingInput
                                    }
                                    TapHandler {
                                        acceptedButtons: Qt.RightButton

                                        enabled: !mainWindow.isMobile
                                        onTapped: (point) => greetingInputEditMenu.openAt(point.position)
                                    }
                                    anchors.fill: parent
                                    anchors.leftMargin: 10
                                    anchors.rightMargin: 10
                                    color: ThemeManager.textColor
                                    font.family: Theme.fontFamily
                                    font.pixelSize: Theme.fontSmall
                                    verticalAlignment: TextInput.AlignVCenter
                                    selectByMouse: true
                                    clip: true

                                    Text {
                                        anchors.fill: parent
                                        verticalAlignment: Text.AlignVCenter
                                        text: I18n.t("Lời chào", "Greeting message")
                                        color: ThemeManager.secondaryTextColor
                                        font.family: Theme.fontFamily
                                        font.pixelSize: Theme.fontSmall
                                        visible: !greetingInput.text && !greetingInput.activeFocus
                                    }
                                }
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
                                spacing: 8

                                Item { Layout.fillWidth: true }

                                Rectangle {
                                    Layout.preferredWidth: msgLabel.implicitWidth + 28
                                    Layout.preferredHeight: 34
                                    radius: 8
                                    color: btnMsgMouse.containsMouse ? (ThemeManager.hoverColor) : ThemeManager.hoverClearColor
                                    border.color: ThemeManager.borderColor
                                    border.width: 1

                                    Text {
                                        id: msgLabel
                                        anchors.centerIn: parent
                                        text: I18n.t("Nhắn tin", "Chat")
                                        font.family: Theme.fontFamily
                                        font.pixelSize: Theme.fontBody
                                        color: ThemeManager.textColor
                                    }

                                    MouseArea {
                                        id: btnMsgMouse
                                        anchors.fill: parent
                                        hoverEnabled: true
                                        cursorShape: Qt.PointingHandCursor
                                        onClicked: {
                                            ZaloClient.openConversationWithContact(root.foundUid, root.foundName, root.foundAvatar);
                                            root.closeModal();
                                        }
                                    }
                                }

                                Rectangle {
                                    Layout.preferredWidth: addLabel.implicitWidth + 28
                                    Layout.preferredHeight: 34
                                    radius: 8
                                    opacity: (root.requestPending || root.requestOk) ? 0.7 : 1.0
                                    color: btnAddMouse.containsMouse && btnAddMouse.enabled ? Theme.zaloBlueHover : Theme.zaloBlue

                                    Text {
                                        textFormat: Text.PlainText
                                        id: addLabel
                                        anchors.centerIn: parent
                                        text: root.requestPending ? I18n.t("Đang gửi...", "Sending...")
                                              : (root.requestOk ? I18n.t("Đã gửi lời mời", "Request sent")
                                                                : I18n.t("Kết bạn", "Add friend"))
                                        font.family: Theme.fontFamily
                                        font.pixelSize: Theme.fontBody
                                        font.weight: Font.DemiBold
                                        color: "#FFFFFF"
                                    }

                                    MouseArea {
                                        id: btnAddMouse
                                        anchors.fill: parent
                                        enabled: !root.requestPending && !root.requestOk
                                        hoverEnabled: true
                                        cursorShape: enabled ? Qt.PointingHandCursor : Qt.ArrowCursor
                                        onClicked: {
                                            root.requestMessage = "";
                                            root.requestPending = true;
                                            ZaloClient.sendFriendRequest(root.foundProfile.uid, greetingInput.text);
                                        }
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }
    }
}
