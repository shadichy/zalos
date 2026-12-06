pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Templates as T
import QtQuick.Layouts
import Zalos

Item {
    id: root
    visible: ZaloClient.ui.showCreateGroupModal
    anchors.fill: parent
    z: 200

    property var selectedMembers: ({})
    property int selectedCount: 0
    property string filterText: ""
    property var friendList: []
    property var filteredFriends: []
    property bool creating: false
    property string resultMessage: ""
    property bool resultOk: false
    readonly property string addGroupId: ZaloClient.ui.addMembersGroupId
    readonly property bool addMode: root.addGroupId.length > 0
    readonly property int minMembers: root.addMode ? 1 : 2
    readonly property bool canCreate: root.selectedCount >= root.minMembers && !root.creating

    function updateFilteredFriends(): void {
        var q = root.filterText.trim();
        root.filteredFriends = q.length === 0 ? (root.friendList || []) : ZaloClient.friendsForCard(q, root.addGroupId);
    }

    function isMemberSelected(id: string): bool {
        return Boolean(root.selectedMembers && root.selectedMembers[id]);
    }

    function toggleMember(id: string): void {
        var s = Object.assign({}, root.selectedMembers || {});
        if (s[id]) {
            delete s[id];
        } else {
            s[id] = true;
        }
        root.selectedMembers = s;
        root.selectedCount = Object.keys(s).length;
    }

    function resetState(): void {
        root.selectedMembers = ({});
        root.selectedCount = 0;
        root.filterText = "";
        root.creating = false;
        root.resultMessage = "";
        root.resultOk = false;
        groupNameInput.text = "";
        memberSearchInput.text = "";
        root.friendList = ZaloClient.friendsForCard("", root.addGroupId);
        root.updateFilteredFriends();
    }

    function closeModal(): void {
        root.resetState();
        ZaloClient.ui.closeCreateGroup();
    }

    function submit(): void {
        if (!root.canCreate)
            return;
        root.creating = true;
        root.resultMessage = "";
        if (root.addMode)
            ZaloClient.addMembersToGroup(root.addGroupId, Object.keys(root.selectedMembers));
        else
            ZaloClient.createGroup(groupNameInput.text.trim(), Object.keys(root.selectedMembers));
    }

    Component.onCompleted: visibleChanged()
    onVisibleChanged: {
        if (visible)
            root.resetState();
    }
    onAddGroupIdChanged: {
        if (visible)
            root.resetState();
    }

    Connections {
        target: ZaloClient
        function onGroupCreateFinished(ok: bool, message: string): void {
            if (!root.creating)
                return;
            root.creating = false;
            root.resultOk = ok;
            if (ok) {
                root.closeModal();
            } else {
                root.resultMessage = (message && message.length > 0)
                        ? message
                        : I18n.t("Không thể tạo nhóm. Vui lòng thử lại.",
                                 "Could not create the group. Please try again.");
            }
        }
        function onGroupMembersAddFinished(ok: bool, message: string): void {
            if (!root.creating)
                return;
            root.creating = false;
            root.resultOk = ok;
            if (ok) {
                ZaloClient.showNotice(message);
                root.closeModal();
            } else {
                root.resultMessage = message;
            }
        }
    }

    ZModalScrim {
        shown: root.visible
        fadeDuration: 150
        onDismissed: root.closeModal()
    }

    Rectangle {
        id: modalCard
        anchors.centerIn: parent
        width: Math.min(root.width - Theme.dp(32), Theme.dp(480))
        height: Math.min(root.height - Theme.dp(32), Theme.dp(560))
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
                    Layout.fillWidth: true
                    text: root.addMode ? I18n.t("Thêm thành viên", "Add members") : I18n.t("Tạo nhóm", "Create group")
                    textFormat: Text.PlainText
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

            RowLayout {
                Layout.fillWidth: true
                spacing: 12
                visible: !root.addMode

                Rectangle {
                    Layout.preferredWidth: Theme.dp(40)
                    Layout.preferredHeight: Theme.dp(40)
                    radius: Theme.dp(20)
                    color: (ThemeManager.hoverColor)
                    border.color: ThemeManager.borderColor
                    border.width: 1

                    ZIcon {
                        anchors.centerIn: parent
                        name: "group_add"
                        size: 20
                        color: ThemeManager.secondaryTextColor
                    }
                }

                Rectangle {
                    Layout.fillWidth: true
                    Layout.preferredHeight: Theme.dp(40)
                    radius: Theme.dp(8)
                    color: (ThemeManager.hoverColor)
                    border.color: groupNameInput.activeFocus ? Theme.zaloBlue : ThemeManager.borderColor
                    border.width: groupNameInput.activeFocus ? 2 : 1

                    TextInput {
                        id: groupNameInput
                        ZEditMenu {
                            id: groupNameInputEditMenu
                            target: groupNameInput
                        }
                        TapHandler {
                            acceptedButtons: Qt.RightButton

                            enabled: !mainWindow.isMobile
                            onTapped: (point) => groupNameInputEditMenu.openAt(point.position)
                        }
                        anchors.fill: parent
                        anchors.leftMargin: 10
                        anchors.rightMargin: 10
                        color: ThemeManager.textColor
                        font.family: Theme.fontFamily
                        font.pixelSize: Theme.fontBody
                        verticalAlignment: TextInput.AlignVCenter
                        selectByMouse: true
                        clip: true

                        Text {
                            textFormat: Text.PlainText
                            anchors.fill: parent
                            verticalAlignment: Text.AlignVCenter
                            text: I18n.t("Đặt tên nhóm", "Group name")
                            color: ThemeManager.secondaryTextColor
                            font.family: Theme.fontFamily
                            font.pixelSize: Theme.fontBody
                            elide: Text.ElideRight
                            visible: !groupNameInput.text && !groupNameInput.activeFocus
                        }
                    }
                }
            }

            Rectangle {
                Layout.fillWidth: true
                Layout.preferredHeight: Theme.dp(36)
                radius: Theme.dp(8)
                color: (ThemeManager.hoverColor)
                border.color: memberSearchInput.activeFocus ? Theme.zaloBlue : ThemeManager.borderColor
                border.width: 1

                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 10
                    anchors.rightMargin: 10
                    spacing: 8

                    ZIcon {
                        name: "search"
                        size: 15
                        color: ThemeManager.secondaryTextColor
                    }

                    Timer {
                        id: memberSearchDebounce
                        interval: 150
                        onTriggered: {
                            root.filterText = memberSearchInput.text;
                            root.updateFilteredFriends();
                        }
                    }

                    TextInput {
                        id: memberSearchInput
                        ZEditMenu {
                            id: memberSearchInputEditMenu
                            target: memberSearchInput
                        }
                        TapHandler {
                            acceptedButtons: Qt.RightButton

                            enabled: !mainWindow.isMobile
                            onTapped: (point) => memberSearchInputEditMenu.openAt(point.position)
                        }
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        verticalAlignment: TextInput.AlignVCenter
                        color: ThemeManager.textColor
                        font.family: Theme.fontFamily
                        font.pixelSize: Theme.fontSmall
                        selectByMouse: true
                        clip: true
                        onTextChanged: {
                            if (text.length === 0) {
                                memberSearchDebounce.stop();
                                root.filterText = "";
                                root.updateFilteredFriends();
                            } else {
                                memberSearchDebounce.restart();
                            }
                        }

                        Text {
                            textFormat: Text.PlainText
                            anchors.fill: parent
                            verticalAlignment: Text.AlignVCenter
                            text: I18n.t("Tìm bạn bè theo tên", "Search friends by name")
                            color: ThemeManager.secondaryTextColor
                            font.family: Theme.fontFamily
                            font.pixelSize: Theme.fontSmall
                            elide: Text.ElideRight
                            visible: !memberSearchInput.text && !memberSearchInput.activeFocus
                        }
                    }
                }
            }

            Item {
                Layout.fillWidth: true
                Layout.fillHeight: true
                Layout.minimumHeight: 80

                ListView {
                    id: memberListView
                    anchors.fill: parent
                    clip: true
                    spacing: 2
                    model: root.filteredFriends
                    T.ScrollBar.vertical: ZScrollBar { policy: T.ScrollBar.AsNeeded }

                    delegate: Rectangle {
                        id: memberRow
                        required property var modelData
                        readonly property string memberId: modelData.id || ""
                        readonly property string memberName: modelData.name || ""
                        readonly property string memberAvatar: modelData.avatar || ""
                        readonly property bool selected: root.isMemberSelected(memberRow.memberId)
                        width: memberListView.width
                        height: Math.max(Theme.dp(52), memberRowLayout.implicitHeight + Theme.dp(10))
                        radius: Theme.dp(8)
                        color: itemMouse.containsMouse ? (ThemeManager.hoverColor) : ThemeManager.hoverClearColor

                        RowLayout {
                            id: memberRowLayout
                            anchors.fill: parent
                            anchors.leftMargin: Theme.dp(8)
                            anchors.rightMargin: Theme.dp(8)
                            spacing: Theme.dp(12)

                            Rectangle {
                                Layout.preferredWidth: Theme.dp(20)
                                Layout.preferredHeight: Theme.dp(20)
                                radius: Theme.dp(10)
                                border.color: memberRow.selected ? Theme.zaloBlue : ThemeManager.borderColor
                                border.width: 2
                                color: memberRow.selected ? Theme.zaloBlue : "transparent"

                                ZIcon {
                                    visible: memberRow.selected
                                    anchors.centerIn: parent
                                    name: "check"
                                    size: 14
                                    color: "#FFFFFF"
                                }
                            }

                            ZAvatar {
                                size: 36
                                avatarUrl: memberRow.memberAvatar
                                name: memberRow.memberName
                            }

                            Text {
                                Layout.fillWidth: true
                                text: memberRow.memberName
                                textFormat: Text.PlainText
                                font.family: Theme.fontFamily
                                font.pixelSize: Theme.fontBody
                                color: ThemeManager.textColor
                                elide: Text.ElideRight
                            }
                        }

                        MouseArea {
                            id: itemMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onClicked: root.toggleMember(memberRow.memberId)
                        }
                    }
                }

                ZEmptyState {
                    objectName: "createGroupEmptyState"
                    visible: memberListView.count === 0
                    anchors.centerIn: parent
                    width: Math.min(parent.width - 32, 320)
                    iconName: (root.friendList && root.friendList.length === 0) ? "user_add" : "search"
                    title: (root.friendList && root.friendList.length === 0)
                           ? I18n.t("Chưa có bạn bè nào", "No friends yet")
                           : I18n.t("Không tìm thấy bạn bè phù hợp", "No matching friends")
                    subtitle: (root.friendList && root.friendList.length === 0)
                              ? I18n.t("Hãy kết bạn trước khi tạo nhóm.", "Add some friends before creating a group.") : ""
                }
            }

            Text {
                textFormat: Text.PlainText
                visible: root.resultMessage.length > 0
                Layout.fillWidth: true
                text: root.resultMessage
                font.family: Theme.fontFamily
                font.pixelSize: Theme.fontSmall
                color: root.resultOk ? Theme.onlineGreen : Theme.badgeRed
                wrapMode: Text.WordWrap
            }

            Rectangle {
                Layout.fillWidth: true
                Layout.preferredHeight: 1
                color: ThemeManager.borderColor
            }

            RowLayout {
                Layout.fillWidth: true
                spacing: 8

                Text {
                    textFormat: Text.PlainText
                    Layout.fillWidth: true
                    text: root.selectedCount >= root.minMembers
                          ? I18n.t("Đã chọn " + root.selectedCount + " bạn", root.selectedCount + " friends selected")
                          : I18n.t("Chọn ít nhất " + root.minMembers + " bạn", "Select at least " + root.minMembers + " friends")
                    font.family: Theme.fontFamily
                    font.pixelSize: Theme.fontSmall
                    color: ThemeManager.secondaryTextColor
                    elide: Text.ElideRight
                }

                Rectangle {
                    Layout.preferredWidth: cancelLabel.implicitWidth + 28
                    Layout.preferredHeight: 36
                    radius: 8
                    color: btnCancelMouse.containsMouse ? (ThemeManager.hoverColor) : ThemeManager.hoverClearColor
                    border.color: ThemeManager.borderColor
                    border.width: 1

                    Text {
                        id: cancelLabel
                        anchors.centerIn: parent
                        text: I18n.t("Hủy", "Cancel")
                        font.family: Theme.fontFamily
                        font.pixelSize: Theme.fontBody
                        color: ThemeManager.textColor
                    }

                    MouseArea {
                        id: btnCancelMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: root.closeModal()
                    }
                }

                Rectangle {
                    Layout.preferredWidth: submitLabel.implicitWidth + 28
                    Layout.preferredHeight: 36
                    radius: 8
                    color: root.canCreate ? (btnSubmitMouse.containsMouse ? Theme.zaloBlueHover : Theme.zaloBlue)
                                          : (ThemeManager.dividerColor)

                    Text {
                        textFormat: Text.PlainText
                        id: submitLabel
                        anchors.centerIn: parent
                        text: root.creating ? (root.addMode ? I18n.t("Đang thêm...", "Adding...") : I18n.t("Đang tạo...", "Creating..."))
                                             : (root.addMode ? I18n.t("Thêm", "Add") : I18n.t("Tạo nhóm", "Create group"))
                        font.family: Theme.fontFamily
                        font.pixelSize: Theme.fontBody
                        font.weight: Font.DemiBold
                        color: root.canCreate ? "#FFFFFF" : "#94A3B8"
                    }

                    MouseArea {
                        id: btnSubmitMouse
                        anchors.fill: parent
                        enabled: root.canCreate
                        hoverEnabled: true
                        cursorShape: root.canCreate ? Qt.PointingHandCursor : Qt.ArrowCursor
                        onClicked: root.submit()
                    }
                }
            }
        }
    }
}
