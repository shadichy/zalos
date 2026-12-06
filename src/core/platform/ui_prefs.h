#pragma once

#include <QtQml/qqmlregistration.h>

#include <QObject>
#include <QString>
#include <QStringList>

namespace Zalos::Core::Platform {

class UiState : public QObject {
    Q_OBJECT
    QML_ANONYMOUS
    Q_PROPERTY(bool showSettingsModal READ showSettingsModal WRITE setShowSettingsModal NOTIFY settingsModalChanged FINAL)
    Q_PROPERTY(QString settingsInitialTab READ settingsInitialTab NOTIFY settingsModalChanged FINAL)
    Q_PROPERTY(bool showUserProfileModal READ showUserProfileModal WRITE setShowUserProfileModal NOTIFY userProfileModalChanged FINAL)
    Q_PROPERTY(bool showAddFriendModal READ showAddFriendModal WRITE setShowAddFriendModal NOTIFY addFriendModalChanged FINAL)
    Q_PROPERTY(bool showCreateGroupModal READ showCreateGroupModal WRITE setShowCreateGroupModal NOTIFY createGroupModalChanged FINAL)
    Q_PROPERTY(QString addMembersGroupId READ addMembersGroupId NOTIFY createGroupModalChanged FINAL)
    Q_PROPERTY(bool showConversationInfo READ showConversationInfo WRITE setShowConversationInfo NOTIFY conversationInfoChanged FINAL)
    Q_PROPERTY(bool showForwardModal READ showForwardModal WRITE setShowForwardModal NOTIFY forwardModalChanged FINAL)
    Q_PROPERTY(QString forwardSourceMsgId READ forwardSourceMsgId NOTIFY forwardModalChanged FINAL)
    Q_PROPERTY(QString forwardSourcePreview READ forwardSourcePreview NOTIFY forwardModalChanged FINAL)
    Q_PROPERTY(QString forwardMode READ forwardMode NOTIFY forwardModalChanged FINAL)
    Q_PROPERTY(QString forwardCardUid READ forwardCardUid NOTIFY forwardModalChanged FINAL)
    Q_PROPERTY(bool showCreatePollModal READ showCreatePollModal WRITE setShowCreatePollModal NOTIFY createPollModalChanged FINAL)
    Q_PROPERTY(bool showBusinessToolsModal READ showBusinessToolsModal WRITE setShowBusinessToolsModal NOTIFY businessToolsModalChanged FINAL)
    Q_PROPERTY(bool showBankAccountsModal READ showBankAccountsModal NOTIFY bankAccountsModalChanged FINAL)
    Q_PROPERTY(QString bankPrefillText READ bankPrefillText NOTIFY bankAccountsModalChanged FINAL)
    Q_PROPERTY(QString groupCallPickerId READ groupCallPickerId NOTIFY groupCallPickerChanged FINAL)

public:
    struct ForwardRequest {
        QString mode;
        QString sourceMsgId;
        QStringList sourceMsgIds;
        QString preview;
        QString cardUid;
    };

    explicit UiState(QObject* parent = nullptr);

    bool showSettingsModal() const { return m_showSettingsModal; }
    void setShowSettingsModal(bool show);
    QString settingsInitialTab() const { return m_settingsInitialTab; }
    void showSettings(const QString& initialTab);
    Q_INVOKABLE void closeSettings();

    bool showUserProfileModal() const { return m_showUserProfileModal; }
    void setShowUserProfileModal(bool show);

    bool showAddFriendModal() const { return m_showAddFriendModal; }
    void setShowAddFriendModal(bool show);
    Q_INVOKABLE void openAddFriend();
    Q_INVOKABLE void closeAddFriend();

    bool showCreateGroupModal() const { return m_showCreateGroupModal; }
    void setShowCreateGroupModal(bool show);
    Q_INVOKABLE void openCreateGroup();
    QString addMembersGroupId() const { return m_addMembersGroupId; }
    Q_INVOKABLE void openAddMembers(const QString& groupId);
    Q_INVOKABLE void closeCreateGroup();

    bool showConversationInfo() const { return m_showConversationInfo; }
    void setShowConversationInfo(bool show);
    Q_INVOKABLE void toggleConversationInfo();

    bool showForwardModal() const { return m_showForwardModal; }
    void setShowForwardModal(bool show);
    QString forwardSourceMsgId() const { return m_forward.sourceMsgId; }
    QStringList forwardSourceMsgIds() const { return m_forward.sourceMsgIds; }
    QString forwardSourcePreview() const { return m_forward.preview; }
    QString forwardMode() const { return m_forward.mode; }
    QString forwardCardUid() const { return m_forward.cardUid; }
    void openForward(ForwardRequest request);
    Q_INVOKABLE void closeForwardModal();

    bool showCreatePollModal() const { return m_showCreatePollModal; }
    void setShowCreatePollModal(bool show);
    Q_INVOKABLE void openCreatePollModal();
    Q_INVOKABLE void closeCreatePollModal();

    bool showBusinessToolsModal() const { return m_showBusinessToolsModal; }
    void setShowBusinessToolsModal(bool show);
    Q_INVOKABLE void closeBusinessTools();
    bool showBankAccountsModal() const { return m_showBankAccountsModal; }
    QString bankPrefillText() const { return m_bankPrefillText; }
    Q_INVOKABLE void openBankAccounts(const QString& prefillText = QString());
    Q_INVOKABLE void closeBankAccounts();

    QString groupCallPickerId() const { return m_groupCallPickerId; }
    Q_INVOKABLE void openGroupCallPicker(const QString& groupId);
    Q_INVOKABLE void closeGroupCallPicker();
    Q_INVOKABLE void requestLogoutConfirm();

    void reset();

signals:
    void settingsModalChanged();
    void userProfileModalChanged();
    void addFriendModalChanged();
    void createGroupModalChanged();
    void conversationInfoChanged();
    void forwardModalChanged();
    void createPollModalChanged();
    void businessToolsModalChanged();
    void bankAccountsModalChanged();
    void groupCallPickerChanged();
    void logoutConfirmRequested();

private:
    bool m_showSettingsModal{false};
    QString m_settingsInitialTab{QStringLiteral("appearance")};
    bool m_showUserProfileModal{false};
    bool m_showAddFriendModal{false};
    bool m_showCreateGroupModal{false};
    QString m_addMembersGroupId;
    bool m_showConversationInfo{false};
    bool m_showForwardModal{false};
    ForwardRequest m_forward{QStringLiteral("message"), {}, {}, {}, {}};
    bool m_showCreatePollModal{false};
    bool m_showBusinessToolsModal{false};
    bool m_showBankAccountsModal{false};
    QString m_bankPrefillText;
    QString m_groupCallPickerId;
};

}
