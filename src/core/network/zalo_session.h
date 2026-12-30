#pragma once

#include <memory>
#include <optional>

#include <deque>

#include <QElapsedTimer>
#include <QHash>
#include <QJsonArray>
#include <QJsonObject>
#include <QJsonValue>
#include <QNetworkCookie>
#include <QNetworkCookieJar>
#include <QObject>
#include <atomic>
#include <QMutex>
#include <QThread>
#include <QSet>
#include <QSize>
#include <QStringList>
#include <QTimer>

#include <functional>
#include "core/offline/pc_backup.h"
#include "base/timeouts.h"

class QNetworkAccessManager;
class QNetworkReply;
class QNetworkRequest;

namespace Zalos::Core::Network {

class RealtimeSocket;

class SessionCookieJar : public QNetworkCookieJar {
    Q_OBJECT
public:
    using QNetworkCookieJar::QNetworkCookieJar;
    QList<QNetworkCookie> cookies() const { return allCookies(); }
    void replaceCookies(const QList<QNetworkCookie>& cookies) { setAllCookies(cookies); }
};

class ZaloSession : public QObject {
    Q_OBJECT

public:
    static constexpr int kDefaultApiType = 30;
    static constexpr int kDefaultApiVersion = 695;
    struct ApiBuild {
        int type{0};
        int version{0};
    };
    static std::optional<ApiBuild> parseApiBuild(const QString& script, const QString& bundleName);
    static QStringList chatBundleUrls(const QString& html);
    int apiType() const { return m_apiType; }
    int apiVersion() const { return m_apiVersion; }
    static QList<QPair<QString, QString>> serverInfoQuery(const QString& imei, bool signAll, int supportMaintenance, int bucketId,
                                                          int apiType = kDefaultApiType, int apiVersion = kDefaultApiVersion);
    static QString defaultUserAgent();

    using Callback = std::function<void(bool ok, const QJsonValue& data, const QString& error, int errorCode)>;
    using UploadProgress = std::function<void(double ratio)>;
    static constexpr int kMaxParallelChunks = 4;
    static inline const QString kUploadCancelled = QStringLiteral("upload_cancelled");
    void fetchGifs(const QString& keyword, int offset, Callback cb);

    explicit ZaloSession(QNetworkAccessManager* nam, SessionCookieJar* jar, QObject* parent = nullptr);

    void login(const QString& imei, const QString& userAgent, const QString& language);
    void requestLoginInfo(quint64 gen);
    void resolveApiBuild(const std::function<void()>& done);
    void probeApiBundles(const QStringList& urls, int index, const QString& bundleName, const std::function<void()>& done);
    void useStoredApiBuild();
    void fetchPcBackupKey(const QString& owner, std::function<void(Offline::PcBackup::KeyPtr)> done);
    void enableGroupCalls(std::function<void(bool)> done);
    void reset();

    bool isReady() const { return !m_secretKey.isEmpty(); }
    QString uid() const { return m_uid; }
    QString imei() const { return m_imei; }
    QString userAgent() const { return m_userAgent; }
    QString send2meId() const { return m_send2meId; }
    QJsonObject loginInfo() const { return m_loginInfo; }

    struct SavedCredentials {
        QString imei;
        QString userAgent;
        QJsonArray cookies;
    };

    bool saveCredentials(const QString& path) const;
    static bool readCredentials(const QString& path, SavedCredentials* out);
    static bool loadCredentials(const QString& path, SessionCookieJar* jar, QString* imei, QString* userAgent);
    static void importCookies(SessionCookieJar* jar, const QJsonArray& cookies);

    void apiGet(const QString& service, const QString& path, const QJsonObject& params, Callback cb,
                bool alwaysSendParams = false);
    void apiPost(const QString& service, const QString& path, const QJsonObject& params, Callback cb,
                 const QHash<QString, QString>& extraQuery = {});

    void fetchAccountInfo(Callback cb);
    void fetchFriends(Callback cb);
    void fetchGroupIds(Callback cb);
    void fetchGroupInfo(const QStringList& groupIds, Callback cb);
    void fetchPinnedConversations(Callback cb);
    void fetchUserInfo(const QStringList& userIds, Callback cb);
    void fetchLastMessages(const QStringList& threadIds, const QSet<QString>& groupIds, Callback cb);
    void fetchLastSeen(const QStringList& groupIds, const QStringList& userIds, Callback cb);
    void fetchCloudHistory(const QString& threadId, bool isMyCloud, const QString& beforeMsgId, int count,
                           Callback cb, bool useOldStorage = true);
    void sendText(const QString& threadId, bool isGroup, const QString& text, Callback cb,
                  const QString& cliMsgId = QString(), const QJsonArray& styles = QJsonArray(), qint64 ttl = 0,
                  int urgency = 0);
    void sendQuote(const QString& threadId, bool isGroup, const QString& text, const QJsonObject& quoted, Callback cb,
                   const QString& cliMsgId = QString(), const QJsonArray& styles = QJsonArray(),
                   const QJsonArray& mentions = QJsonArray(), qint64 ttl = 0, int urgency = 0);
    void setUnreadMark(const QString& threadId, bool isGroup, bool unread, Callback cb);
    void deleteConversation(const QString& threadId, bool isGroup, const QJsonObject& lastMsg, Callback cb);
    void setMute(const QString& threadId, bool isGroup, qint64 seconds, Callback cb);
    static QString normalizePhoneForSearch(const QString& phone);
    void findUserByPhone(const QString& phone, Callback cb);
    void sendFriendRequest(const QString& userId, const QString& message, Callback cb);
    void createGroup(const QString& name, const QStringList& members, Callback cb);

    void sendReactSeen(const QString& threadId, bool isGroup, const QStringList& reactionIds, Callback cb);
    void addReaction(const QString& threadId, bool isGroup, const QJsonObject& msg, const QString& rIcon, int rType,
                     Callback cb);
    void undoMessage(const QString& threadId, bool isGroup, const QJsonObject& msg, Callback cb);
    void deleteMessage(const QString& threadId, bool isGroup, const QJsonObject& msg, bool onlyMe, Callback cb);
    void sendSeen(const QString& threadId, bool isGroup, const QJsonArray& msgs, Callback cb);
    void sendTyping(const QString& threadId, bool isGroup, Callback cb);

    void sendAttachment(const QString& threadId, bool isGroup, const QString& filePath, const QString& caption,
                        Callback cb, const QString& sendClientId = QString(), qint64 ttl = 0,
                        const QJsonObject& photoExtras = {}, UploadProgress progress = {});
    bool cancelUpload(const QString& clientId);
    void sendGif(const QString& threadId, bool isGroup, const QString& filePath, const QString& fileName,
                 int width, int height, const QString& caption, Callback cb,
                 const QString& sendClientId = QString(), qint64 ttl = 0);
    struct GifUpload {
        qint64 totalSize{0};
        QByteArray bytes;
        QByteArray thumb;
        QString checksum;
        QSize frameSize;
    };
    static GifUpload prepareGifUpload(const QString& filePath);
    void sendVoice(const QString& threadId, bool isGroup, const QString& filePath, const QString& clientId, Callback cb, qint64 ttl = 0);
    void sendSticker(const QString& threadId, bool isGroup, qint64 stickerId, qint64 cateId, int type, Callback cb,
                     const QString& cliMsgId = QString(), qint64 ttl = 0);
    void uploadProfileAvatar(const QString& imagePath, Callback cb);
    void uploadProductPhoto(const QString& filePath, Callback cb);
    void uploadGroupAvatar(const QString& groupId, const QString& imagePath, Callback cb);
    void searchStickers(const QString& keyword, Callback cb);
    void fetchStickerDetail(qint64 stickerId, Callback cb);
    void fetchStickerSuggestKeywords(Callback cb);
    void fetchGiphyCategories(Callback cb);
    void fetchStickerCategories(Callback cb);
    void fetchPersonalStickerList(Callback cb);
    void fetchStickerCategoryDetail(int cateId, Callback cb);
    void updatePersonalStickers(int version, const QList<int>& cates, Callback cb);
    void fetchStickerSuggestions(Callback cb);
    void fetchCategoryStickers(qint64 cateId, Callback cb);
    void searchStickerIds(const QString& keyword, int limit, Callback cb);


    void fetchFriendOnlines(Callback cb);
    void fetchLastOnline(const QString& userId, Callback cb);
    void fetchProfileRank(const QString& userId, Callback cb);
    void fetchLabels(Callback cb);
    void updateLabels(const QJsonArray& labelData, qint64 version, Callback cb);
    void fetchUserQr(const QStringList& userIds, Callback cb);
    void fetchFriendRecommendations(Callback cb);
    void acceptFriendRequest(const QString& userId, Callback cb);
    void rejectFriendRequest(const QString& userId, Callback cb);
    void fetchSentFriendRequests(Callback cb);
    void undoFriendRequest(const QString& userId, Callback cb);
    void fetchFriendRequestStatus(const QString& userId, Callback cb);
    void findUserByUsername(const QString& username, Callback cb);
    void fetchAvatarList(Callback cb);
    void reuseAvatar(const QString& photoId, Callback cb);
    void deleteAvatarPhotos(const QStringList& photoIds, Callback cb);

    void pullMobileMessages(const QString& pcName, const QString& publicKey, qint64 fromSeqId, qint64 minSeqId,
                            bool isRetry, Callback cb, const QString& tempKey = QString());
    void cancelPullMobileMessages(const QString& pcName, const QString& publicKey, Callback cb);
    void cleanMobileSync(const QString& publicKey, Callback cb);
    bool sendSyncV2Request(const QString& syncId, const QJsonObject& syncData);
    void sendSyncV2Release(const QString& syncId, int reason);
    QString lastSyncV2ReleaseReqId() const { return m_syncV2ReleaseReqId; }
    void sendSyncV2WakeUp(const QString& syncId);
    void fetchAliasList(int page, int count, Callback cb);
    void logOutServer(Callback cb);
    void fetchMsgStatus(const QString& threadId, bool isGroup, const QStringList& memberIds, Callback cb);
    void fetchMiniProfiles(const QStringList& userIds, Callback cb);
    void fetchFullAvatar(const QString& userId, Callback cb);
    void setFeedBlocked(const QString& userId, bool blocked, Callback cb);
    void fetchUnreadMarks(Callback cb);
    void fetchNoisedIds(const QStringList& userIds, const QStringList& groupIds, Callback cb);
    void decryptGlobalIds(const QStringList& globalIds, Callback cb);
    void encryptToGlobalIds(const QStringList& ids, Callback cb);
    QNetworkReply* getWithCookies(const QUrl& url, bool manualRedirects = false);
    static bool sendsSessionCookies(const QUrl& url);
    void preconnect();

    void createPoll(const QString& groupId, const QString& question, const QStringList& options,
                    const QVariantMap& settings, Callback cb);
    void votePoll(qint64 pollId, const QList<int>& optionIds, Callback cb);
    void addPollOptions(qint64 pollId, const QJsonArray& newOptions, const QList<int>& votedOptionIds, Callback cb);
    void sharePoll(qint64 pollId, Callback cb);
    void lockPoll(qint64 pollId, Callback cb);

    void changeGroupName(const QString& groupId, const QString& newName, Callback cb);
    void updateGroupInfo(const QString& groupId, const QString& name, const QString& desc, Callback cb);
    void addUserToGroup(const QString& groupId, const QStringList& memberIds, Callback cb);
    void removeUserFromGroup(const QString& groupId, const QString& memberId, Callback cb);
    void leaveGroup(const QString& groupId, bool silent, Callback cb);

    void changeFriendAlias(const QString& friendId, const QString& alias, Callback cb);
    void sendContactCard(const QString& threadId, bool isGroup, const QString& contactId, const QString& qrCodeUrl,
                         const QString& phone, const QString& cliMsgId, Callback cb);
    static int clientMessageType(const QString& msgType);
    void fetchGroupPins(const QString& groupId, qint64 boardVersion, Callback cb);
    void fetchGroupBoardList(const QString& groupId, Callback cb);
    void createGroupPin(const QString& groupId, const QJsonObject& topic, Callback cb);
    void unpinGroupPins(const QString& groupId, const QJsonArray& topics, qint64 boardVersion, Callback cb);
    void reorderGroupPins(const QString& groupId, const QJsonArray& topics, qint64 boardVersion, Callback cb);

    void createReminder(const QString& threadId, bool isGroup, const QString& title, const QString& emoji,
                        qint64 startTime, int repeat, Callback cb);
    void listReminders(const QString& threadId, bool isGroup, Callback cb);
    void removeReminder(const QString& threadId, bool isGroup, const QString& reminderId, Callback cb);
    void createNote(const QString& groupId, const QString& title, bool pin, Callback cb);
    void editReminder(const QString& threadId, bool isGroup, const QString& reminderId, const QString& title,
                      const QString& emoji, qint64 startTime, int repeat, Callback cb);
    void fetchReminderDetail(const QString& reminderId, Callback cb);
    void fetchReminderResponses(const QString& reminderId, Callback cb);
    void respondReminder(const QString& groupId, const QString& reminderId, int response, Callback cb);
    void editNote(const QString& groupId, const QString& topicId, const QString& title, Callback cb);
    void fetchFriendPins(const QString& userId, qint64 version, Callback cb);
    void createFriendPin(const QString& userId, const QJsonObject& topic, qint64 version, Callback cb);
    void unpinFriendPins(const QString& userId, const QJsonArray& topics, qint64 version, Callback cb);
    void reorderFriendPins(const QString& userId, const QJsonArray& topics, qint64 version, Callback cb);

    void updateProfile(const QString& name, int gender, const QString& dob, Callback cb);
    void updateProfileBio(const QString& status, Callback cb);
    void blockUser(const QString& userId, Callback cb);
    void unblockUser(const QString& userId, Callback cb);
    void fetchBlockedUsers(int page, int count, Callback cb);
    void removeFriend(const QString& userId, Callback cb);

    void fetchGroupMembersInfo(const QStringList& memberIds, Callback cb);
    void fetchPollDetail(qint64 pollId, Callback cb);
    void parseLink(const QString& link, Callback cb);
    void sendLink(const QString& threadId, bool isGroup, const QString& text, const QJsonObject& preview,
                  Callback cb, const QString& cliMsgId = QString(), qint64 ttl = 0);
    void sendMention(const QString& groupId, const QString& text, const QJsonArray& mentions, Callback cb,
                     const QString& cliMsgId = QString(), const QJsonArray& styles = QJsonArray(), qint64 ttl = 0,
                     int urgency = 0);
    static QString textPropertiesJson(const QJsonArray& styles);
    void sendDelivered(const QString& threadId, bool isGroup, const QJsonArray& msgs, Callback cb);
    void convertVoiceToText(const QString& url, Callback cb);
    void fetchQuickMessages(Callback cb);
    void createQuickMessage(const QString& keyword, const QString& title, Callback cb);
    void updateQuickMessage(qint64 itemId, const QString& keyword, const QString& title, Callback cb);
    void deleteQuickMessage(qint64 itemId, Callback cb);
    void fetchBizAccount(const QString& fid, Callback cb);
    void fetchCatalogList(int page, int limit, Callback cb);
    void createCatalog(const QString& name, Callback cb);
    void deleteCatalog(const QString& catalogId, Callback cb);
    void registerCatalog(bool enable, Callback cb);
    void fetchProductCatalogList(const QString& catalogId, int page, int limit, const QString& lastProductId, Callback cb);
    void createProductCatalog(const QString& catalogId, const QString& name, const QString& price,
                              const QString& description, const QStringList& photos, Callback cb);
    void updateProductCatalog(const QString& catalogId, const QString& productId, const QString& name,
                              const QString& price, const QString& description, const QStringList& photos,
                              qint64 createTime, Callback cb);
    void deleteProductCatalog(const QString& catalogId, const QStringList& productIds, Callback cb);
    void fetchAutoReplyList(const QString& lang, Callback cb);
    void createAutoReply(const QString& lang, const QString& content, bool enable, qint64 startTime,
                         qint64 endTime, int scope, const QStringList& uids, Callback cb);
    void updateAutoReply(const QString& lang, qint64 id, const QString& content, bool enable,
                         qint64 startTime, qint64 endTime, int scope, const QStringList& uids, Callback cb);
    void deleteAutoReply(const QString& lang, qint64 id, Callback cb);
    void reportActive(int status, Callback cb);
    void reportInactive(Callback cb);
    int activeReportIntervalMs() const;
    void getSettings(Callback cb);
    void updateSetting(const QString& type, int value, Callback cb);
    void fetchHiddenConversations(Callback cb);
    void setHiddenConversation(const QString& threadId, bool isGroup, bool hide, Callback cb);
    void updateHiddenConversPin(const QString& pinMd5, Callback cb);
    void resetHiddenConversPin(Callback cb);
    void fetchArchivedChats(Callback cb);
    void setArchivedChat(const QString& threadId, bool isGroup, bool archive, Callback cb);
    void fetchAutoDeleteChats(Callback cb);
    void setAutoDeleteChat(const QString& threadId, bool isGroup, qint64 ttl, Callback cb);
    void setGroupDeputy(const QString& groupId, const QString& memberId, bool add, Callback cb);
    void changeGroupOwner(const QString& groupId, const QString& memberId, Callback cb);
    void disperseGroup(const QString& groupId, Callback cb);
    void removeFriendAlias(const QString& friendId, Callback cb);

    void fetchGroupLink(const QString& groupId, Callback cb);
    void newGroupLink(const QString& groupId, Callback cb);
    void disableGroupLink(const QString& groupId, Callback cb);
    void fetchGroupLinkInfo(const QString& link, int memberPage, Callback cb);
    void joinGroupLink(const QString& link, Callback cb);
    void fetchPendingMembers(const QString& groupId, Callback cb);
    void reviewPendingMembers(const QString& groupId, const QStringList& memberIds, bool approve, Callback cb);
    void updateGroupSettings(const QString& groupId, const QJsonObject& setting, Callback cb);
    void fetchBlockedMembers(const QString& groupId, int page, int count, Callback cb);
    void setMembersBlocked(const QString& groupId, const QStringList& memberIds, bool blocked, Callback cb);
    void inviteToGroups(const QString& userId, const QStringList& groupIds, Callback cb);

    void fetchGroupInviteBoxList(int page, int invPerPage, Callback cb);
    void joinGroupInviteBox(const QString& groupId, Callback cb);
    void deleteGroupInviteBox(const QStringList& groupIds, bool blockFuture, Callback cb);
    void fetchRelatedFriendGroups(const QStringList& friendIds, Callback cb);
    void fetchLinkedDevices(Callback cb);
    void scanUrl(const QString& url, Callback cb);
    void sendReport(const QString& threadId, bool isGroup, int reason, const QString& content, Callback cb);
    void upgradeGroupToCommunity(const QString& groupId, Callback cb);
    void fetchBankList(Callback cb);
    void fetchBankAccounts(int page, int limit, Callback cb);
    void createBankAccount(int binBank, const QString& numAccBank, const QString& nameAccBank, Callback cb);
    void updateBankAccount(int accountId, int binBank, const QString& numAccBank, const QString& nameAccBank, Callback cb);
    void deleteBankAccount(int accountId, bool isDefault, Callback cb);
    void sendBankCard(const QString& threadId, bool isGroup, int binBank, const QString& numAccBank,
                      const QString& nameAccBank, Callback cb, const QString& cliMsgId = QString());
    void fetchMediaStorePreview(const QString& threadId, bool isSendToMe, int limit, Callback cb);

    void connectRealtime();
    void probeRealtime(int pongTimeoutMs = Timeouts::kPongWatchdogMs);
    void disconnectRealtime();
    void resumeRealtime();
    bool isRealtimePaused() const { return m_replacedByOtherClient; }
    void wsTeardown();
    QString realtimeCookieHeader() const;
    bool onWsThread() const;
    bool isRealtimeConnected() const { return m_realtimeReady; }
    void requestOldMessages(bool isGroup, const QString& lastMsgId = QString());
    void requestOldReactions(bool isGroup);
    bool canPullQueue(int cmd, int subCmd) const;

    static QList<QPair<int, int>> queuesFromAuth(const QJsonObject& auth);
    static QJsonObject globalIdDecryptParams(const QStringList& globalIds);
    static QHash<QString, QString> globalIdMapOf(const QJsonValue& data);
    static bool syncV2AckOf(const QJsonObject& frame, QString* reqId, int* err);
    static QJsonValue extractQueueCursor(const QJsonObject& data, int cmd, int subCmd);
    static QJsonObject initialPullPayload(const QJsonValue& cursor);
    static QJsonObject nextPullPage(const QJsonObject& data, int cmd, int subCmd, const QJsonValue& requested = {});
    static QJsonArray readPointsOf(const QJsonObject& data);
    static QJsonArray officialMessagesOf(const QJsonObject& data);
    struct MsgStatusEntry {
        QString uid;
        QString seenMsgId;
        QString deliveredMsgId;
    };
    static QList<MsgStatusEntry> msgStatusEntriesOf(const QJsonValue& data, const QString& myUid);
    struct PresenceUpdate {
        QString userId;
        qint64 lastOnline{0};
        int online{-1};
    };
    static std::optional<PresenceUpdate> presenceOfAction(const QJsonObject& action);
    static QPair<QString, QString> seenTargetOf(const QJsonObject& seen, const QString& myUid);
    static bool isFailoverError(int networkError, int httpStatus);
    enum class LoginStep { Unavailable, Failed, Proceed };
    static LoginStep classifyLoginHttp(int httpStatus, bool transportError);
    static LoginStep classifyLoginBody(bool outerEmpty, bool decrypted, int errorCode, bool hasSessionKey);
    static bool isWsAuthRefusalCode(int code);
    static int wsFrameErrorCode(const QJsonObject& frame);
    static int wsReconnectBaseMs(int attempt);
    static int wsReconnectDelayMs(int attempt, int jitterMs);
    static int wsAuthCooldownMs(int refusals);

signals:
    void loggedIn();
    void loginFailed(const QString& reason);
    void loginUnavailable(const QString& reason);
    void realtimeStateChanged(bool connected);
    void realtimeReplaced();
    void realtimePausedChanged(bool paused);
    void realtimeAuthRefused(int code);
    void messagesReceived(const QJsonArray& messages, bool isGroup, bool isOld, bool replayed = false);
    void reactionsReceived(const QJsonArray& reactions, bool isGroup, bool live);
    void typingReceived(const QString& threadId, const QString& userId, bool isGroup);
    void seenReceived(const QString& threadId, const QString& msgId, const QString& userId, bool isGroup);
    void deliveredReceived(const QString& threadId, const QString& msgId, bool isGroup);
    void deliveredTsReceived(const QString& threadId, qint64 ts, bool isGroup);
    void readPointsReceived(const QJsonArray& clearUnreads);
    void friendEventReceived(const QString& action, const QJsonValue& data);
    void voipControlReceived(const QJsonObject& content);
    void mobileSyncControlReceived(const QJsonObject& content);
    void syncV2RequestAcked(int err);
    void syncV2ReleaseAcked(const QString& reqId);
    void syncV2RequestSent();
    void controlReceived(const QString& actType, const QString& act, const QJsonValue& data, bool replayed);
    void friendListChanged();
    void cloudPushReceived();
    void presenceReceived(const QString& userId, qint64 lastOnline, int online);

public:
    QJsonObject productCatalogConfig() const {
        return m_serverSettings.value(QStringLiteral("features")).toObject().value(QStringLiteral("product_catalog")).toObject();
    }
    QJsonObject businessPackageConfig(const QString& feature) const {
        return m_serverSettings.value(QStringLiteral("features")).toObject().value(QStringLiteral("ba_config")).toObject()
            .value(QStringLiteral("ba_pkg_config")).toObject().value(feature).toObject();
    }
    QJsonObject kikiAssistantConfig() const {
        return m_serverSettings.value(QStringLiteral("features")).toObject().value(QStringLiteral("kiki_assistant")).toObject();
    }
    enum class InAppLinkResult { Ok, Failed, TimedOut };
    using InAppLinkCallback = std::function<void(InAppLinkResult result, int err, const QString& url)>;
    static constexpr int kInAppLinkCmd = 701;
    static QJsonObject inAppLinkPayload(const QString& domain);
    static bool inAppLinkReplyOf(const QJsonObject& body, QString* reqId, int* err, QString* url);
    int inAppLinkTimeoutMs() const;
    bool requestInAppLink(const QString& domain, InAppLinkCallback cb);
    QString addInAppLinkWaiterForTesting(InAppLinkCallback cb, int timeoutMs) {
        return addInAppLinkWaiter(std::move(cb), timeoutMs);
    }
    int inAppLinkWaiterCountForTesting() const { return m_inAppLinkWaiters.size(); }
    void setServerSettingsForTesting(const QJsonObject& settings) { m_serverSettings = settings; }
    QStringList serviceUrls(const QString& service) const;
    void setLoginInfoForTesting(const QJsonObject& info) {
        m_loginInfo = info;
        m_send2meId = info.value(QStringLiteral("send2me_id")).toString();
        if (info.contains(QStringLiteral("zpw_enk"))) {
            m_secretKey = info.value(QStringLiteral("zpw_enk")).toString();
            m_secretKeyBytes = QByteArray::fromBase64(m_secretKey.toLatin1());
        }
        if (info.contains(QStringLiteral("uid"))) m_uid = info.value(QStringLiteral("uid")).toVariant().toString();
    }
    QJsonArray splitReactionMessages(const QJsonArray& msgs, bool isGroup, bool live);

private:
    void sendPreparedGif(const QString& threadId, bool isGroup, const QString& fileName, int width, int height,
                         const QString& caption, Callback cb, const QString& sendClientId, qint64 ttl,
                         const GifUpload& prepared);
    QString serviceUrl(const QString& service) const;
    void sendApi(const QString& service, const QString& path, bool post, const QJsonObject& params, Callback cb,
                 const QHash<QString, QString>& extraQuery, int hostIndex);
    void pullServerQueues();
    void handleControls(const QJsonArray& controls, bool replayed = false);
    void handleGroupEvents(const QJsonArray& events, bool replayed);
    void emitReactionArrays(const QJsonObject& data, bool users, bool groups, bool live);
    void emitMessageBuckets(const QJsonObject& data, bool isOld, bool replayed);
    QUrl makeUrl(const QString& base, const QList<QPair<QString, QString>>& query, bool withVersion = true) const;
    void applyHeaders(QNetworkRequest& req, bool isPost = false) const;
    void handleApiReply(QNetworkReply* reply, Callback cb);
    void postMultipartFile(const QString& url, const QJsonObject& params, const QByteArray& content, Callback cb);
    void requestServerInfo(int retryCount = 0, bool signAll = false);
    QNetworkReply* startPcLoginInfo(int clientVersion, bool manualCookieSave, QByteArray* requestKey);
    QString avatarUploadBase(bool jpegOk, const Callback& cb);
    QString m_syncV2ReleaseReqId;
    void sendWs(int cmd, int subCmd, QJsonObject data, const QString& reqIdKey = QStringLiteral("req_id"));
    void enqueuePendingWsFrame(int cmd, int subCmd, QJsonObject data, const QString& reqIdKey);
    void scheduleWsReconnect();
    void onWsAuthRefused(int code);
    void onWsBinary(const QByteArray& frame);
    struct WsInboxEntry {
        QByteArray frame;
        bool ready{true};
        bool preDecoded{false};
        QJsonObject parsed;
        QJsonObject jsonData;
        bool jsonOk{false};
        QString key;
    };
    void handleWsFrame(const WsInboxEntry& entry);
    bool handleLinkFrame(int cmd, int subCmd, const QJsonObject& parsed);
    void onWsAuthenticated(const QJsonObject& parsed);
    void handleSyncV2Frame(int cmd, int subCmd, const QJsonObject& parsed);
    std::optional<QJsonObject> frameData(const WsInboxEntry& entry, const QJsonObject& parsed) const;
    void handleDataFrame(int cmd, int subCmd, const QJsonObject& data);
    bool trackQueue(int cmd, int subCmd, const QJsonObject& data);
    void rememberQueueCursor(int queueKey, const QJsonValue& cursor);
    void emitMessages(const QJsonObject& data, bool isGroup, bool isOld, bool replayed);
    void emitActions(const QJsonArray& actions);
    void emitDelivered(const QJsonArray& delivereds, bool isGroup);
    void emitSeen(const QJsonArray& seens);
    void emitGroupSeen(const QJsonArray& seens);
    QString addInAppLinkWaiter(InAppLinkCallback cb, int timeoutMs);
    void handleInAppLinkFrame(const QJsonObject& parsed, const std::optional<QJsonObject>& decodedData = std::nullopt);
    QHash<QString, InAppLinkCallback> m_inAppLinkWaiters;
    void drainWsInbox();
    void resetWsInbox();
    std::deque<std::shared_ptr<WsInboxEntry>> m_wsInbox;
    quint64 m_wsInboxGen{0};
public:
    void forgetQueueCursors();
private:
public:
    void injectWsBinaryForTesting(const QByteArray& frame) { onWsBinary(frame); }
    int wsAuthRefusalsForTesting() const { return m_wsAuthRefusals; }
    int wsReconnectRemainingMsForTesting() const { return m_wsReconnectTimer.remainingTime(); }
    void handleControlsForTesting(const QJsonArray& controls, bool replayed = false) { handleControls(controls, replayed); }
    QJsonObject earlyFileDoneForTesting(const QString& fileId) const { return m_earlyFileDone.value(fileId); }
    void applyHeadersForTesting(QNetworkRequest& req, bool isPost = false) const { applyHeaders(req, isPost); }
    int pendingWsFrameCountForTesting() const { return m_pendingWsFrames.size(); }
    QJsonValue queueCursorForTesting(int cmd, int subCmd) const { return m_queueCursors.value((cmd << 8) | subCmd); }
    void enqueuePendingWsFrameForTesting(int cmd, int subCmd, QJsonObject data,
                                         const QString& reqIdKey = QStringLiteral("req_id")) {
        enqueuePendingWsFrame(cmd, subCmd, std::move(data), reqIdKey);
    }
    void setApiPostObserverForTesting(std::function<void(const QString&, const QJsonObject&)> observer) {
        m_apiPostObserver = std::move(observer);
    }
private:
    std::function<void(const QString&, const QJsonObject&)> m_apiPostObserver;
    struct PendingWsFrame {
        int cmd{0};
        int subCmd{0};
        QJsonObject data;
        QString reqIdKey;
    };
    enum class UploadKind { Photo, File, Voice, Video, ProductPhoto };
    void uploadChunks(const QString& threadId, bool isGroup, const QString& filePath, const QString& fileName,
                      UploadKind kind, int width, int height, const QString& caption, Callback cb,
                      const QString& sendClientId = QString(), qint64 ttl = 0,
                      const QJsonObject& photoExtras = {}, UploadProgress progress = {});
    struct UploadJob;
    void pumpUpload(const std::shared_ptr<UploadJob>& job);
    void readUploadChunk(const std::shared_ptr<UploadJob>& job, int index);
    void postUploadChunk(const std::shared_ptr<UploadJob>& job, int index, const QByteArray& chunk);
    void releaseUploadChunk(const std::shared_ptr<UploadJob>& job);
    void failUpload(const std::shared_ptr<UploadJob>& job, const QString& error, int code);
    int sharefileSetting(const char* key, int fallback) const;

    QNetworkAccessManager* m_nam{nullptr};
    SessionCookieJar* m_jar{nullptr};
    QString m_imei;
    QString m_userAgent;
    QString m_language{"vi"};
    int m_apiType{kDefaultApiType};
    int m_apiVersion{kDefaultApiVersion};
    QString m_secretKey;
    QByteArray m_secretKeyBytes;
    QString m_uid;
    QJsonObject m_loginInfo;
    QString m_send2meId;
    QJsonObject m_serverSettings;
    int m_drSupportMaintenance{-1};
    static void applyUrgency(QJsonObject& params, int urgency);
    int m_drBucketId{-1};
    QJsonObject m_extraVer;

    RealtimeSocket* m_ws{nullptr};
    QTimer m_pingTimer;
    QTimer m_pongWatchdog;
    QTimer m_wsReconnectTimer;
    QTimer m_wsProbeTimer;
    QString m_cipherKey;
    QByteArray m_cipherKeyBytes;
    // The realtime WebSocket lives on a dedicated worker thread: Qt suspends
    // the main event loop when the activity stops (home screen), which would
    // kill keepalives, live message push and incoming-call signaling while
    // the app is backgrounded. Worker QThread dispatchers keep running.
    std::atomic<bool> m_realtimeReady{false};
    std::atomic<bool> m_replacedByOtherClient{false};
    QThread* m_wsThread{nullptr};
    QObject* m_wsHost{nullptr};
    QMutex m_wsMutex;
    QString m_wsCookieHeader;
    quint64 m_sessionGen{0};
    int m_wsUrlIndex{0};
    int m_wsReconnectAttempts{0};
    int m_wsAuthRefusals{0};
    QElapsedTimer m_wsAuthedAt;
    int m_wsRequestId{0};
    QString m_syncV2ReqId;
    QList<QPair<int, int>> m_serverQueues;
    QList<PendingWsFrame> m_pendingWsFrames;
    QHash<int, int> m_pullPages;
    QHash<int, QJsonValue> m_pullRequested;
    QHash<int, QJsonValue> m_queueCursors;
    QSet<int> m_catchUpCmds;
    bool m_queueCursorsLoaded{false};
    QTimer m_queueCursorSaveTimer;
    QString m_wsAttempt;
    QHash<QString, int> m_preferredHost;
    QHash<QString, std::function<void(const QJsonObject& fileData)>> m_uploadWaiters;
    QHash<QString, QJsonObject> m_earlyFileDone;
    QList<std::shared_ptr<UploadJob>> m_uploadJobs;
    int m_chunksInFlight{0};
    void setReplacedByOtherClient(bool replaced);
    void restoreQueueCursors();
    void saveQueueCursors();
    void flushQueueCursors();
    void scheduleQueueCursorSave();
};

}
