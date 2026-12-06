pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Templates as T
import QtQuick.Layouts
import Zalos

Rectangle {
    id: bar
    objectName: "inChatSearchBar"
    property real availableHeight: 0
    property list<string> hits: []
    property var hitDetails: []
    property int cursor: -1
    readonly property string focusId: bar.cursor >= 0 && bar.cursor < bar.hits.length ? bar.hits[bar.cursor] : ""
    readonly property bool resultsOpen: searchResultsPopup.visible
    signal hitRequested()
    signal closeRequested()

    function focusInput(): void {
        inChatSearchInput.forceActiveFocus();
        inChatSearchInput.selectAll();
    }

    function reset(): void {
        searchResultsPopup.close();
        inChatSearchInput.text = "";
        bar.hitDetails = [];
        bar.hits = [];
        bar.cursor = -1;
    }

    function closeResults(): void {
        searchResultsPopup.close();
    }

    function runSearch(): void {
        const pre = inChatSearchInput.preeditText;
        const pos = Math.max(0, Math.min(inChatSearchInput.cursorPosition, inChatSearchInput.text.length));
        const q = (pre && pre.length > 0)
                  ? inChatSearchInput.text.substring(0, pos) + pre + inChatSearchInput.text.substring(pos)
                  : inChatSearchInput.text;
        const details = ZaloClient.searchConversationHits(q);
        const ids = [];
        for (let i = 0; i < details.length; ++i) ids.push(details[i].msgId);
        bar.hitDetails = details;
        bar.hits = ids;
        bar.cursor = bar.hits.length > 0 ? bar.hits.length - 1 : -1;
        if (bar.hits.length === 0) searchResultsPopup.close();
        bar.hitRequested();
    }

    function searchHitDate(ts: real): string {
        if (ts < 946684800000) return "";
        const when = new Date(ts);
        return when.toDateString() === new Date().toDateString() ? Qt.formatTime(when, "HH:mm")
                                                                 : Qt.formatDate(when, "dd/MM/yy");
    }

    function openSearchHitAt(listIndex: int): void {
        const cursor = bar.hits.length - 1 - listIndex;
        if (cursor < 0 || cursor >= bar.hits.length) return;
        bar.cursor = cursor;
        searchResultsPopup.close();
        bar.hitRequested();
    }

    function stepSearch(delta: int): void {
        if (bar.hits.length === 0) return;
        bar.cursor = (bar.cursor + delta + bar.hits.length) % bar.hits.length;
        bar.hitRequested();
    }
    color: ThemeManager.surfaceColor

    Rectangle {
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        height: 1
        color: ThemeManager.borderColor
        z: 2
    }

    RowLayout {
        anchors.fill: parent
        anchors.leftMargin: Theme.dp(16)
        anchors.rightMargin: Theme.dp(16)
        spacing: Theme.dp(10)

        ZIcon { name: "search"; size: 16; color: Theme.zaloBlue }

        TextInput {
            id: inChatSearchInput
            ZEditMenu {
                id: inChatSearchInputEditMenu
                target: inChatSearchInput
            }
            TapHandler {
                acceptedButtons: Qt.RightButton

                enabled: !mainWindow.isMobile
                onTapped: (point) => inChatSearchInputEditMenu.openAt(point.position)
            }
            objectName: "inChatSearchInput"
            Layout.fillWidth: true
            color: ThemeManager.textColor
            font.family: Theme.fontFamily
            font.pixelSize: Theme.fontBody
            clip: true

            onTextChanged: searchDebounce.restart()
            onPreeditTextChanged: searchDebounce.restart()
            Keys.onReturnPressed: function(event) {
                event.accepted = true;
                Qt.inputMethod.commit();
                bar.stepSearch((event.modifiers & Qt.ShiftModifier) ? 1 : -1);
            }
            Keys.onEnterPressed: function(event) {
                event.accepted = true;
                Qt.inputMethod.commit();
                bar.stepSearch((event.modifiers & Qt.ShiftModifier) ? 1 : -1);
            }
            Keys.onEscapePressed: {
                if (searchResultsPopup.visible) searchResultsPopup.close();
                else bar.closeRequested();
            }
            Timer { id: searchDebounce; interval: 200; onTriggered: bar.runSearch() }

            Text {
                textFormat: Text.PlainText
                text: I18n.t("Tìm tin nhắn trong cuộc trò chuyện (không cần dấu)...",
                             "Search messages in this conversation...")
                color: ThemeManager.secondaryTextColor
                font.family: Theme.fontFamily
                font.pixelSize: Theme.fontBody
                visible: !inChatSearchInput.text && !inChatSearchInput.preeditText && !inChatSearchInput.activeFocus
                anchors.verticalCenter: parent.verticalCenter
            }
        }

        Text {
            textFormat: Text.PlainText
            visible: inChatSearchInput.text.trim().length > 0 || inChatSearchInput.preeditText.trim().length > 0
            text: bar.hits.length === 0
                  ? I18n.t("Không có kết quả trong tin đã tải", "No results in loaded messages")
                  : (bar.hits.length - bar.cursor) + "/" + bar.hits.length
            font.family: Theme.fontFamily
            font.pixelSize: Theme.fontCaption
            color: bar.hits.length === 0 ? ThemeManager.secondaryTextColor : Theme.zaloBlue
        }

        Repeater {
            model: [ { icon: "arrow_up", step: -1, vi: "Kết quả trước", en: "Previous result" },
                     { icon: "arrow_down", step: 1, vi: "Kết quả sau", en: "Next result" } ]
            Rectangle {
                id: searchStepBtn
                required property var modelData
                visible: bar.hits.length > 1
                width: Theme.dp(24)
                height: Theme.dp(24)
                radius: width / 2
                color: stepMouse.containsMouse ? ThemeManager.hoverColor : ThemeManager.hoverClearColor
                ZIcon { anchors.centerIn: parent; name: searchStepBtn.modelData.icon; size: 14; color: ThemeManager.secondaryTextColor }
                MouseArea {
                    id: stepMouse
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    onClicked: bar.stepSearch(searchStepBtn.modelData.step)
                    ZTip {
                        shown: stepMouse.containsMouse
                        openDelay: 400
                        text: I18n.t(searchStepBtn.modelData.vi, searchStepBtn.modelData.en)
                    }
                }
            }
        }

        ZIconButton {
            objectName: "searchResultsButton"
            visible: bar.hits.length > 0
            width: Theme.dp(24)
            height: Theme.dp(24)
            radius: width / 2
            iconName: "eye"
            iconSize: 16
            highlighted: searchResultsPopup.visible
            iconColor: searchResultsPopup.visible ? Theme.zaloBlue : ThemeManager.secondaryTextColor
            tooltip: searchResultsPopup.visible ? I18n.t("Ẩn danh sách kết quả", "Hide result list")
                                                : I18n.t("Xem danh sách kết quả", "Show result list")
            onClicked: {
                if (searchResultsPopup.visible) searchResultsPopup.close();
                else searchResultsPopup.open();
            }
        }

        ZIconButton {
            width: Theme.dp(24)
            height: Theme.dp(24)
            iconName: "close"
            iconSize: 14
            iconColor: ThemeManager.secondaryTextColor
            tooltip: I18n.t("Đóng", "Close")
            onClicked: bar.closeRequested()
        }
    }

    ZPopup {
        id: searchResultsPopup
        objectName: "searchResultsPopup"
        y: bar.height
        width: bar.width
        height: Math.min(resultsHeader.implicitHeight + searchResultsList.contentHeight + 12,
                         Math.max(160, bar.availableHeight * 0.55))
        padding: 0
        closePolicy: T.Popup.CloseOnEscape | T.Popup.CloseOnPressOutsideParent
        background: Rectangle {
            color: ThemeManager.surfaceColor
            border.color: ThemeManager.borderColor
            border.width: 1
        }
        onOpened: searchResultsList.positionViewAtIndex(Math.max(0, bar.hits.length - 1 - bar.cursor),
                                                         ListView.Contain)

        contentItem: ColumnLayout {
            spacing: 0

            Text {
                id: resultsHeader
                Layout.fillWidth: true
                Layout.leftMargin: 16
                Layout.rightMargin: 16
                Layout.topMargin: 8
                Layout.bottomMargin: 4
                text: I18n.t("%1 kết quả trong cuộc trò chuyện", "%1 results in this conversation").arg(bar.hits.length)
                font.family: Theme.fontFamily
                font.pixelSize: Theme.fontSmall
                font.weight: Font.DemiBold
                color: ThemeManager.secondaryTextColor
            }

            ListView {
                id: searchResultsList
                objectName: "searchResultsList"
                T.ScrollBar.vertical: ZScrollBar { policy: T.ScrollBar.AsNeeded }
                Layout.fillWidth: true
                Layout.fillHeight: true
                clip: true
                boundsBehavior: Flickable.StopAtBounds
                model: searchResultsPopup.visible ? bar.hitDetails.length : 0
                delegate: Rectangle {
                    id: resultRow
                    required property int index
                    readonly property var hit: bar.hitDetails[bar.hitDetails.length - 1 - resultRow.index] || ({})
                    readonly property bool current: bar.hits.length - 1 - bar.cursor === resultRow.index
                    width: ListView.view.width
                    height: Theme.dp(60)
                    color: resultRow.current ? ThemeManager.selectedColor
                           : (resultHover.hovered ? ThemeManager.hoverColor : ThemeManager.hoverClearColor)
                    HoverHandler { id: resultHover; cursorShape: Qt.PointingHandCursor }
                    TapHandler { onTapped: bar.openSearchHitAt(resultRow.index) }
                    SearchHitRow {
                        anchors.fill: parent
                        avatarUrl: resultRow.hit.avatar || ""
                        title: resultRow.hit.senderName || ""
                        subtitle: resultRow.hit.text || ""
                        dateText: bar.searchHitDate(resultRow.hit.ts || 0)
                    }
                }
            }
        }
    }
}
