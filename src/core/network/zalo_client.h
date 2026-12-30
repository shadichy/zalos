#pragma once

#include <QtQml/qqmlregistration.h>

class QQmlEngine;
class QJSEngine;

#include <QCache>
#include <QElapsedTimer>
#include <QHash>
#include <QJsonArray>
#include <QJsonObject>
#include <QList>
#include <QObject>
#include <functional>
#include <QPointer>
#include <QSet>
#include <QString>
#include <QTimer>
#include <QVariantMap>
#include <memory>

#include "base/repeat_gate.h"
#include "models/conversation_model.h"
#include "models/message_model.h"
#include "models/contact_model.h"
#include "offline/offline_store.h"
#include "network/zalo_account_state.h"

Q_MOC_INCLUDE("call/call_bridge.h")
Q_MOC_INCLUDE("media/voice_playback.h")
Q_MOC_INCLUDE("media/voice_recorder.h")
Q_MOC_INCLUDE("models/cloud_items_model.h")
Q_MOC_INCLUDE("models/emoji_catalog.h")
Q_MOC_INCLUDE("models/message_search_model.h")
Q_MOC_INCLUDE("models/rich_composer.h")
Q_MOC_INCLUDE("network/app_preferences.h")
Q_MOC_INCLUDE("network/bank_accounts.h")
Q_MOC_INCLUDE("network/bank_cards.h")
Q_MOC_INCLUDE("network/bank_directory.h")
Q_MOC_INCLUDE("network/blocked_users.h")
Q_MOC_INCLUDE("network/business_tools.h")
Q_MOC_INCLUDE("network/composer_suggestions.h")
Q_MOC_INCLUDE("network/conversation_actions.h")
Q_MOC_INCLUDE("network/file_transfers.h")
Q_MOC_INCLUDE("network/friend_requests.h")
Q_MOC_INCLUDE("network/gif_library.h")
Q_MOC_INCLUDE("network/group_admin.h")
Q_MOC_INCLUDE("network/hidden_chats.h")
Q_MOC_INCLUDE("network/label_manager.h")
Q_MOC_INCLUDE("network/link_opener.h")
Q_MOC_INCLUDE("network/linked_devices.h")
Q_MOC_INCLUDE("network/media_saver.h")
Q_MOC_INCLUDE("network/message_removal.h")
Q_MOC_INCLUDE("network/message_translator.h")
Q_MOC_INCLUDE("network/people_finder.h")
Q_MOC_INCLUDE("network/pin_board.h")
Q_MOC_INCLUDE("network/poll_board.h")
Q_MOC_INCLUDE("network/presence.h")
Q_MOC_INCLUDE("network/qr_login.h")
Q_MOC_INCLUDE("network/quick_messages.h")
Q_MOC_INCLUDE("network/reaction_board.h")
Q_MOC_INCLUDE("network/read_state.h")
Q_MOC_INCLUDE("network/reminder_board.h")
Q_MOC_INCLUDE("network/server_settings.h")
Q_MOC_INCLUDE("network/shared_media.h")
Q_MOC_INCLUDE("network/sticker_store.h")
Q_MOC_INCLUDE("network/update_controller.h")
Q_MOC_INCLUDE("network/user_profile.h")
Q_MOC_INCLUDE("network/voice_transcriber.h")
Q_MOC_INCLUDE("network/zalo_api_client.h")
Q_MOC_INCLUDE("offline/data_transfer.h")
Q_MOC_INCLUDE("offline/media_archive.h")
Q_MOC_INCLUDE("platform/app_lock.h")
Q_MOC_INCLUDE("platform/autostart.h")
Q_MOC_INCLUDE("platform/render_settings.h")
Q_MOC_INCLUDE("platform/sound_preview.h")
Q_MOC_INCLUDE("platform/screenshot_service.h")
Q_MOC_INCLUDE("platform/shortcut_map.h")
Q_MOC_INCLUDE("platform/storage_manager.h")
Q_MOC_INCLUDE("platform/ui_state.h")
Q_MOC_INCLUDE("views/chat_controller_views.h")
Q_MOC_INCLUDE("views/chat_pin_views.h")
Q_MOC_INCLUDE("views/notification_center_views.h")
Q_MOC_INCLUDE("views/label_views.h")
Q_MOC_INCLUDE("views/social_views.h")

namespace Zalos::Core::Call { class CallBridge; }
namespace Zalos::Core::Media { class VoiceRecorder; class VoicePlayback; }
namespace Zalos::Core::Models { class PollView; class PollVoteDraft; class RichComposer; class MessageSearchModel; class CloudItemsModel; class EmojiCatalog; struct MessagePiece; }
namespace Zalos::Core::Offline { class MediaArchive; class DataTransfer; }
namespace Zalos::Core::Platform {
class DesktopNotifications; class SystemTrayController; class BackgroundPortal; class PrintPortal; class SoundEngine;
class SystemPowerMonitor;
class AppLock; class Autostart; class RenderSettings; class SoundPreview; class ShortcutMap; class StorageManager; class ScreenshotService; class UiState;
}
namespace Zalos::Core::Views {
class LabelRowsView; class ShortcutKeysView; class BankAccountListView; class QrCodeView;
class SocialViews; class SocialUserView; class PinDetailView; class ReminderDetailView;
class FileStateView; class ChatController; class NotificationCenterModel;
}
namespace Zalos::Core::Sync { class MobileHistorySync; }
namespace Zalos::Core::Network {

struct IncomingBatch;
class AppPreferences; class BankAccounts; class FileTransfers; class FriendRequests; class MediaSaver; class PollBoard; class GifLibrary; class LinkedDevices; class QuickMessages; class ReminderBoard; class ZaloApiClient;
class SessionService; class GroupAdmin; class LabelManager; class StickerStore; class PinBoard; class HiddenChats;
class BusinessTools; class BankDirectory; class MessageTranslator; class VoiceTranscriber; class UpdateController;
class BankCards; class ConversationActions; class Presence; class ServerSettings;
class PeopleFinder; class BlockedUsers; class ReadState; class HeldNotices; struct HeldNotice; class ReactionBoard; class MessageRemoval;
class SharedMedia; class UserProfile; class QrLogin; class LinkOpener; class ComposerSuggestions;
class ZaloSession;
struct ServiceHooks;
}


namespace Zalos::Core::Network {


class ZaloClient : public QObject, private AccountState {
    Q_OBJECT

    Q_PROPERTY(Zalos::Core::Network::ZaloApiClient* apiClient READ apiClient CONSTANT FINAL)
    Q_PROPERTY(Zalos::Core::Call::CallBridge* calls READ calls CONSTANT FINAL)
    Q_PROPERTY(Zalos::Core::Media::VoiceRecorder* voiceRecorder READ voiceRecorder CONSTANT FINAL)
    Q_PROPERTY(Zalos::Core::Platform::ShortcutMap* shortcuts READ shortcuts CONSTANT FINAL)
    Q_PROPERTY(Zalos::Core::Platform::AppLock* appLock READ appLock CONSTANT FINAL)
    Q_PROPERTY(Zalos::Core::Platform::StorageManager* storage READ storage CONSTANT FINAL)
    Q_PROPERTY(Zalos::Core::Offline::MediaArchive* mediaArchive READ mediaArchive CONSTANT FINAL)
    Q_PROPERTY(Zalos::Core::Offline::DataTransfer* dataTransfer READ dataTransfer CONSTANT FINAL)
    Q_PROPERTY(Zalos::Core::Network::GroupAdmin* groupAdmin READ groupAdmin CONSTANT FINAL)
    Q_PROPERTY(Zalos::Core::Network::LabelManager* labels READ labels CONSTANT FINAL)
    Q_PROPERTY(Zalos::Core::Views::LabelRowsView* labelRows READ labelRows CONSTANT FINAL)
    Q_PROPERTY(Zalos::Core::Views::ShortcutKeysView* screenshotShortcut READ screenshotShortcut CONSTANT FINAL)
    Q_PROPERTY(Zalos::Core::Views::ShortcutKeysView* chatSearchShortcut READ chatSearchShortcut CONSTANT FINAL)
    Q_PROPERTY(Zalos::Core::Views::SocialViews* social READ social CONSTANT FINAL)
    Q_PROPERTY(Zalos::Core::Platform::UiState* ui READ ui CONSTANT FINAL)
    Q_PROPERTY(Zalos::Core::Platform::ScreenshotService* screenshot READ screenshot CONSTANT FINAL)
    Q_PROPERTY(Zalos::Core::Network::BusinessTools* business READ business CONSTANT FINAL)
    Q_PROPERTY(Zalos::Core::Network::BankDirectory* bankDirectory READ bankDirectory CONSTANT FINAL)
    Q_PROPERTY(Zalos::Core::Network::MessageTranslator* translator READ translator CONSTANT FINAL)
    Q_PROPERTY(Zalos::Core::Network::VoiceTranscriber* voiceTranscriber READ voiceTranscriber CONSTANT FINAL)
    Q_PROPERTY(Zalos::Core::Network::StickerStore* stickers READ stickers CONSTANT FINAL)
    Q_PROPERTY(Zalos::Core::Models::EmojiCatalog* emojis READ emojis CONSTANT FINAL)
    Q_PROPERTY(Zalos::Core::Network::PinBoard* pins READ pins CONSTANT FINAL)
    Q_PROPERTY(Zalos::Core::Models::MessageSearchModel* messageSearch READ messageSearch CONSTANT FINAL)
    Q_PROPERTY(Zalos::Core::Models::MessageSearchModel* peopleSearch READ peopleSearch CONSTANT FINAL)
    Q_PROPERTY(Zalos::Core::Models::MessageSearchModel* hiddenSearch READ hiddenSearch CONSTANT FINAL)
    Q_PROPERTY(Zalos::Core::Models::CloudItemsModel* cloudItems READ cloudItems CONSTANT FINAL)
    Q_PROPERTY(Zalos::Core::Network::PeopleFinder* people READ people CONSTANT FINAL)
    Q_PROPERTY(Zalos::Core::Network::BlockedUsers* blockList READ blockList CONSTANT FINAL)
    Q_PROPERTY(Zalos::Core::Network::HiddenChats* hiddenChats READ hiddenChats CONSTANT FINAL)
    Q_PROPERTY(Zalos::Core::Models::RichComposer* composer READ composer CONSTANT FINAL)
    Q_PROPERTY(Zalos::Core::Views::ChatController* chatController READ chatController CONSTANT FINAL)
    Q_PROPERTY(Zalos::Core::Network::AppPreferences* settings READ settings CONSTANT FINAL)
    Q_PROPERTY(Zalos::Core::Platform::RenderSettings* render READ render CONSTANT FINAL)
    Q_PROPERTY(Zalos::Core::Platform::SoundPreview* soundPreview READ soundPreview CONSTANT FINAL)
    Q_PROPERTY(Zalos::Core::Platform::Autostart* autostart READ autostart CONSTANT FINAL)
    Q_PROPERTY(Zalos::Core::Network::LinkedDevices* devices READ devices CONSTANT FINAL)
    Q_PROPERTY(Zalos::Core::Network::GifLibrary* gifs READ gifs CONSTANT FINAL)
    Q_PROPERTY(Zalos::Core::Network::ReminderBoard* reminderBoard READ reminderBoard CONSTANT FINAL)
    Q_PROPERTY(Zalos::Core::Network::FriendRequests* friendRequests READ friendRequests CONSTANT FINAL)
    Q_PROPERTY(Zalos::Core::Network::BankAccounts* bankAccounts READ bankAccounts CONSTANT FINAL)
    Q_PROPERTY(Zalos::Core::Network::BankCards* bankCards READ bankCards CONSTANT FINAL)
    Q_PROPERTY(Zalos::Core::Network::ConversationActions* conversationActions READ conversationActions CONSTANT FINAL)
    Q_PROPERTY(Zalos::Core::Network::Presence* presence READ presence CONSTANT FINAL)
    Q_PROPERTY(Zalos::Core::Network::ServerSettings* serverSettings READ serverSettings CONSTANT FINAL)
    Q_PROPERTY(Zalos::Core::Network::PollBoard* polls READ polls CONSTANT FINAL)
    Q_PROPERTY(Zalos::Core::Network::ReadState* readState READ readState CONSTANT FINAL)
    Q_PROPERTY(Zalos::Core::Network::FileTransfers* files READ files CONSTANT FINAL)
    Q_PROPERTY(Zalos::Core::Network::SharedMedia* sharedMedia READ sharedMedia CONSTANT FINAL)
    Q_PROPERTY(Zalos::Core::Network::MediaSaver* mediaSaver READ mediaSaver CONSTANT FINAL)
    Q_PROPERTY(bool showSyncPrompt READ showSyncPrompt NOTIFY syncPromptChanged FINAL)

    Q_PROPERTY(bool isLoggedIn READ isLoggedIn NOTIFY loginStateChanged FINAL)
    Q_PROPERTY(bool isRestoringSession READ isRestoringSession NOTIFY restoringSessionChanged FINAL)
    Q_PROPERTY(QString currentUserName READ currentUserName NOTIFY userProfileChanged FINAL)
    Q_PROPERTY(QString myUid READ myUid NOTIFY userProfileChanged FINAL)
    Q_PROPERTY(QString currentUserAvatar READ currentUserAvatar NOTIFY userProfileChanged FINAL)
    Q_PROPERTY(bool isOfflineMode READ isOfflineMode NOTIFY offlineModeChanged FINAL)
    Q_PROPERTY(bool isLoggingIn READ isLoggingIn NOTIFY loginStateChanged FINAL)
    Q_PROPERTY(bool hasLoginError READ hasLoginError NOTIFY loginStatusChanged FINAL)
    Q_PROPERTY(QString loginStatusMessage READ loginStatusMessage NOTIFY loginStatusChanged FINAL)
    Q_PROPERTY(Zalos::Core::Network::QrLogin* qrLogin READ qrLogin CONSTANT FINAL)

    Q_PROPERTY(QString currentConversationId READ currentConversationId NOTIFY currentConversationChanged FINAL)
    Q_PROPERTY(QString currentConversationName READ currentConversationName NOTIFY currentConversationDetailsChanged FINAL)
    Q_PROPERTY(QString currentConversationAvatar READ currentConversationAvatar NOTIFY currentConversationDetailsChanged FINAL)
    Q_PROPERTY(bool currentConversationIsGroup READ currentConversationIsGroup NOTIFY currentConversationDetailsChanged FINAL)
    Q_PROPERTY(bool currentConversationIsCloud READ currentConversationIsCloud NOTIFY currentConversationDetailsChanged FINAL)
    Q_PROPERTY(bool currentConversationIsOfficial READ currentConversationIsOfficial NOTIFY currentConversationDetailsChanged FINAL)
    Q_PROPERTY(bool currentConversationIsDeleted READ currentConversationIsDeleted NOTIFY currentConversationDetailsChanged FINAL)
    Q_PROPERTY(bool currentConversationCanCall READ currentConversationCanCall NOTIFY currentConversationDetailsChanged FINAL)
    Q_PROPERTY(bool currentConversationCanCreateGroup READ currentConversationCanCreateGroup NOTIFY currentConversationDetailsChanged FINAL)
    Q_PROPERTY(bool currentConversationCanShareContact READ currentConversationCanShareContact NOTIFY currentConversationDetailsChanged FINAL)
    Q_PROPERTY(QString composerLockReason READ composerLockReason NOTIFY composerStateChanged FINAL)
    Q_PROPERTY(bool composerLockDeletable READ composerLockDeletable NOTIFY composerStateChanged FINAL)
    Q_PROPERTY(int currentConversationMemberCount READ currentConversationMemberCount NOTIFY currentConversationDetailsChanged FINAL)
    Q_PROPERTY(int currentGroupPendingCount READ currentGroupPendingCount NOTIFY currentGroupPendingCountChanged FINAL)
    Q_PROPERTY(bool currentConversationPinned READ currentConversationPinned NOTIFY currentConversationFlagsChanged FINAL)
    Q_PROPERTY(bool currentConversationMuted READ currentConversationMuted NOTIFY currentConversationFlagsChanged FINAL)
    Q_PROPERTY(bool currentConversationIsOnline READ currentConversationIsOnline NOTIFY conversationStatusChanged FINAL)
    Q_PROPERTY(bool isLoadingHistory READ isLoadingHistory NOTIFY historyLoadingChanged FINAL)
    Q_PROPERTY(bool isSyncing READ isSyncing NOTIFY syncStateChanged FINAL)
    Q_PROPERTY(QString myCloudId READ myCloudId NOTIFY userProfileChanged FINAL)
    Q_PROPERTY(QString myCloudAvatar READ myCloudAvatar NOTIFY userProfileChanged FINAL)
    Q_PROPERTY(QString currentConversationStatus READ currentConversationStatus NOTIFY conversationStatusChanged FINAL)
    Q_PROPERTY(bool currentConversationIsTyping READ currentConversationIsTyping NOTIFY conversationStatusChanged FINAL)
    Q_PROPERTY(bool currentConversationHasPresence READ currentConversationHasPresence NOTIFY conversationStatusChanged FINAL)
    Q_PROPERTY(bool isConnected READ isConnected NOTIFY connectionStateChanged FINAL)
    Q_PROPERTY(bool connectionPaused READ connectionPaused NOTIFY connectionPausedChanged FINAL)
    Q_PROPERTY(QStringList currentMentionIds READ currentMentionIds NOTIFY currentMentionsChanged FINAL)
    Q_PROPERTY(Zalos::Core::Network::MessageRemoval* removal READ removal CONSTANT FINAL)
    Q_PROPERTY(int composerUrgency READ composerUrgency WRITE setComposerUrgency NOTIFY composerUrgencyChanged FINAL)
    Q_PROPERTY(int imageRetryRevision READ imageRetryRevision NOTIFY imageRetryRequested FINAL)
    Q_PROPERTY(int brokenMediaRevision READ brokenMediaRevision NOTIFY brokenMediaChanged FINAL)
    Q_PROPERTY(int stickerRevision READ stickerRevision NOTIFY stickerRevisionChanged FINAL)
    Q_PROPERTY(Zalos::Core::Models::ConversationModel* conversationModel READ conversationModel CONSTANT FINAL)
    Q_PROPERTY(Zalos::Core::Models::MessageModel* messageModel READ messageModel CONSTANT FINAL)
    Q_PROPERTY(Zalos::Core::Models::ContactModel* contactModel READ contactModel CONSTANT FINAL)
    Q_PROPERTY(QString appLanguage READ appLanguage WRITE setAppLanguage NOTIFY appLanguageChanged FINAL)

    Q_PROPERTY(QString currentNavigationTab READ currentNavigationTab WRITE setCurrentNavigationTab NOTIFY navigationTabChanged FINAL)

    Q_PROPERTY(Zalos::Core::Network::UserProfile* profile READ profile CONSTANT FINAL)
    Q_PROPERTY(Zalos::Core::Network::LinkOpener* links READ links CONSTANT FINAL)
    Q_PROPERTY(Zalos::Core::Network::ComposerSuggestions* suggestions READ suggestions CONSTANT FINAL)
    Q_PROPERTY(bool currentConversationBlocked READ currentConversationBlocked NOTIFY composerStateChanged FINAL)

    Q_PROPERTY(int mobileSyncState READ mobileSyncState NOTIFY mobileSyncStateChanged FINAL)
    Q_PROPERTY(QString mobileSyncStatus READ mobileSyncStatus NOTIFY mobileSyncStateChanged FINAL)
    Q_PROPERTY(int mobileSyncProgress READ mobileSyncProgress NOTIFY mobileSyncProgressChanged FINAL)

    Q_PROPERTY(QVariantMap replyTarget READ replyTarget NOTIFY replyTargetChanged FINAL)
    Q_PROPERTY(QVariantList scheduledMessages READ scheduledMessages NOTIFY scheduledMessagesChanged FINAL)
    Q_PROPERTY(bool historyExhausted READ historyExhausted NOTIFY historyLoadingChanged FINAL)
    Q_PROPERTY(Zalos::Core::Network::ReactionBoard* reactionBoard READ reactionBoard CONSTANT FINAL)
    Q_PROPERTY(Zalos::Core::Views::NotificationCenterModel* notificationCenter READ notificationCenter CONSTANT FINAL)
    Q_PROPERTY(QString currentConversationBackground READ currentConversationBackground NOTIFY currentConversationBackgroundChanged FINAL)
    Q_PROPERTY(QString callBackgroundAvatar READ callBackgroundAvatar NOTIFY callBackgroundAvatarChanged FINAL)
    Q_PROPERTY(QString currentDeviceSummary READ currentDeviceSummary CONSTANT FINAL)
    Q_PROPERTY(QString composerSendHint READ composerSendHint NOTIFY composerSendHintChanged FINAL)
    Q_PROPERTY(QString appVersion READ appVersion CONSTANT FINAL)
    Q_PROPERTY(QString qtRuntimeVersion READ qtRuntimeVersion CONSTANT FINAL)
    Q_PROPERTY(QString rendererBackend READ rendererBackend NOTIFY appLanguageChanged FINAL)
    Q_PROPERTY(bool multimediaAvailable READ multimediaAvailable CONSTANT FINAL)
    Q_PROPERTY(QString platformName READ platformName CONSTANT FINAL)
    Q_PROPERTY(Zalos::Core::Network::UpdateController* updates READ updates CONSTANT FINAL)
    Q_PROPERTY(bool trayAvailable READ trayAvailable NOTIFY trayAvailableChanged FINAL)
    Q_PROPERTY(bool launchHidden READ launchHidden CONSTANT FINAL)



    Q_PROPERTY(Zalos::Core::Network::QuickMessages* quickMessages READ quickMessages CONSTANT FINAL)
    Q_PROPERTY(Zalos::Core::Media::VoicePlayback* voicePlayback READ voicePlayback CONSTANT FINAL)

    Q_PROPERTY(bool kikiAvailable READ kikiAvailable NOTIFY kikiStateChanged FINAL)
    Q_PROPERTY(QString kikiState READ kikiState NOTIFY kikiStateChanged FINAL)

    Q_PROPERTY(Zalos::Core::Views::ReminderDetailView* reminderDetail READ reminderDetail CONSTANT FINAL)

public:
    static inline ZaloClient* s_instance = nullptr;
    explicit ZaloClient(QObject* parent = nullptr);

    bool isLoggedIn() const { return m_isLoggedIn; }
    bool isRestoringSession() const { return m_restoringSession; }
    QString currentUserName() const { return m_userName; }
    QString currentUserAvatar() const { return m_userAvatar; }
    bool isOfflineMode() const { return m_isOfflineMode; }
    bool isLoggingIn() const { return m_isLoggingIn; }
    bool hasLoginError() const { return m_hasLoginError; }
    QString loginStatusMessage() const { return m_loginStatusMessage; }
    QrLogin* qrLogin() const { return m_qrLogin; }

    QString currentConversationId() const { return m_currentConvId; }
    QString currentConversationName() const { return m_currentConvName; }
    QString currentConversationAvatar() const { return m_currentConvAvatar; }
    QString currentConversationBackground() const;
    QString callBackgroundAvatar() const;
    QString fullAvatarOf(const QString& userId) const;
    void requestFullAvatar(const QString& userId);
    bool currentConversationIsGroup() const;
    bool currentConversationIsCloud() const;
    bool currentConversationIsOfficial() const;
    bool currentConversationIsDeleted() const;
    bool currentConversationCanCall() const;
    bool currentConversationCanCreateGroup() const;
    bool currentConversationCanShareContact() const;
    bool isOfficialOrSystemAccount(const QString& id, const QString& name) const;
    QString composerLockReason() const;
    QString composerLockReasonFor(const QString& convId) const;
    bool composerLockDeletable() const { return m_readOnlyThreads.contains(m_currentConvId); }
    int strangerRank() const { return m_strangerRanks.value(m_currentConvId).rank; }
    bool isThreadReadOnly(const QString& id) const { return m_readOnlyThreads.contains(id); }
    int currentConversationMemberCount() const;
    int currentGroupPendingCount() const;
    bool currentConversationPinned() const;
    bool currentConversationMuted() const;
    bool currentConversationIsOnline() const;
    bool isLoadingHistory() const { return m_loadingHistory; }
    bool isSyncing() const { return m_syncing; }
    QString myCloudId() const;
    QString myCloudAvatar() const;
    QString currentConversationStatus() const;
    bool currentConversationIsTyping() const;
    bool currentConversationHasPresence() const;
    Call::CallBridge* calls() const { return m_calls; }
    Media::VoiceRecorder* voiceRecorder() const { return m_voiceRecorder; }
    Platform::ShortcutMap* shortcuts() const { return m_shortcuts; }
    Platform::AppLock* appLock() const { return m_appLock; }
    Platform::StorageManager* storage() const { return m_storage; }
    Offline::MediaArchive* mediaArchive() const { return m_mediaArchive; }
    Offline::DataTransfer* dataTransfer() const { return m_dataTransfer; }
    GroupAdmin* groupAdmin() const { return m_groupAdmin; }
    LabelManager* labels() const { return m_labelManager; }
    Zalos::Core::Views::LabelRowsView* labelRows() const { return m_labelRows; }
    Zalos::Core::Views::ShortcutKeysView* screenshotShortcut() const { return m_screenshotShortcut; }
    Zalos::Core::Views::ShortcutKeysView* chatSearchShortcut() const { return m_chatSearchShortcut; }
    Zalos::Core::Views::SocialViews* social() const { return m_social; }
    Platform::UiState* ui() const { return m_ui; }
    Platform::ScreenshotService* screenshot() const { return m_screenshot; }
    BusinessTools* business() const { return m_business; }
    StickerStore* stickers() const { return m_stickerStore; }
    Models::EmojiCatalog* emojis() const { return m_emojiCatalog; }
    PinBoard* pins() const { return m_pinBoard; }
    Models::MessageSearchModel* messageSearch() const { return m_messageSearch; }
    Models::MessageSearchModel* peopleSearch() const { return m_peopleSearch; }
    Models::MessageSearchModel* hiddenSearch() const { return m_hiddenSearch; }
    Models::CloudItemsModel* cloudItems() const { return m_cloudItems; }
    HiddenChats* hiddenChats() const { return m_hiddenChats; }
    static bool isReparsedOnLoad(const QString& msgType);
    Offline::ZaloOfflineStore::ArchivedFn archivedUrl() const;
    static bool storeOnlyIngest(bool resident, bool cacheUsable, bool phoneImport);
    QString myUid() const { return m_myUid; }
    Models::RichComposer* composer() const { return m_composer; }
    Zalos::Core::Views::ChatController* chatController() const { return m_chatController; }
    AppPreferences* settings() const { return m_settings; }
    Platform::RenderSettings* render() const { return m_render; }
    Platform::SoundPreview* soundPreview() const { return m_soundPreview; }
    Platform::Autostart* autostart() const { return m_autostart; }
    LinkedDevices* devices() const { return m_devices; }
    GifLibrary* gifs() const { return m_gifs; }
    ReminderBoard* reminderBoard() const { return m_reminderBoard; }
    FriendRequests* friendRequests() const { return m_friendRequests; }
    BankAccounts* bankAccounts() const { return m_bankAccounts; }
    BankCards* bankCards() const { return m_bankCards; }
    ConversationActions* conversationActions() const { return m_conversationActions; }
    Presence* presence() const { return m_presence; }
    ServerSettings* serverSettings() const { return m_serverSettings; }
    PollBoard* polls() const { return m_polls; }
    FileTransfers* files() const { return m_files; }
    MediaSaver* mediaSaver() const { return m_mediaSaver; }
    bool showSyncPrompt() const { return m_showSyncPrompt; }
    Q_INVOKABLE void acceptSyncPrompt();
    Q_INVOKABLE void dismissSyncPrompt(bool permanently);
    bool shouldOfferMobileSync() const;
    void maybeOfferMobileSync();
    Q_INVOKABLE void selectAdjacentConversation(int delta);
    Q_INVOKABLE void openPinnedConversation(int n);
    void sendVoiceMessage(const QString& convId, const QString& filePath, int durationMs);
    Q_INVOKABLE void startVoiceCall();
    Q_INVOKABLE void startVideoCall();
    Q_INVOKABLE void startCallWithUser(const QString& userId, const QString& name, const QString& avatar, bool isVideo);
    void startGroupCall(bool isVideo = false);
    Q_INVOKABLE void startGroupCallWith(const QString& groupId, const QStringList& memberIds);
    bool isConnected() const { return m_isConnected; }

    Models::ConversationModel* conversationModel() const { return m_conversationModel; }
    Models::MessageModel* messageModel() const { return m_messageModel; }
    Models::ContactModel* contactModel() const { return m_contactModel; }

    QString appLanguage() const { return m_appLanguage; }
    Q_INVOKABLE void setAppLanguage(const QString& lang);

    Q_INVOKABLE void openConversationWithContact(const QString& id, const QString& name, const QString& avatarUrl);
    Q_INVOKABLE void openContactAtRow(int row);
    Q_INVOKABLE void openConversationAtRow(int row);
    Offline::ZaloOfflineStore* offlineStore() const { return m_offlineStore; }
    ZaloApiClient* apiClient() const { return m_apiClient; }



    UserProfile* profile() const { return m_profile; }
    LinkOpener* links() const { return m_links; }
    ComposerSuggestions* suggestions() const { return m_suggestions; }
    static bool isOfficialAccountForTesting(const QJsonObject& user);
    bool isOfficialIdForTesting(const QString& id) const { return m_officialIds.contains(id); }
    bool currentConversationBlocked() const;
    void noteAccountFlagsForTesting(const QString& uid, const QJsonObject& profile) { noteAccountFlags(uid, profile); }
    int residentThreadCountForTesting() const { return int(m_residentThreads.size()); }
    int groupMembersCacheCountForTesting() const { return int(m_groupMembersCache.count()); }
    bool groupMembersCachedForTesting(const QString& groupId) const { return m_groupMembersCache.contains(groupId); }
    int rawMessageCountForTesting() const { return int(m_rawMessages.size()); }
    bool hasRawMessageForTesting(const QString& msgId) const { return m_rawMessages.contains(msgId); }
    void insertRawMessageForTesting(const QString& convId, const QString& msgId, const QJsonObject& raw) {
        m_messageThread.insert(msgId, convId);
        m_rawMessages.insert(msgId, raw);
    }
    void trimMessageCachesForTesting() { trimMessageCaches(); }
    void trimMemoryForBackground();
    void trimIdleCaches();
    void resyncAfterReconnectForTesting() { resyncAfterReconnect(); }
    Q_INVOKABLE void requestMemoryTrim();
    void setWindowVisible(bool visible);
    void setWindowViewing(bool viewing);
    bool windowViewingForTesting() const { return m_windowViewing; }
#ifdef ZALOS_PLATFORM_ANDROID
    // The Qt window stays "visible" while the activity is backgrounded;
    // the Android activity state decides whether the user can actually see
    // messages (so they count as read / get Seen receipts).
    bool windowEffectivelyVisible() const;
#endif




    Q_INVOKABLE void openForwardModal(const QString& msgId, const QString& previewText = QString());
    Q_INVOKABLE void openShareModal(const QString& msgId, const QString& previewText = QString());
    Q_INVOKABLE void shareMessage(const QString& targetThreadId, const QString& msgId);
    Q_INVOKABLE void openShareCard(const QString& userId, const QString& name);
    Q_INVOKABLE void openSendCardPicker();
    Q_INVOKABLE QVariantList friendsForCard(const QString& query = QString(), const QString& excludeGroupId = QString()) const;
    Q_INVOKABLE QVariantList conversationsForForward() const;
    Q_INVOKABLE void forwardMessage(const QString& targetThreadId, const QString& msgId);


    QString groupDescription(const QString& groupId) const { return m_groupDescs.value(groupId); }

    Q_INVOKABLE bool pasteClipboardToDraft();
    Q_INVOKABLE QVariantList takePendingDraftAttachments();
    Q_INVOKABLE void parkDraftAttachments(const QString& convId, const QVariantList& rows);
    Q_INVOKABLE QVariantList takeParkedAttachments(const QString& convId);
    Q_INVOKABLE QVariantMap fileInfoForUrl(const QString& fileUrlOrPath);
    Q_INVOKABLE QVariantList fileInfosForUrls(const QVariantList& fileUrls);

    Q_INVOKABLE void pinMessage(const QString& msgId);
    Q_INVOKABLE void unpinMessage();

    Q_INVOKABLE void changeFriendAlias(const QString& friendId, const QString& newAlias);
    Q_INVOKABLE void sendContactCard(const QString& targetThreadId, const QString& contactId, const QString& contactName, const QString& phone = QString());

    int mobileSyncState() const { return m_mobileSyncState; }
    QString mobileSyncStatus() const { return m_mobileSyncStatus; }
    int mobileSyncProgress() const { return m_mobileSyncProgress; }
    Q_INVOKABLE void requestMobileSync();
    Q_INVOKABLE void cancelMobileSync();

    QString currentNavigationTab() const { return m_currentNavigationTab; }
    Q_INVOKABLE void setCurrentNavigationTab(const QString& tab);

    Q_INVOKABLE void openFriendRequests();
    ReactionBoard* reactionBoard() const { return m_reactionBoard; }

    static constexpr int kMaxScrollAnchors = 30;
    QVariantMap replyTarget() const { return m_replyTarget; }
    QVariantList scheduledMessages() const;
    bool historyExhausted() const { return m_historyExhausted.contains(m_currentConvId); }
    Zalos::Core::Views::NotificationCenterModel* notificationCenter() const { return m_notificationCenter; }


    QString currentDeviceSummary() const;
    QString composerSendHint() const;
    void showRendererFallbackNotice(const QString& kind);
    Q_INVOKABLE void restartApp();
    // Android: finish the activity (an accepted window close does not end the
    // Qt activity on Android, so the back handler quits explicitly).
    Q_INVOKABLE void quitApp();

    QString appVersion() const;
    QString qtRuntimeVersion() const;
    QString rendererBackend() const;
    bool multimediaAvailable() const;
    QString platformName() const;

    UpdateController* updates() const { return m_updates; }
    bool trayAvailable() const;
    bool launchHidden() const { return m_launchHidden; }
    void setLaunchHidden(bool hidden) {
        m_launchHidden = hidden;
        if (hidden) m_trayWasAvailable = true;
    }










    Q_INVOKABLE void syncFromBrowserSession();
    Q_INVOKABLE void clearLoginError();
    Q_INVOKABLE void logout(bool clearMedia = false);
    Q_INVOKABLE void forgetPasscodeAndLogout();

    int applyCorrectedSenders(const QHash<QString, QString>& senders);
    QJsonArray withoutServerCopies(const QJsonArray& messages, bool isGroup, int* dropped);
    void applyAliasesForTesting(const QHash<QString, QString>& aliases) { applyAliases(aliases); }
    void applyGroupInfoForTesting(const QJsonObject& gridInfoMap) { applyGroupInfo(gridInfoMap); }
    bool isCacheMergePendingForTesting(const QString& convId) const { return m_cacheMergeWaiters.contains(convId); }
    Models::MessageItem toMessageItemForTesting(const QJsonObject& msg, bool isGroup) const {
        QString thread, preview;
        return toMessageItem(msg, isGroup, &thread, &preview);
    }
    QHash<QString, QJsonArray> deliveredCandidatesForTesting(const QJsonArray& msgs, bool isGroup) const {
        return deliveredCandidates(msgs, isGroup);
    }
    void setMyUidForTesting(const QString& uid) { m_myUid = uid; }
    void setMobileSyncStateForTesting(int state, const QString& status, int progress) { setMobileSyncState(state, status, progress); }
    void setHiddenThreadsForTesting(const QSet<QString>& ids);
    void setHiddenPinHashForTesting(const QString& hash);
    void handleGroupControlForTesting(const QString& act, const QJsonObject& data) { handleGroupControl(act, data); }
    void setReminderWaitForTesting(int ms) { m_reminderWaitMs = ms; }
    void reloadReadOnlyForTesting() { loadReadOnlyThreads(); }
    void setFriendsForTesting(const QSet<QString>& ids) { m_friendIds = ids; m_friendsKnown = true; syncFriendContext(); }
    QString friendlyErrorForTesting(const QString& error, int code) const { return friendlyError(error, code); }
    void purgeExpiredForTesting() { purgeExpiredMessages(); }
    void setUserForTesting(const QString& uid, const QString& name, const QString& avatar) {
        m_users[uid] = {name, avatar, 0};
        m_messageModel->refreshSenders();
    }
    void setGroupForTesting(const QString& gid, const QString& name, const QString& avatar) {
        m_groups[gid] = {name, avatar, 0};
        m_groupIds.insert(gid);
    }
    bool isUserLookupPendingForTesting(const QString& uid) const { return m_pendingUserLookups.contains(uid); }
    void handleSyncControlForTesting(const QString& actType, const QString& act, const QJsonValue& data, bool replayed = false) {
        handleSyncControl(actType, act, data, replayed);
    }
    Platform::DesktopNotifications* notificationsForTesting() const { return m_notifications; }
    HeldNotices* heldNoticesForTesting() const { return m_heldNotices; }
    void reloadDraftsForTesting() { loadDrafts(); }
    void resolveUnknownUsersForTesting() { resolveUnknownUsers(); }
    Sync::MobileHistorySync* historySyncForTesting() const { return m_historySync; }
    bool openOfflineCacheForTesting(const QString& uid) {
        m_cachedUid = uid;
        return loadOfflineCache();
    }
    bool historyRequestedForTesting(const QString& convId) const { return m_historyLoaded.contains(convId); }
    void ingestPreloadForTesting(const QJsonObject& response) { ingestPreloadedThreads(response); }
    void setLoggedInForTesting(bool loggedIn) {
        m_isLoggedIn = loggedIn;
        m_restoringSession = false;
        emit restoringSessionChanged();
        emit loginStateChanged();
    }

    Q_INVOKABLE QVariantList groupMembers(const QString& groupId);
    QString myGroupRole(const QString& groupId) const;
    Q_INVOKABLE void sendMessageWithMentions(const QString& text, const QVariantList& mentions);
    bool sendComposedMessage(const QString& text, const QVariantList& mentions, const QVariantList& styles);
    bool fitsPhotoCaption(const QString& text, const QVariantList& styles) const;
    QuickMessages* quickMessages() const { return m_quickMessages; }

    bool kikiAvailable() const;
    QString kikiUrl() const;
    QString kikiState() const { return m_kikiState; }
    Q_INVOKABLE void openKiki();

    Zalos::Core::Views::ReminderDetailView* reminderDetail() const { return m_reminderDetailView; }
    Media::VoicePlayback* voicePlayback() const { return m_voicePlayback; }

    Q_INVOKABLE void openWelcomeScreen();
    Q_INVOKABLE void selectConversation(const QString& id, const QString& name, const QString& avatar);
    void setDraft(const QString& convId, const QString& text);
    void setDraftWithMentions(const QString& convId, const QString& text, const QVariantList& mentions);
    Q_INVOKABLE void saveComposerDraft(const QString& convId, const QString& text);
    Q_INVOKABLE void restoreDraftMentions(const QString& convId);
    QVariantList currentMembersOnly(const QString& convId, const QVariantList& mentions) const;
    Q_INVOKABLE QString draftFor(const QString& convId) const;
    Q_INVOKABLE void sendMessage(const QString& text);
    Q_INVOKABLE void resendFailedText(const QString& localId, const QString& text);
    void sendAttachment(const QString& type, const QString& name, const QString& url);

    Q_INVOKABLE void openSettings(const QString& initialTab = "appearance");
    Q_INVOKABLE void viewProfile(const QString& userId);
    Q_INVOKABLE QString userCover(const QString& userId) const { return m_userCovers.value(userId); }
    Q_INVOKABLE void requestUserCover(const QString& userId);
    Q_INVOKABLE void removeFriend(const QString& userId);

    Q_INVOKABLE void sendProductToCurrentChat(const QString& name, const QString& price, const QString& description, const QString& imageUrl);
    PeopleFinder* people() const { return m_people; }
    Q_INVOKABLE void openMyCloud();
    Q_INVOKABLE void openMessagesTab();
    QString lastChatId() const { return m_lastChatId; }
    Q_INVOKABLE void loadOlderMessages();
    Q_INVOKABLE void refreshContacts();

    void sendFile(const QString& fileUrlOrPath, const QString& caption = QString());
    void sendPhotoAlbum(const QStringList& fileUrls);
    void sendFileWithAlbum(const QString& fileUrlOrPath, const QString& caption, const QJsonObject& album);
    bool canSendFiles(const QStringList& fileUrls);
    void sendCaptionedPhoto(const QString& fileUrlOrPath, const QString& text, const QVariantList& mentions);
    void sendFileToWithAlbum(const QString& convId, bool isGroup, const QString& fileUrlOrPath, const QString& caption,
                             const QJsonObject& album, const QJsonArray& mentions = QJsonArray());
    Q_INVOKABLE void sendFileToConversation(const QString& convId, const QString& fileUrlOrPath);
    Q_INVOKABLE bool canModerateCurrent() const;
    Q_INVOKABLE QString copyMessages(const QStringList& msgIds);
    Q_INVOKABLE void openForwardModalMulti(const QStringList& msgIds);
    Q_INVOKABLE void openForwardAlbum(const QString& msgId, const QString& previewText = QString());
    Q_INVOKABLE void forwardMessagesTo(const QString& targetThreadId);
    void forwardMessageIdsTo(const QString& targetThreadId, const QStringList& ids);
    Q_INVOKABLE void sendForwardToMany(const QStringList& targets);
    Q_INVOKABLE void sendGifFromUrl(const QString& url);
    Q_INVOKABLE void setComposerUrgency(int urgency);
    int composerUrgency() const { return m_composerUrgency; }
    Q_INVOKABLE void sendStickerItem(qint64 stickerId, qint64 cateId, int type);
    Q_INVOKABLE QString stickerThumb(const QString& stickerId) const;
    Q_INVOKABLE void prefetchStickers(const QVariantList& stickers);
    int stickerRevision() const;
    Q_INVOKABLE Zalos::Core::Views::PinDetailView* pinDetailView(const QString& topicId);
    Q_INVOKABLE int pinPreviewCount(const QString& topicId) const;
    Q_INVOKABLE QString pinPreviewUrl(const QString& topicId) const;
    Q_INVOKABLE QString primaryShortcutKey(const QString& command) const;
    Q_INVOKABLE void markMediaBrokenLater(const QString& url);
    Q_INVOKABLE static bool isServerMessageId(const QString& msgId);
    MessageRemoval* removal() const { return m_removal; }
    Q_INVOKABLE void copyText(const QString& text);
    Q_INVOKABLE void requestConversationHits(const QString& query);
    Q_INVOKABLE void requestReveal(const QString& msgId);
    Q_INVOKABLE QString quoteFallbackId(const QString& replyId, const QString& quoteId) const;
    enum class RevealResult { Shown, Missing, TooFar };
    static constexpr int kMaxRevealGap = 1500;
    void revealMessageAsync(const QString& msgId, std::function<void(RevealResult)> done);
    void deleteLocalHistoryAsync(const QString& convId, const QString& lastMsgId, bool wholeConversation,
                                 std::function<void(bool)> done);
    void incomingUnreadAsync(const QStringList& convIds, std::function<void(QHash<QString, int>)> done);
    void applyUnreadCount(const QString& convId, int unread);
    QString revealTooFarText() const;
    Q_INVOKABLE void openMessageFromSearch(const QString& convId, const QString& msgId);
    Q_INVOKABLE void openSearchResult(const QString& id, const QString& name, const QString& avatar, bool isGroup);
    bool openFirstPeopleHit();
    void markMediaBroken(const QString& url);
    Q_INVOKABLE bool isMediaBroken(const QString& url) const { return !url.isEmpty() && m_brokenMedia.contains(url); }
    Q_INVOKABLE bool isMediaTooLarge(const QString& url) const;
    Q_INVOKABLE void noteMediaFailure(const QString& url);
    Q_INVOKABLE bool isImageFailureTransient(const QString& url) const;
    Q_INVOKABLE void retryMedia(const QString& url);
    int imageRetryRevision() const { return m_imageRetryRevision; }
    void retryFailedImages();
    int brokenMediaRevision() const { return m_brokenMediaRevision; }
    Q_INVOKABLE QString displayNameOf(const QString& uid) const;
    Q_INVOKABLE QString seenNamesText(const QStringList& uids) const;
    Q_INVOKABLE QString avatarOf(const QString& uid) const;
    Q_INVOKABLE void showNotice(const QString& text) { emit notice(text); }
    Q_INVOKABLE QVariantList groupsForInvite(const QString& userId) const;
    Q_INVOKABLE QVariantList groupComposite(const QString& groupId, int revision = 0) const {
        Q_UNUSED(revision);
        return m_conversationModel->memberAvatars(groupId);
    }
    Q_INVOKABLE void setScrollAnchor(const QString& convId, const QString& msgId);
    QString scrollAnchor(const QString& convId) const;
    QVariantMap nextVoiceAfter(const QString& msgId) const;

    ReadState* readState() const { return m_readState; }
    Q_INVOKABLE QVariantList labelMemberCandidates() const;
    Q_INVOKABLE QVariantList conversationStorageRows() const;
    Q_INVOKABLE void clearConversationMedia(const QStringList& ids);
    Q_INVOKABLE void consumeMention(const QString& msgId);
    QStringList currentMentionIds() const { return m_currentMentionIds; }
    void deleteConversation(const QString& id);
    Q_INVOKABLE void hideConversation(const QString& id, bool hide);
    Q_INVOKABLE bool isConversationHidden(const QString& id) const;
    Q_INVOKABLE void setHiddenPin(const QString& pin, const QString& thenHideId = QString());
    Q_INVOKABLE bool canHideConversation(const QString& id) const;
    Q_INVOKABLE bool needsHiddenPin(const QString& id) const;
    Q_INVOKABLE void openHiddenConversation(const QString& id, const QString& msgId = QString());
    Q_INVOKABLE void requestHiddenFlow(const QString& flow, const QString& id = QString(), bool bypass = false);

    Q_INVOKABLE void setReplyTarget(const QString& msgId);
    Q_INVOKABLE void clearReplyTarget();
    Q_INVOKABLE QString stepReplyTarget(int direction);

    Q_INVOKABLE bool scheduleMessage(const QString& text, qint64 sendAtMs);
    Q_INVOKABLE void cancelScheduledMessage(const QString& id);
    Q_INVOKABLE void retryScheduledMessage(const QString& id);

    void setTrayLossDelayForTesting(int ms) { m_trayLossDelayMs = ms; }
    void setTrayAvailableForTesting(int mode) { m_trayAvailableOverride = mode; emit trayAvailableChanged(); }
    void triggerNotificationActionForTesting(const QString& key, const QString& action, const QString& token = {}) {
        onNotificationAction(key, action, token);
    }
    Q_INVOKABLE void requestScreenshot(bool hideWindow = false);
    Q_INVOKABLE void printMedia(const QString& url);
    Q_INVOKABLE void notifyWindowVisibility(bool visible);
    Q_INVOKABLE void hideWindowToTray();

    void syncOfflineData();
    bool connectionPaused() const;
    Q_INVOKABLE void resumeConnection();

    BlockedUsers* blockList() const { return m_blockList; }
    Q_INVOKABLE void reportAbuse(const QString& threadId, bool isGroup, int reason = 0, const QString& content = QString());
    BankDirectory* bankDirectory() const { return m_bankDirectory; }
    MessageTranslator* translator() const { return m_translator; }
    VoiceTranscriber* voiceTranscriber() const { return m_voiceTranscriber; }
    SharedMedia* sharedMedia() const { return m_sharedMedia; }

signals:
    void currentMentionsChanged();
    void userInputReceived();
    void swipeBackRequested();
    void interfaceZoomRequested(int delta);
    void composerUrgencyChanged();
    void windowActivationRequested(const QString& activationToken);
    void hideWindowRequested();
    void syncPromptChanged();
    void groupMembersChanged(const QString& groupId);
    void kikiStateChanged();
    void conversationFlagsChanged();
    void hiddenFlowRequested(const QString& flow, const QString& convId, const QString& convName, bool bypass);
    void notificationSourcesChanged();
    void loginStateChanged();
    void restoringSessionChanged();
    void userProfileChanged();
    void offlineModeChanged();
    void loginStatusChanged();
    void appOnlyLinkRequested(const QString& url, const QString& title, const QString& thumb);

    void currentConversationChanged();
    void currentConversationDetailsChanged();
    void currentConversationFlagsChanged();
    void currentGroupPendingCountChanged();
    void reactionJumpRequested(const QString& msgId);
    void composerStateChanged();
    void appLanguageChanged();
    void composerSendHintChanged();
    void connectionStateChanged(bool connected);
    void connectionPausedChanged();
    void stickerRevisionChanged();
    void imageRetryRequested();
    void brokenMediaChanged();
    void mediaTooLargeChanged(const QString& url);
    void revealRequested(const QString& msgId);
    void revealFinished(const QString& msgId, int outcome);
    void conversationHitsReady(const QVariantList& hits);
    void messageSent(const QString& text);
    void clipboardAttachmentsReady(const QVariantList& items);

    void pinnedMessageChanged();
    void mobileSyncStateChanged();
    void mobileSyncProgressChanged();
    void navigationTabChanged();
    void trayAvailableChanged();
    void restartRequested();
    void memoryTrimRequested();
    void historyLoadingChanged();
    void syncStateChanged();
    void notice(const QString& message);
    void textTooLong();
    void conversationStatusChanged();
    void currentConversationBackgroundChanged();
    void callBackgroundAvatarChanged();
    void fullAvatarChanged(const QString& threadId);
    void userCoverChanged(const QString& userId);
    void groupDescriptionChanged(const QString& groupId);
    void replyTargetChanged();
    void scheduledMessagesChanged();
    void requestHideForScreenshot();
    void requestRestoreAfterScreenshot();
    void friendRequestsOpened();
    void friendRequestArrived(const QString& uid, const QString& name, const QString& avatar, const QString& message);
    void forwardResult(const QString& threadId, bool ok);

private Q_SLOTS:
    void onPrepareForSleep(bool sleeping);
    void onNetworkManagerChanged(const QString& interface, const QVariantMap& changed, const QStringList& invalidated);

private:
    friend class ClientMessageContext;
    friend class Views::NotificationCenterModel;

    struct ProfileIngestOptions {
        enum class Conversations { Skip, IfPresent, Always };
        Conversations conversations{Conversations::Skip};
        bool stripDeviceSuffix{true};
        bool requireName{true};
        bool skipExisting{false};
        bool myDocumentsAlias{false};
        bool skipUnchanged{false};
    };

    void rememberLastChat(const QString& id);
    void restoreLastChat();
    void notifyIncomingCallDbus(const QString& callerName);
    void showFriendRequestNotification(const QString& uid, const QString& name, const QString& avatar, const QString& message);
    void saveSession();
    void loadSession();
    QString L(const QString& vi, const QString& en) const { return m_appLanguage == "en" ? en : vi; }
    QString searchHitText(const Offline::ZaloOfflineStore::SearchHit& hit) const;
    void noticeCallUnavailable(const QString& reason);
    void setLoginStatus(const QString& message, bool isError);
    QString friendlyError(const QString& error, int code = 0) const;
    void failNotice(const QString& vi, const QString& en, const QString& error, int code = 0);
    bool failNoticeIf(bool ok, const QString& vi, const QString& en, const QString& error, int code = 0);
    void wireUiAndLogin();
    void wireSession(ZaloSession* session);
    void wireHistorySync(ZaloSession* session);
    void wireServices();
    void wireSocialServices();
    void wireGroupViews();
    void wireLabels();
    void wireBankAccounts();
    void wireBankCards();
    void wireVoiceTranscriber();
    void wireConversationActions();
    void wirePresence();
    void wireBusinessTools();
    void wireStickers();
    void wirePinBoard();
    void wireMessageSearch();
    void wirePeopleSearch();
    void wireHiddenChats();
    void wireSearchGroupPictures();
    void wireReminders();
    void wireConversationChanges();
    void wireMediaAndCalls(ZaloSession* session);
    void wireVoiceRecorder();
    void wireNotifications();
    void wireCalls(ZaloSession* session);
    void onCallStateChanged();
    void onGroupCallStarted(const QString& groupId, bool isVideo);
    void onGroupCallIncoming(const QString& convId, const QString& callId, const QString& rawCallerId);
    void onCallFinished(const QString& peerId, bool outgoing, int seconds, bool isVideo, bool groupCall);
    void postCallRow(const QString& convId, const Models::MessageItem& row, const QString& prefix, bool save);
    void postIncomingGroupCall(const QString& convId, const QString& callId, const QString& callerId, qint64 ts);
    void postFinishedCall(const QString& convId, bool outgoing, int seconds, bool isVideo, bool groupCall);
    QString finishedCallText(bool isVideo, bool outgoing, bool missed) const;
    void wireRealtimeTimers(ZaloSession* session);
    void startLogin();
    ServiceHooks baseHooks();

    void onSessionLoggedIn();
    void onSessionLoginFailed(const QString& reason);
    void onSessionLoginUnavailable(const QString& reason);
    void onSavedSessionUnavailable();
    void leaveOfflineCache();
    void watchConnectivity();
    void scheduleReconnectProbe();
    AccountState forgetAccountState();
    void loadAccountData(bool silent = false);
    void preloadRecentThreads();
    void handleSyncControl(const QString& actType, const QString& act, const QJsonValue& data, bool replayed);
    void handleGroupControl(const QString& act, const QJsonObject& data, bool replayed = false);
    void handleReminderDue(const QString& groupId, const QJsonObject& data, bool replayed);
    void postReminderNotice(const QString& groupId, const QString& reminderId, const QString& text, qint64 at, bool alert);
    bool noteReminderCard(const QString& groupId, const Models::MessageItem& item);
    void markThreadReadOnly(const QString& id, const QString& reason, qint64 ts);
    bool isGroupChatDeleted(const QString& id) const { return m_readOnlyThreads.value(id) == QLatin1String("deleted"); }
    void forgetConversation(const QString& id);
    void purgeConversation(const QString& id, std::function<void(bool)> done);
    void deleteLeftGroupChat(const QString& groupId);
    void restoreDeletedGroupChat(const QString& groupId);
    void purgeExpiredMessages();
    void migrateCachedParses();
    void noteAccountFlags(const QString& uid, const QJsonObject& profile);
    void queueUnknownSenders(int first, int last);
    void scheduleExpiry();
    void loadReadOnlyThreads();
    void saveReadOnlyThreads() const;
    void refreshStrangerRank(const QString& convId);
    void syncFriendContext();
    QString ttlText(qint64 ttlMs) const;
    void handleRemoteDeletes(const QJsonArray& entries, const QString& actor, bool isGroup);
    void clearThreadUpTo(const QString& threadId, const QString& lastMsgId);
    static QString systemNoticeId(const QString& threadId, const QString& text, qint64 ts);
    void addSystemNotice(const QString& threadId, bool isGroup, const QString& text, qint64 ts,
                         const QVariantMap& extra = {});
    void loadAliases(int page = 1, QHash<QString, QString> collected = {});
    void applyAliases(const QHash<QString, QString>& complete);
    void applyGroupInfo(const QJsonObject& gridInfoMap);
    void resolveGroupMembers(const QString& groupId);
    QHash<QString, QJsonArray> deliveredCandidates(const QJsonArray& msgs, bool isGroup) const;
    void sendDeliveredReceipts(const QJsonArray& msgs, bool isGroup);
    void resyncAfterReconnect();
    void backfillReceipts();
    void fetchThreadReceipts(const QString& convId);
    void refreshMyCloud();
    bool loadOfflineCache();
    void hydrateProfilesFromStore();
    bool hydrateConversations();
    void mergeCachedThreadAsync(const QString& convId, std::function<void()> done = {});
    void finishSelectConversation(const QString& id);
    bool claimCacheMerge(const QString& convId);
    void applyCachedFirstPage(const QString& convId, QVector<Models::MessageItem> rows,
                              const QHash<QString, QJsonObject>& raws);
    void mergeCacheRows(const QString& convId, QVector<Models::MessageItem> rows, const QHash<QString, QJsonObject>& raws);
    bool loadOlderFromCache(const QString& convId);
    static constexpr int kCachePageRows = 200;
    QJsonObject rawMessage(const QString& msgId) const;
    void persistMessage(const QString& convId, const QString& msgId);
    void revalidateReplyTarget();
    void forgetRecalledContent(const QString& msgId);
    bool cacheUsable() const;
    bool isThreadResident(const QString& convId) const;
    void touchResidentThread(const QString& convId);
    void evictColdThreads(int maxResident = 12);
    void dropInactiveRosters(bool keepPictureless);
    void rememberMessageId(const QString& msgId);
    void releaseFreedMemory();
    void refreshPhoneImportedThreads();
    void startIdleMemoryTrim();
    void applyStrangerRank(const QString& id, const QJsonObject& data);
    void persistProfile(const QString& id, bool isGroup);
    QSet<QString> ingestProfiles(const QJsonObject& profiles, const ProfileIngestOptions& options,
                                 QSet<QString>* changed = nullptr);
    void ingestPreloadedThreads(const QJsonObject& response);
    struct UnreadHint {
        qulonglong newest{0};
        int count{0};
    };
    QHash<QString, UnreadHint> unreadHintsOf(const QJsonArray& msgs, bool isGroup) const;
    void markPreloadPending(const QJsonArray& msgs, bool isGroup, const QHash<QString, UnreadHint>& hints);
    void applyUnreadHints(const QHash<QString, UnreadHint>& hints);
    void settleOwnReplies(const QHash<QString, qulonglong>& newest);
    void applyReadPoints(const QJsonArray& clearUnreads);
    void showMessageNotification(const QString& threadId, const QString& title, const QString& body);
    void notifyWhenAway(const QString& key, const QString& text);
    void showSystemNotification(const QString& key, const QString& text, int timeoutMs = -1);
    bool trayLost() const;
    void watchTrayLoss();
    void endTrayLossWatch();
    void reportTrayLoss();
    bool ensureChatOpen();
    void onNotificationAction(const QString& key, const QString& action, const QString& activationToken);
    void openConversationById(const QString& id);
    void collectCurrentMentions(const QString& convId, int unreadCount);
    void loadDrafts();
    bool sendToCurrentChat(const QString& text, const QVariantList& mentionList, const QVariantList& styleList);
    void dropLockedDraft(const QString& convId);
    void sendSeenFor(const QString& convId, bool isGroup);
    static constexpr const char* kLastChatMetaKey = "last_chat";
    Models::MessageItem newLocalOutgoingItem(const QString& convId, qint64 now);
    struct PendingText {
        QString localId;
        QString cliMsgId;
        QString text;
        QJsonArray mentions;
        QJsonArray styles;
        QJsonObject quoted;
    };
    bool sendTextTo(const QString& convId, bool isGroup, const QString& cleanText, const QJsonArray& mentions,
                    const QJsonObject& quoted, const QJsonArray& styles = QJsonArray(),
                    const QVariantMap& quoteView = QVariantMap(), int urgency = -1);
    void sendTextChain(const QString& convId, bool isGroup, QVector<PendingText> queue);
    void sendPlainChain(const QString& convId, bool isGroup, QVector<Models::MessagePiece> parts,
                        std::function<void(bool, const QString&, int)> done, int sentParts = 0);
    void sendTextNow(const QString& convId, bool isGroup, const QString& text, const QJsonArray& mentions,
                     const QJsonObject& quoted,
                     const QString& localId, const QString& cliMsgId, const QJsonArray& styles = QJsonArray(),
                     std::function<void()> next = {});
    void noticeTextTooLong();
    void loadGroupInfo(const QStringList& groupIds);
    void requestGroupRoster(const QString& groupId);
    void sendForward(const QString& targetThreadId, const QString& msgId, bool notifySuccess,
                     std::function<void(bool ok)> done = {}, bool share = false);
    void rememberSharedOrigin(const QString& serverId, const QVariantMap& origin);
    void restoreSharedOrigins();
    void startContactCard(const QString& targetThreadId, const QString& contactId, const QString& contactName,
                          const QString& phone, std::function<void(bool ok)> done);
    void updateGroupComposite(const QString& groupId);
    void lookupCompositeMembers();
    void resolveUnknownUsers();
    QSet<QString> ingestMiniProfiles(const QJsonValue& data);
    void handleIncomingMessages(const QJsonArray& messages, bool isGroup, bool isOld, bool replayed = false);
    void ingestMessage(IncomingBatch& batch, const QJsonObject& msg);
    QString refuseIncoming(IncomingBatch& batch, const QString& threadId, Models::MessageItem* item, QString* preview);
    void attachPoll(const IncomingBatch& batch, const QString& threadId, Models::MessageItem* item);
    void recordIncoming(const IncomingBatch& batch, const QString& threadId, const Models::MessageItem& item, const QString& preview,
                        bool fresh, bool quiet, bool alreadyRead);
    void queueNotice(IncomingBatch& batch, const QString& threadId, const Models::MessageItem& item, const QString& preview);
    void announceIncoming(const IncomingBatch& batch);
    void wireHeldNotices();
    bool heldStillUnread(const HeldNotice& held) const;
    bool announceHeld(const QVector<HeldNotice>& notices, bool soundAllowed);
    void saveColdThreads(const IncomingBatch& batch);
    void mergeResidentThread(const IncomingBatch& batch, const QString& threadId, const QVector<Models::MessageItem>& items);
    void keepMergedStyles(const QString& threadId, Models::MessageItem* item, QJsonObject* raw);
    void applyRecalls(const IncomingBatch& batch);
    Models::MessageItem toMessageItem(const QJsonObject& msg, bool isGroup, QString* threadId, QString* preview) const;
    static bool isQuietMessageType(const QString& msgType);
    void ensureConversation(const QString& threadId, bool isGroup);
    void applyProfileToConversation(const QString& id);
    QString resolvedSenderName(const Models::MessageItem& item) const;
    QString previewPrefixFor(const Models::MessageItem& item, bool isGroup) const;
    void refreshGroupSenderPrefixes(const QSet<QString>& uids);
    void rebuildContacts();
    void rebuildContactsNow();
    void setSyncing(bool syncing);

    QString messageSnippet(const QString& convId, const QString& msgId) const;
    void showReactionNotification(const QString& convId, const QString& msgId, const QString& uid, const QString& icon);
    void handleSeen(const QString& threadId, const QString& msgId, const QString& userId, bool isGroup);
    void handleDeliveredReceipt(const QString& threadId, const QString& msgId, bool isGroup);
    void handleDeliveredTsReceipt(const QString& threadId, qint64 ts, bool isGroup);
    void sendSeenForCurrent();
    void loadLabels();
    void dropHiddenConversationsLocally(const QSet<QString>& ids);
    void resolveSticker(const QString& convId, const QString& msgId, qint64 stickerId);
    void resolveDeferredContent(const QString& convId, const Models::MessageItem& item, const QJsonObject& raw);
    QString threadOfMessage(const QString& msgId) const;
    bool isGroupThread(const QString& threadId) const;
    void handleMobileSyncControl(const QJsonObject& content);
    void setMobileSyncState(int state, const QString& status, int progress = 0);
    void trimMessageCaches();

    ReactionBoard* m_reactionBoard{nullptr};
    void wireReactionBoard();
    bool m_phoneImporting{false};
    bool m_phoneImportedRows{false};
    int m_brokenMediaRevision{0};
    int m_imageRetryRevision{0};
    ComposerSuggestions* m_suggestions{nullptr};
    void wireSuggestions();
    quint64 m_localSeq{0};
    bool m_windowVisible{true};
    bool m_windowViewing{true};
    Platform::SoundEngine* m_sound{nullptr};
    RepeatGate m_reactionSounds{10000};
    AppPreferences* m_settings{nullptr};
    Platform::RenderSettings* m_render{nullptr};
    Platform::SoundPreview* m_soundPreview{nullptr};
    Platform::Autostart* m_autostart{nullptr};
    void wireSettings();
    Call::CallBridge* m_calls{nullptr};
    QPointer<Platform::SystemTrayController> m_boundTray;
    QString m_lastCallPhase;
    void syncCallTrayState();

    QString listAvatarOf(const QString& threadId) const;
    bool knowsFullAvatar(const QString& threadId) const;
    void rememberFullAvatar(const QString& threadId, const QString& url, const QString& thumb);
    void requestFullGroupAvatar(const QString& groupId);
    HiddenChats* m_hiddenChats{nullptr};
    QTimer* m_expiryTimer{nullptr};
    qint64 m_lastClientId{0};
    quint64 m_cachePagingSeq{0};
    quint64 m_selectionSeq{0};
    QTimer* m_trimTimer{nullptr};
    QTimer* m_idleTrimTimer{nullptr};
    static constexpr int kGroupMembersCacheGroups = 4;
    mutable QCache<QString, QVariantList> m_groupMembersCache{kGroupMembersCacheGroups};
    QTimer* m_compositeLookupTimer{nullptr};
    Zalos::Core::Views::LabelRowsView* m_labelRows{nullptr};
    Zalos::Core::Views::ShortcutKeysView* m_screenshotShortcut{nullptr};
    Zalos::Core::Views::ShortcutKeysView* m_chatSearchShortcut{nullptr};
    Zalos::Core::Views::SocialViews* m_social{nullptr};
    Zalos::Core::Views::PinDetailView* m_pinDetailView{nullptr};
    Zalos::Core::Views::ReminderDetailView* m_reminderDetailView{nullptr};
    Zalos::Core::Views::NotificationCenterModel* m_notificationCenter{nullptr};
    QTimer* m_labelDebounce{nullptr};
    ReadState* m_readState{nullptr};
    HeldNotices* m_heldNotices{nullptr};
    int m_reminderWaitMs{3000};
    void wireReadState();
    QElapsedTimer m_tooLongNotice;
    QTimer* m_memoryTrimTimer{nullptr};
    QTimer* m_profileRefreshTimer{nullptr};
    QTimer* m_friendEventDebounce{nullptr};
    QTimer* m_cloudPushDebounce{nullptr};
    QTimer* m_rebuildContactsTimer{nullptr};
    void fetchInitialConversationHistory(const QString& id, bool requestOld = true);
    void fetchCloudHistoryPage(const QString& convId, bool isGroup, bool isMyCloud, const QString& cursor,
                               bool useOld, bool initialOpen, bool allowOldFollowup);
    class MessageScheduler* m_scheduler{nullptr};
    Platform::DesktopNotifications* m_notifications{nullptr};
    Platform::SystemPowerMonitor* m_powerMonitor{nullptr};
    bool m_seenBatchOpen{false};
    MessageRemoval* m_removal{nullptr};
    void wireRemoval();
    void applyOwnRecall(const QString& convId, const QString& msgId, const QString& placeholder);
    void dropRemovedMessage(const QString& convId, const QString& msgId, bool forEveryone);
    Platform::PrintPortal* m_printPortal{nullptr};
    Media::VoiceRecorder* m_voiceRecorder{nullptr};
    Media::VoicePlayback* m_voicePlayback{nullptr};
    Platform::ShortcutMap* m_shortcuts{nullptr};
    Platform::AppLock* m_appLock{nullptr};
    LinkOpener* m_links{nullptr};
    void wireLinks();
    Platform::StorageManager* m_storage{nullptr};
    Offline::MediaArchive* m_mediaArchive{nullptr};
    Offline::DataTransfer* m_dataTransfer{nullptr};
    GroupAdmin* m_groupAdmin{nullptr};
    void wireGroupAdmin();
    QuickMessages* m_quickMessages{nullptr};
    void wireQuickMessages();
    LabelManager* m_labelManager{nullptr};
    Platform::UiState* m_ui{nullptr};
    Platform::ScreenshotService* m_screenshot{nullptr};
    BusinessTools* m_business{nullptr};
    StickerStore* m_stickerStore{nullptr};
    Models::EmojiCatalog* m_emojiCatalog{nullptr};
    PinBoard* m_pinBoard{nullptr};
    FriendRequests* m_friendRequests{nullptr};
    BankAccounts* m_bankAccounts{nullptr};
    BankCards* m_bankCards{nullptr};
    ConversationActions* m_conversationActions{nullptr};
    Presence* m_presence{nullptr};
    ServerSettings* m_serverSettings{nullptr};
    PollBoard* m_polls{nullptr};
    FileTransfers* m_files{nullptr};
    MediaSaver* m_mediaSaver{nullptr};
    void wireFiles();
    void wireFriendRequests();
    void wirePolls();
    void wireModals();
    LinkedDevices* m_devices{nullptr};
    GifLibrary* m_gifs{nullptr};
    ReminderBoard* m_reminderBoard{nullptr};
    Models::MessageSearchModel* m_messageSearch{nullptr};
    Models::MessageSearchModel* m_peopleSearch{nullptr};
    Models::MessageSearchModel* m_hiddenSearch{nullptr};
    Models::CloudItemsModel* m_cloudItems{nullptr};
    PeopleFinder* m_people{nullptr};
    void wirePeople();
    Models::RichComposer* m_composer{nullptr};
    Zalos::Core::Views::ChatController* m_chatController{nullptr};
    QTimer* m_restoreRetryTimer{nullptr};
    QTimer* m_reconnectProbeTimer{nullptr};
    qint64 m_lastPreconnectMs{0};
    void resetHistoryLoading();
    quint64 m_accountLoadGen{0};
    quint64 m_logoutGen{0};
    quint64 m_chatSearchGen{0};
    quint64 m_syncSettleEpoch{0};
    QTimer* m_userLookupTimer{nullptr};
    QTimer* m_groupLookupTimer{nullptr};
    QSet<QString> m_pendingGroupLookups;
    QSet<QString> m_groupLookupInFlight;
    QTimer* m_controlRefreshTimer{nullptr};
    int m_controlRefreshPending{0};
    qint64 m_lastProfileRefreshMs{0};
    mutable QString m_officialCacheConvId;
    mutable QString m_officialCacheName;
    mutable bool m_officialCacheKnown{false};
    mutable bool m_officialCacheFriend{false};
    mutable bool m_officialCacheResult{false};

    QrLogin* m_qrLogin{nullptr};
    void wireQrLogin();

    bool m_lastChatRestorePending{true};

    UserProfile* m_profile{nullptr};
    void wireProfile();
    QString m_currentNavigationTab{"messages"};

    int m_mobileSyncState{0};
    QString m_mobileSyncStatus;
    int m_mobileSyncProgress{0};
    Sync::MobileHistorySync* m_historySync{nullptr};

    void setKikiState(const QString& state);
    BankDirectory* m_bankDirectory{nullptr};
    MessageTranslator* m_translator{nullptr};
    VoiceTranscriber* m_voiceTranscriber{nullptr};
    UpdateController* m_updates{nullptr};
    BlockedUsers* m_blockList{nullptr};
    void wireBlockList();
    SharedMedia* m_sharedMedia{nullptr};
    void wireSharedMedia();
    bool m_launchHidden{false};
    int m_trayAvailableOverride{-1};
    QTimer* m_trayLossTimer{nullptr};
    int m_trayLossDelayMs{60000};
    bool m_trayWasAvailable{false};
    bool m_trayLostNotified{false};


    QString m_appLanguage{"en"};

    Models::ConversationModel* m_conversationModel{nullptr};
    Models::MessageModel* m_messageModel{nullptr};
    Models::ContactModel* m_contactModel{nullptr};
    Offline::ZaloOfflineStore* m_offlineStore{nullptr};
    ZaloApiClient* m_apiClient{nullptr};
    QList<SessionService*> m_services;
    template <typename T>
    T* registerService(T* service) {
        if (service) m_services.append(service);
        return service;
    }
};

}
