#include "zalo_client_internal.h"
#include "platform/app_settings.h"
#include "platform/qr_image_provider.h"
#include <QCollator>
#include <cmath>
#include <utility>

namespace Zalos::Core::Network {

using namespace Detail;

QString ZaloClient::backgroundOf(const QJsonObject& obj) {
    for (const char* key : {"cover", "bgavatar", "fullAvt"}) {
        const QString v = obj.value(key).toString();
        if (!v.isEmpty()) return v;
    }
    return {};
}

ZaloClient::ZaloClient(QObject* parent)
    : QObject(parent) {
    s_instance = this;
    wireUiAndLogin();
    ZaloSession* session = m_apiClient->session();
    wireSession(session);
    wireHistorySync(session);
    wireServices();
    wireSocialServices();
    wireMediaAndCalls(session);
    wireRealtimeTimers(session);
    startLogin();
}

void ZaloClient::wireUiAndLogin() {
    m_ui = new Platform::UiState(this);
    m_screenshot = new Platform::ScreenshotService(this);
    connect(m_screenshot, &Platform::ScreenshotService::hideWindowRequested, this, &ZaloClient::requestHideForScreenshot);
    connect(m_screenshot, &Platform::ScreenshotService::restoreWindowRequested, this, &ZaloClient::requestRestoreAfterScreenshot);
    connect(m_screenshot, &Platform::ScreenshotService::noticeRequested, this, &ZaloClient::notice);
    connect(m_screenshot, &Platform::ScreenshotService::sendFileRequested, this, [this](const QString& path) {
        if (m_currentConvId.isEmpty()) {
            const QString cloudId = myCloudId();
            if (!cloudId.isEmpty()) {
                openMyCloud();
            } else if (!m_conversationModel->conversations().isEmpty()) {
                const auto first = m_conversationModel->conversations().first();
                selectConversation(first.id, first.name, first.avatarUrl);
            }
        }
        if (m_currentConvId.isEmpty()) {
            emit notice(L("Hãy chọn một cuộc trò chuyện để gửi ảnh.", "Select a conversation to send the image."));
            return;
        }
        setCurrentNavigationTab(QStringLiteral("messages"));
        sendFile(path);
    });
    connect(m_screenshot, &Platform::ScreenshotService::addToDraftRequested, this, [this](const QString& path) {
        const bool chatAlreadyActive = (m_currentNavigationTab == QLatin1String("messages") && !m_currentConvId.isEmpty());
        if (m_currentConvId.isEmpty()) {
            const QString cloudId = myCloudId();
            if (!cloudId.isEmpty()) {
                openMyCloud();
            } else if (!m_conversationModel->conversations().isEmpty()) {
                const auto first = m_conversationModel->conversations().first();
                selectConversation(first.id, first.name, first.avatarUrl);
            }
        }
        if (m_currentConvId.isEmpty()) {
            emit notice(L("Hãy chọn một cuộc trò chuyện để đính kèm ảnh.", "Select a conversation to attach the image."));
            return;
        }
        setCurrentNavigationTab(QStringLiteral("messages"));
        const QVariantMap item = fileInfoForUrl(path);
        if (chatAlreadyActive) {
            emit clipboardAttachmentsReady({item});
        } else {
            m_pendingDraftAttachments.append(item);
        }
        emit notice(L("Đã đưa ảnh chụp vào ô soạn thảo", "Added screenshot to composer"));
    });
    m_voicePlayback = new Media::VoicePlayback(this);
    m_voicePlayback->setNextLookup([this](const QString& msgId) { return nextVoiceAfter(msgId); });
    m_voicePlayback->setLocalPathLookup([this](const QString& url) {
        return m_mediaArchive ? m_mediaArchive->localPathForUrl(url) : QString();
    });
    m_voicePlayback->setLocalizer([this](const QString& vi, const QString& en) { return L(vi, en); });
    connect(m_voicePlayback, &Media::VoicePlayback::notice, this, &ZaloClient::notice);
    connect(m_voicePlayback, &Media::VoicePlayback::fallbackOpenRequested, this,
            [this](const QString& url, const QString& fileName, const QString& goneText) {
                openRemoteFile(url, fileName, goneText, true);
            });
    QObject::connect(this, &QObject::destroyed, [](QObject* gone) {
        if (static_cast<QObject*>(s_instance) == gone) {
            s_instance = nullptr;
            Platform::AvatarImageProvider::setLocalMediaResolver({});
        }
    });
    QPointer<ZaloClient> pickerOwner(this);
    Platform::FilePicker::setUnavailableHandler([pickerOwner]() {
        if (!pickerOwner) return;
        emit pickerOwner->notice(pickerOwner->L(
            "Không mở được hộp thoại chọn tệp. Hãy cài gói xdg-desktop-portal-gtk, zenity hoặc kdialog rồi thử lại.",
            "Couldn't open the file chooser. Install the xdg-desktop-portal-gtk, zenity or kdialog package and try again."));
    });
    m_conversationModel = new Models::ConversationModel(this);
    m_menuState = new Views::ConversationMenuState(this);
    m_conversationModel->setCategoryFilter(QString());
    m_messageModel = new Models::MessageModel(this);
    m_contactModel = new Models::ContactModel(this);
    m_offlineStore = new Offline::ZaloOfflineStore(this);
    m_apiClient = new ZaloApiClient(this);

    m_userLookupTimer = new QTimer(this);
    m_userLookupTimer->setSingleShot(true);
    m_userLookupTimer->setInterval(400);
    connect(m_userLookupTimer, &QTimer::timeout, this, &ZaloClient::resolveUnknownUsers);
    m_compositeLookupTimer = new QTimer(this);
    m_compositeLookupTimer->setSingleShot(true);
    m_compositeLookupTimer->setInterval(400);
    connect(m_compositeLookupTimer, &QTimer::timeout, this, &ZaloClient::lookupCompositeMembers);
    m_messageModel->setSenderResolver([this](const QString& uid) {
        return qMakePair(displayNameOf(uid), m_users.value(uid).avatar);
    });
    connect(m_messageModel, &QAbstractItemModel::rowsInserted, this,
            [this](const QModelIndex&, int first, int last) { queueUnknownSenders(first, last); });
    connect(m_messageModel, &QAbstractItemModel::modelReset, this,
            [this]() { queueUnknownSenders(0, m_messageModel->rowCount() - 1); });

    connect(m_apiClient, &ZaloApiClient::qrTokenGenerated, this, [this](const QString& qrUrl, const QString& token) {
        m_qrImageUrl = qrUrl;
        m_qrCodeData = token;
        m_qrLoginStep = 0;
        m_qrSecondsRemaining = kQrLifetimeSeconds;
        if (m_qrTimer && !m_qrTimer->isActive()) m_qrTimer->start(1000);
        emit qrCodeChanged();
        emit qrTimerTick();
        emit qrLoginStepChanged();
        generateQrMatrix();
    });
    connect(m_apiClient, &ZaloApiClient::qrScanned, this, [this](const QString& displayName, const QString& avatarUrl) {
        m_qrLoginStep = 1;
        m_scannedUserName = displayName;
        m_scannedUserAvatar = avatarUrl;
        emit qrLoginStepChanged();
    });
    connect(m_apiClient, &ZaloApiClient::qrConfirmed, this, [this]() {
        m_isLoggingIn = true;
        emit loginStateChanged();
        setLoginStatus(L("Đã xác nhận trên điện thoại. Đang đăng nhập...", "Confirmed on your phone. Signing in..."), false);
    });
    connect(m_apiClient, &ZaloApiClient::qrDeclined, this, [this]() {
        setLoginStatus(L("Đăng nhập đã bị từ chối trên điện thoại.", "The sign-in was declined on your phone."), true);
        refreshQrCode();
    });
    connect(m_apiClient, &ZaloApiClient::qrExpired, this, [this]() {
        if (!m_isLoggedIn) refreshQrCode();
    });
    connect(m_apiClient, &ZaloApiClient::qrFailed, this, [this](const QString& reason) {
        m_qrImageUrl.clear();
        emit qrCodeChanged();
        setLoginStatus(L("Không tải được mã QR. Vui lòng kiểm tra kết nối mạng rồi bấm \"Lấy mã mới\".",
                         "Couldn't load the QR code. Check your connection and press \"Get new code\"."), true);
    });

    connect(m_apiClient, &ZaloApiClient::credentialsUnavailable, this, [this](const QString& reason) {
        m_isLoggingIn = false;
        emit loginStateChanged();
        QString msg;
        if (reason == "no_secret_key") {
            msg = L("Không đọc được khóa bảo mật của trình duyệt. Hãy mở khóa ví/khóa hệ thống rồi thử lại.",
                    "Couldn't read the browser's encryption key. Unlock your system keyring and try again.");
        } else if (reason == "no_device_id") {
            msg = L("Không tìm thấy mã thiết bị Zalo Web trong trình duyệt. Hãy mở chat.zalo.me một lần rồi thử lại.",
                    "No Zalo Web device id found in the browser. Open chat.zalo.me once and try again.");
        } else {
            msg = L("Không tìm thấy phiên Zalo Web đang đăng nhập trong trình duyệt.",
                    "No signed-in Zalo Web session was found in your browser.");
        }
        setLoginStatus(msg, true);
    });
}

void ZaloClient::wireSession(ZaloSession* session) {
    connect(session, &ZaloSession::loggedIn, this, &ZaloClient::onSessionLoggedIn);
    connect(session, &ZaloSession::loginFailed, this, &ZaloClient::onSessionLoginFailed);
    connect(session, &ZaloSession::loginUnavailable, this, &ZaloClient::onSessionLoginUnavailable);
    m_restoreRetryTimer = new QTimer(this);
    m_restoreRetryTimer->setSingleShot(true);
    connect(m_restoreRetryTimer, &QTimer::timeout, this, [this]() {
        if (m_isLoggedIn || !m_restoringSession) return;
        setLoginStatus(L("Đang kết nối tới máy chủ...", "Connecting to the server..."), false);
        if (!m_apiClient->restoreSavedSession(m_appLanguage)) onSessionLoginFailed(QStringLiteral("no_credentials"));
    });
    watchConnectivity();
    connect(session, &ZaloSession::messagesReceived, this, &ZaloClient::handleIncomingMessages);
    connect(session, &ZaloSession::reactionsReceived, this, &ZaloClient::handleReactions);
    connect(this, &ZaloClient::currentConversationChanged, this, &ZaloClient::refreshUnreadReactions);
    connect(session, &ZaloSession::typingReceived, this, &ZaloClient::handleTyping);
    connect(session, &ZaloSession::seenReceived, this, &ZaloClient::handleSeen);
    connect(session, &ZaloSession::deliveredReceived, this, &ZaloClient::handleDeliveredReceipt);
    connect(session, &ZaloSession::friendEventReceived, this, [this](const QString& act, const QJsonValue& data) {
        const QJsonObject obj = data.toObject();
        const QString fromUid = idOf(obj.value(QStringLiteral("fromUid")));
        const QString toUid = idOf(obj.value(QStringLiteral("toUid")));
        if (act == QLatin1String("req_v2")) {
            if (!fromUid.isEmpty() && fromUid != m_myUid
                && (toUid.isEmpty() || toUid == m_myUid)
                && !m_friendIds.contains(fromUid)) {
                m_pendingFriendRequestNotifyUids.insert(fromUid);
            }
            refreshSentFriendRequests();
        } else if (act == QLatin1String("undo_req") || act == QLatin1String("reject") || act == QLatin1String("add")) {
            const QString targetUid = !fromUid.isEmpty() ? fromUid : idOf(data);
            if (!targetUid.isEmpty()) {
                m_pendingFriendRequestNotifyUids.remove(targetUid);
                m_knownFriendRequestIds.remove(targetUid);
                if (m_notifications) m_notifications->close(QStringLiteral("friend_request:") + targetUid);
            }
            if (act != QLatin1String("add")) refreshSentFriendRequests();
        }
        refreshFriendRequests();
        m_friendEventDebounce->start();
    });
    connect(session, &ZaloSession::mobileSyncControlReceived, this, &ZaloClient::handleMobileSyncControl);
}

void ZaloClient::wireHistorySync(ZaloSession* session) {
    m_historySync = new Sync::MobileHistorySync(session, this);
    connect(session, &ZaloSession::syncV2RequestAcked, m_historySync, &Sync::MobileHistorySync::onV2RequestAcked);
    connect(session, &ZaloSession::syncV2RequestSent, m_historySync, &Sync::MobileHistorySync::onV2RequestSent);
    m_historySync->setStoreHooks(
        [this](const QString& key) { return cacheUsable() ? m_offlineStore->metaValue(key) : QString(); },
        [this](const QString& key, const QString& value) {
            if (cacheUsable()) m_offlineStore->setMetaValue(key, value);
        });
    m_historySync->setCheckpointStore(
        [this]() { return cacheUsable() ? m_offlineStore->syncCheckpoints() : QHash<QString, qint64>{}; },
        [this](const QHash<QString, qint64>& marks) {
            if (cacheUsable()) m_offlineStore->saveSyncCheckpoints(marks);
        });
    connect(m_historySync, &Sync::MobileHistorySync::stateChanged, this,
            [this](int state, const QString& status, int progress) {
                setMobileSyncState(state, status, progress);
                if (state == Sync::MobileHistorySync::Idle) refreshPhoneImportedThreads();
                if (state == Sync::MobileHistorySync::Done || state == Sync::MobileHistorySync::Failed) {
                    refreshPhoneImportedThreads();
                    emit notice(status);
                    releaseFreedMemory();
                }
            });
    connect(m_historySync, &Sync::MobileHistorySync::messagesImported, this,
            [this](const QJsonArray& imported, bool isGroup) {
                int alreadySaved = 0;
                QHash<QString, QString> senderFixes;
                const QJsonArray fresh =
                    m_offlineStore ? Sync::MobileHistorySync::withoutSavedMessages(
                                         imported,
                                         m_offlineStore->savedMessageSenders(Sync::MobileHistorySync::messageIdsOf(imported)),
                                         m_historySync->importingFromV2(), &alreadySaved, &senderFixes)
                                   : imported;
                const QJsonArray messages = withoutServerCopies(fresh, isGroup, &alreadySaved);
                const int sendersFixed = applyCorrectedSenders(senderFixes);
                const auto before = m_offlineStore ? m_offlineStore->saveStats() : Offline::ZaloOfflineStore::SaveStats{};
                const QHash<QString, int> dropsBefore = m_ingestDrops;
                if (!messages.isEmpty()) {
                    m_phoneImporting = true;
                    handleIncomingMessages(messages, isGroup, true);
                    m_phoneImporting = false;
                }
                QHash<QString, int> dropsDelta;
                if (alreadySaved > 0) dropsDelta.insert(QStringLiteral("already_saved"), alreadySaved);
                if (sendersFixed > 0) dropsDelta.insert(QStringLiteral("sender_fixed"), sendersFixed);
                for (auto it = m_ingestDrops.cbegin(); it != m_ingestDrops.cend(); ++it) {
                    const int d = it.value() - dropsBefore.value(it.key());
                    if (d > 0) dropsDelta.insert(it.key(), d);
                }
                m_historySync->recordIngestDelta(dropsDelta);
                if (!m_offlineStore) return;
                const auto after = m_offlineStore->saveStats();
                m_historySync->recordStoreDelta(after.inserted - before.inserted, after.updated - before.updated,
                                                after.deduped - before.deduped, after.failed - before.failed);
            });
    connect(session, &ZaloSession::readPointsReceived, this, &ZaloClient::applyReadPoints);
    connect(session, &ZaloSession::controlReceived, this, &ZaloClient::handleSyncControl);
}

void ZaloClient::wireServices() {
    m_labelDebounce = new QTimer(this);
    m_labelDebounce->setSingleShot(true);
    m_labelDebounce->setInterval(1000);
    connect(m_labelDebounce, &QTimer::timeout, this, &ZaloClient::loadLabels);
    m_memoryTrimTimer = new QTimer(this);
    m_memoryTrimTimer->setSingleShot(true);
    m_memoryTrimTimer->setInterval(1500);
    connect(m_memoryTrimTimer, &QTimer::timeout, this, &ZaloClient::memoryTrimRequested);
    m_readPointSyncTimer = new QTimer(this);
    m_readPointSyncTimer->setSingleShot(true);
    connect(m_readPointSyncTimer, &QTimer::timeout, this, &ZaloClient::syncReadPoints);
    m_profileRefreshTimer = new QTimer(this);
    m_profileRefreshTimer->setInterval(15 * 60 * 1000);
    connect(m_profileRefreshTimer, &QTimer::timeout, this, [this]() {
        if (!m_isLoggedIn) return;
        loadAccountData();
        loadAliases();
        scheduleReadPointSync();
    });

    m_scheduler = new MessageScheduler(this);
    m_scheduler->setReadyCheck([this]() { return m_isLoggedIn; });
    m_scheduler->setSender([this](const QString& convId, bool isGroup, const QString& text,
                                  std::function<void(bool, const QString&)> done) {
        m_lastClientId = qMax(QDateTime::currentMSecsSinceEpoch(), m_lastClientId + 1);
        m_apiClient->session()->sendText(convId, isGroup, text,
            [this, done](bool ok, const QJsonValue&, const QString& error, int code) {
                done(ok, ok ? QString() : friendlyError(error, code));
            }, QString::number(m_lastClientId));
    });
    connect(m_scheduler, &MessageScheduler::changed, this, &ZaloClient::scheduledMessagesChanged);
    connect(m_scheduler, &MessageScheduler::sendFailed, this, [this](const QString& error) {
        emit notice(L("Tin nhắn hẹn giờ chưa gửi được: ", "A scheduled message failed: ") + friendlyError(error));
    });

    m_sound = new Platform::SoundEngine(this);
    connect(m_sound, &Platform::SoundEngine::playingChanged, this, [this](bool playing) {
        if (playing || !m_isPreviewPlaying || !Platform::SoundEngine::isSystemKey(m_currentPreviewSound)) return;
        if (m_previewTimer) m_previewTimer->stop();
        m_isPreviewPlaying = false;
        m_currentPreviewSound.clear();
        emit previewPlayingChanged();
    });

    m_shortcuts = new Platform::ShortcutMap(this);
    m_screenshotShortcut = new Views::ShortcutKeysView(this);
    m_screenshotShortcut->apply(m_shortcuts->keys(QStringLiteral("app.screenshot")));
    m_chatSearchShortcut = new Views::ShortcutKeysView(this);
    m_chatSearchShortcut->apply(m_shortcuts->keys(QStringLiteral("chat.search")));
    m_appLock = new Platform::AppLock(this);
    connect(m_appLock, &Platform::AppLock::lockedChanged, this, &ZaloClient::flushPendingDeepLink);
    connect(this, &ZaloClient::loginStateChanged, this, &ZaloClient::flushPendingDeepLink, Qt::QueuedConnection);
    m_updates = new UpdateController([this](const QString& vi, const QString& en) { return L(vi, en); }, this);
    m_pendingDeleteTimer = new QTimer(this);
    m_pendingDeleteTimer->setSingleShot(true);
    m_pendingDeleteTimer->setInterval(5000);
    connect(m_pendingDeleteTimer, &QTimer::timeout, this, &ZaloClient::commitPendingDelete);
    m_pendingRecallTimer = new QTimer(this);
    m_pendingRecallTimer->setSingleShot(true);
    m_pendingRecallTimer->setInterval(5000);
    connect(m_pendingRecallTimer, &QTimer::timeout, this, &ZaloClient::commitPendingRecall);
    m_storage = new Platform::StorageManager(this);
    m_mediaArchive = new Offline::MediaArchive(this);
    m_dataTransfer = new Offline::DataTransfer(m_offlineStore, m_mediaArchive, this);
    m_dataTransfer->setAppVersion(appVersion());
    m_dataTransfer->setPcKeyProvider([this](const QString& owner, Offline::DataTransfer::PcKeyResult done) {
        auto* activeSession = m_isLoggedIn && !m_isOfflineMode ? m_apiClient->session() : nullptr;
        if (activeSession) activeSession->fetchPcBackupKey(owner, std::move(done));
        else done({});
    });
    m_dataTransfer->setHiddenThreadsProvider([this]() { return m_hiddenChats->threads(); });
    m_offlineStore->setArchivedLookup(archivedUrl());
    m_dataTransfer->setAttachmentsRestoredHook([this](const QVector<Offline::ZaloOfflineStore::AttachmentCandidate>& restored) {
        for (const auto& item : restored)
            m_messageModel->setAttachment(item.convId, item.messageId, item.mediaUrl, item.href, item.fileSize);
    });
    m_dataTransfer->setImportRefreshHook([this]() {
        if (!m_offlineStore || !m_offlineStore->isDatabaseOpen()) return;
        hydrateProfilesFromStore();
        hydrateConversations();
        m_offlineStore->setMetaValue(QStringLiteral("parse_version"), QStringLiteral("0"));
        migrateCachedParses();
        if (!m_currentConvId.isEmpty()) {
            m_cacheMerged.remove(m_currentConvId);
            mergeCachedThread(m_currentConvId);
        }
    });
    {
        QPointer<Offline::MediaArchive> archive(m_mediaArchive);
        Platform::AvatarImageProvider::setLocalMediaResolver([archive](const QString& url) {
            return archive ? archive->localPathForUrl(url) : QString();
        });
    }
    connect(m_mediaArchive, &Offline::MediaArchive::mediaArchived, m_storage, &Platform::StorageManager::usageChanged);
    connect(m_dataTransfer, &Offline::DataTransfer::exportFinished, this, [this](bool, const QString&, const QString& msg) {
        if (!msg.isEmpty()) emit notice(msg);
    });
    connect(m_dataTransfer, &Offline::DataTransfer::importFinished, this, [this](bool, int, int, const QString& msg) {
        if (!msg.isEmpty()) emit notice(msg);
    });
}

void ZaloClient::wireSocialServices() {
    {
        GroupAdmin::Hooks hooks{baseHooks()};
        hooks.myRole = [this](const QString& id) { return myGroupRole(id); };
        hooks.isMember = [this](const QString& id) { return m_groupIds.contains(id); };
        hooks.groupChanged = [this](const QString& id) {
            if (m_isLoggedIn) loadGroupInfo({id});
        };
        hooks.openGroup = [this](const QString& id, const QString& name, const QString& avatar) {
            selectConversation(id, name, avatar);
        };
        m_groupAdmin = new GroupAdmin(std::move(hooks), this);
    m_social = new Views::SocialViews(this);
    m_sidebarLookupUser = new Views::SocialUserView(this);
    connect(this, &ZaloClient::sentFriendRequestsChanged, this, [this] { m_social->setSentRequests(m_sentFriendRequests); });
    connect(this, &ZaloClient::groupInvitesChanged, this, [this] { m_social->setGroupInvites(m_groupInvites); });
    connect(this, &ZaloClient::friendRecommendationsChanged, this, [this] { m_social->setFriendRecommendations(m_friendRecommendations); });
    connect(m_groupAdmin, &GroupAdmin::pendingChanged, this, [this] { m_social->setGroupPending(m_groupAdmin->pending()); });
    connect(m_groupAdmin, &GroupAdmin::blockedChanged, this, [this] { m_social->setGroupBlocked(m_groupAdmin->blocked()); });
    connect(m_groupAdmin, &GroupAdmin::joinChanged, this, [this] { m_social->setGroupPreview(m_groupAdmin->preview()); });
    connect(m_groupAdmin, &GroupAdmin::settingsChanged, this, [this] { m_social->setGroupSettings(m_groupAdmin->settings()); });
    }
    m_composer = new Models::RichComposer(this);
    {
        LabelManager::Hooks hooks{baseHooks()};
        hooks.isGroup = [this](const QString& id) { return isGroupThread(id); };
        hooks.apply = [this](const QHash<QString, QVariantMap>& map) { m_conversationModel->applyLabels(map); };
        hooks.persist = [this](const QJsonObject& snapshot) {
            if (m_offlineStore) {
                m_offlineStore->setMetaValue(
                    QStringLiteral("labels_cache"),
                    QString::fromUtf8(QJsonDocument(snapshot).toJson(QJsonDocument::Compact)));
            }
        };
        m_labelManager = new LabelManager(std::move(hooks), this);
    m_labelRows = new Views::LabelRowsView(m_labelManager, this);
    }
    m_bankDirectory = new BankDirectory(this);
    m_bankAccountList = new Views::BankAccountListView(this);
    {
        BusinessTools::Hooks hooks{baseHooks()};
        hooks.myUid = [this]() { return m_myUid; };
        hooks.language = [this]() { return m_appLanguage; };
        m_business = new BusinessTools(std::move(hooks), m_ui, this);
    }
    {
        StickerStore::Hooks hooks{baseHooks()};
        hooks.fetchBytes = [this](const QString& url, std::function<void(const QByteArray&, const QString&)> done) {
            fetchBytes(url, std::move(done));
        };
        hooks.send = [this](qint64 id, qint64 cateId, int type) { sendStickerItem(id, cateId, type); };
        hooks.account = [this]() { return m_myUid; };
        m_stickerStore = new StickerStore(std::move(hooks), this);
    }
    m_emojiCatalog = new Models::EmojiCatalog(this);
    {
        PinBoard::Hooks hooks{baseHooks()};
        hooks.isGroup = [this](const QString& id) { return isGroupThread(id); };
        hooks.rawMessage = [this](const QString& msgId) { return rawMessage(msgId); };
        hooks.myUid = [this]() { return m_myUid; };
        hooks.myName = [this]() { return m_userName; };
        hooks.displayName = [this](const QString& uid) { return displayNameOf(uid); };
        m_pinBoard = new PinBoard(std::move(hooks), this);
        m_messageSearch = new Models::MessageSearchModel([this](const QString& query) {
            QVector<Models::MessageSearchModel::Hit> out;
            if (!cacheUsable()) return out;
            for (const auto& h : m_offlineStore->searchMessages(query, QString(), 80)) {
                if (m_hiddenChats->contains(h.convId)) continue;
                const Models::ConversationItem conv = m_conversationModel->conversation(h.convId);
                if (conv.id.isEmpty()) continue;
                out.append({h.msgId, h.convId, conv.name, conv.avatarUrl, conv.isGroup, h.senderName, h.text, h.ts});
                if (out.size() >= 50) break;
            }
            return out;
        }, this);
        m_peopleSearch = new Models::MessageSearchModel([this](const QString& query) {
            QVector<Models::MessageSearchModel::Hit> out;
            const QStringList terms = Models::foldTerms(query);
            if (terms.isEmpty()) return out;
            auto add = [&](const QString& id, const Profile& p, bool isGroup, const QString& label) {
                if (id.isEmpty() || p.name.isEmpty() || id == m_myUid || m_hiddenChats->contains(id)) return;
                if (!m_conversationModel->conversation(id).id.isEmpty()) return;
                if (!Models::containsAllTerms(Models::foldForSearch(p.name), terms)) return;
                const QString sub = isGroup ? (p.memberCount > 0 ? L("Nhóm · %1 thành viên", "Group · %1 members").arg(p.memberCount)
                                                                 : L("Nhóm", "Group"))
                                            : label;
                out.append({QString(), id, p.name, p.avatar, isGroup, QString(), sub, 0});
            };
            QSet<QString> seen;
            for (auto it = m_groups.cbegin(); it != m_groups.cend(); ++it) {
                seen.insert(it.key());
                add(it.key(), it.value(), true, QString());
            }
            for (const QString& uid : std::as_const(m_friendIds)) {
                seen.insert(uid);
                add(uid, m_users.value(uid), false, L("Bạn bè", "Friend"));
            }
            for (auto it = m_users.cbegin(); it != m_users.cend(); ++it) {
                if (seen.contains(it.key())) continue;
                add(it.key(), it.value(), false, L("Người dùng đã biết", "Known user"));
            }
            std::stable_sort(out.begin(), out.end(), [](const auto& a, const auto& b) {
                if (a.isGroup != b.isGroup) return a.isGroup;
                return QString::localeAwareCompare(a.convName, b.convName) < 0;
            });
            if (out.size() > 30) out.resize(30);
            return out;
        }, this, 1);
        m_hiddenChats = new HiddenChats(m_apiClient, this);
        m_hiddenChats->setHooks({[this]() { return m_isLoggedIn; },
                                 [this](const QString& vi, const QString& en) { return L(vi, en); },
                                 [this](const QString& error) { return friendlyError(error); }});
        connect(m_hiddenChats, &HiddenChats::threadsChanged, this, [this]() {
            m_conversationModel->setHiddenThreads(m_hiddenChats->threads());
            emit conversationFlagsChanged();
        });
        connect(m_hiddenChats, &HiddenChats::dropRequested, this, &ZaloClient::dropHiddenConversationsLocally);
        connect(m_hiddenChats, &HiddenChats::notice, this, &ZaloClient::notice);
        m_hiddenSearch = new Models::MessageSearchModel([this](const QString& query) {
            QVector<Models::MessageSearchModel::Hit> out;
            if (!m_hiddenChats->verifyPin(query.trimmed())) return out;
            for (const QString& id : std::as_const(m_hiddenChats->threads())) {
                const Models::ConversationItem conv = m_conversationModel->conversation(id);
                const bool isGroup = conv.id.isEmpty() ? isGroupThread(id) : conv.isGroup;
                QString name = conv.name;
                if (name.isEmpty()) name = isGroup ? m_groups.value(id).name : displayNameOf(id);
                if (name.isEmpty()) name = isGroup ? L("Nhóm chưa đặt tên", "Unnamed group") : L("Người dùng Zalo", "Zalo user");
                out.append({QString(), id, name, conv.avatarUrl, isGroup, QString(), conv.lastMessage, conv.lastTs});
            }
            std::stable_sort(out.begin(), out.end(), [](const auto& a, const auto& b) { return a.ts > b.ts; });
            return out;
        }, this, 4);
        auto syncHiddenReveal = [this]() {
            m_conversationModel->setHiddenPinReveal(m_hiddenChats->verifyPin(m_conversationModel->searchQuery().trimmed()));
        };
        connect(m_conversationModel, &Models::ConversationModel::filterChanged, this, syncHiddenReveal);
        connect(m_hiddenChats, &HiddenChats::pinChanged, this, syncHiddenReveal);
        connect(this, &ZaloClient::currentConversationChanged, this, [this]() {
            m_hiddenChats->relockUnless(m_currentConvId);
        });
        connect(m_pinBoard, &PinBoard::pinsChanged, this, &ZaloClient::pinnedMessageChanged);
        connect(this, &ZaloClient::currentConversationChanged, this, [this]() {
            if (m_loadingHistory) { m_loadingHistory = false; emit historyLoadingChanged(); }
            m_pinBoard->setCurrent(currentConversationIsCloud() ? QString() : m_currentConvId);
            if (m_currentConvId == m_remindersConvId) return;
            m_remindersConvId = m_currentConvId;
            loadReminders();
        });
        connect(this, &ZaloClient::currentConversationChanged, this, &ZaloClient::composerStateChanged);
        connect(this, &ZaloClient::currentConversationChanged, this, &ZaloClient::conversationStatusChanged);
        connect(this, &ZaloClient::currentConversationChanged, this, &ZaloClient::currentConversationBackgroundChanged);
        connect(this, &ZaloClient::loginStateChanged, this, [this, wasLoggedIn = false]() mutable {
            if (m_isLoggedIn) m_pinBoard->reload();
            if (m_isLoggedIn && !wasLoggedIn && !m_currentConvId.isEmpty()) loadReminders();
            wasLoggedIn = m_isLoggedIn;
        });
    }
}

void ZaloClient::wireMediaAndCalls(ZaloSession* session) {
    m_voiceRecorder = new Media::VoiceRecorder(this);
    connect(m_voiceRecorder, &Media::VoiceRecorder::recordingChanged, this, [this]() {
        if (m_voiceRecorder->recording()) m_voiceTarget = m_currentConvId;
    });
    connect(m_voiceRecorder, &Media::VoiceRecorder::finished, this, [this](const QString& path, int durationMs) {
        sendVoiceMessage(m_voiceTarget, path, durationMs);
    });
    connect(m_voiceRecorder, &Media::VoiceRecorder::failed, this, [this](const QString& reason) {
        if (reason == QLatin1String("no_microphone")) emit notice(L("Không tìm thấy micro.", "No microphone found."));
        else if (reason == QLatin1String("no_multimedia"))
            emit notice(L("Máy này thiếu thành phần ghi âm nên chưa ghi âm được. Hãy cập nhật hoặc cài lại Zalos.",
                          "This computer is missing the recording component, so recording is unavailable. Update or reinstall Zalos."));
        else if (reason == QLatin1String("no_aac_encoder"))
            emit notice(L("Máy này chưa lưu được định dạng tin nhắn thoại nên chưa ghi âm được. Hãy cập nhật hoặc cài lại Zalos.",
                          "This computer can't save the voice message format, so recording is unavailable. Update or reinstall Zalos."));
        else {
            emit notice(L("Ghi âm thất bại. Vui lòng thử lại.", "Recording failed. Please try again."));
        }
    });

    m_notifications = new Platform::DesktopNotifications(this);
    connect(m_notifications, &Platform::DesktopNotifications::actionInvoked, this, &ZaloClient::onNotificationAction);
    connect(m_notifications, &Platform::DesktopNotifications::replied, this, [this](const QString& key, const QString& text) {
        if (!key.startsWith(QLatin1String("thread:")) || m_appLock->locked()) return;
        const QString convId = key.mid(7);
        const QString clean = text.trimmed();
        if (clean.isEmpty()) return;
        sendTextTo(convId, isGroupThread(convId), clean, {}, {}, {});
        markThreadRead(convId);
    });

    m_calls = new Call::CallBridge(session, this);
    m_calls->setProfileResolver([this](const QString& uid) {
        const Profile p = m_users.value(uid);
        return qMakePair(p.name, p.avatar);
    });
    connect(session, &ZaloSession::voipControlReceived, m_calls, &Call::CallBridge::handleVoipControl);
    connect(m_calls, &Call::CallBridge::stateChanged, this, [this]() {
        const QString phase = m_calls->phase();
        m_appLock->setCallActive(!phase.isEmpty() && phase != QLatin1String("ended"));
        const QString prevPhase = m_lastCallPhase;
        m_lastCallPhase = phase;
        if (phase == "incoming") {
            m_sound->play("ringtone", m_selectedRingtone, true);
            if (prevPhase != "incoming" && !m_windowVisible) emit windowActivationRequested(QString());
        } else if (phase == "outgoing") {
            m_sound->play("ringback", m_selectedRingback, true);
        } else {
            if (m_sound->isPlaying() && !m_isPreviewPlaying) m_sound->stop();
            if (phase == "ended" && !prevPhase.isEmpty() && prevPhase != "ended" && prevPhase != "incoming"
                && m_notifySound) {
                m_sound->play("notification", "call_end", false);
            }
        }
        if (phase != "incoming") m_notifications->close(QStringLiteral("call"));
        syncCallTrayState();
    });
    connect(m_calls, &Call::CallBridge::cameraStateChanged, this, &ZaloClient::syncCallTrayState);
    connect(m_calls, &Call::CallBridge::incomingCall, this, [this](const QString& name) {
        notifyIncomingCallDbus(name);
    });
    connect(m_calls, &Call::CallBridge::callFinished, this,
            [this](const QString& peerId, bool outgoing, int seconds, bool isVideo, bool groupCall) {
        if (groupCall && (peerId.isEmpty() || !isGroupThread(peerId))) return;
        const QString targetId = peerId.isEmpty() ? m_currentConvId : peerId;
        const bool isGroup = groupCall || (!targetId.isEmpty() && isGroupThread(targetId));
        if (!targetId.isEmpty()) {
            const qint64 now = QDateTime::currentMSecsSinceEpoch();
            {
                Models::MessageItem item;
                item.id = groupCall ? QStringLiteral("gcall-%1-%2").arg(now).arg(qHash(targetId), 0, 16)
                                    : QStringLiteral("local-call-%1").arg(now);
                item.messageType = "call";
                item.isMine = outgoing;
                item.senderId = outgoing ? (m_myUid.isEmpty() ? "0" : m_myUid) : targetId;
                item.senderName = outgoing ? L("Tôi", "Me") : displayNameOf(targetId);
                item.ts = now;
                item.timeStr = QDateTime::fromMSecsSinceEpoch(now).toString("HH:mm");
                const bool video = isVideo;
                const bool missed = seconds <= 0;
                if (missed) {
                    if (outgoing) {
                        item.text = video ? L("Cuộc gọi video đi đã hủy", "Canceled outgoing video call")
                                          : L("Cuộc gọi thoại đi đã hủy", "Canceled outgoing voice call");
                    } else {
                        item.text = video ? L("Cuộc gọi video nhỡ", "Missed video call")
                                          : L("Cuộc gọi thoại nhỡ", "Missed voice call");
                    }
                } else {
                    item.text = outgoing ? (video ? L("Cuộc gọi video đi", "Outgoing video call")
                                                  : L("Cuộc gọi thoại đi", "Outgoing voice call"))
                                         : (video ? L("Cuộc gọi video đến", "Incoming video call")
                                                  : L("Cuộc gọi thoại đến", "Incoming voice call"));
                }
                QString duration;
                if (!missed && seconds > 0) {
                    duration = seconds >= 60 ? L("%1 phút %2 giây", "%1 min %2 s").arg(seconds / 60).arg(seconds % 60)
                                             : L("%1 giây", "%1 s").arg(seconds);
                }
                item.extra = {{"video", video}, {"missed", missed}, {"outgoing", outgoing}, {"seconds", seconds},
                              {"duration", duration}, {"group", isGroup}};
                mergeCachedThread(targetId);
                touchResidentThread(targetId);
                m_messageModel->mergeMessages(targetId, {item});
                if (groupCall && m_offlineStore) m_offlineStore->saveMessage(targetId, item, {}, true);
                m_conversationModel->recordMessage(targetId, "[" + item.text + "]",
                                                  outgoing ? L("Bạn: ", "You: ") : (item.senderName + ": "), now, false);
            }
        }
        if (m_isLoggedIn && m_apiClient && m_apiClient->session()) {
            const QPointer<ZaloClient> self(this);
            QTimer::singleShot(800, this, [this, self, isGroup]() {
                if (!self || !m_isLoggedIn || !m_apiClient || !m_apiClient->session()) return;
                if (m_apiClient->session()->isRealtimeConnected()) {
                    m_apiClient->session()->requestOldMessages(isGroup, QString());
                }
            });
        }
    });
}

void ZaloClient::wireRealtimeTimers(ZaloSession* session) {
    m_presenceTimer = new QTimer(this);
    m_presenceTimer->setInterval(45000);
    connect(m_presenceTimer, &QTimer::timeout, this, &ZaloClient::refreshPresence);

    m_friendEventDebounce = new QTimer(this);
    m_friendEventDebounce->setSingleShot(true);
    m_friendEventDebounce->setInterval(1000);
    connect(m_friendEventDebounce, &QTimer::timeout, this, &ZaloClient::refreshContacts);

    m_rebuildContactsTimer = new QTimer(this);
    m_rebuildContactsTimer->setSingleShot(true);
    m_rebuildContactsTimer->setInterval(40);
    connect(m_rebuildContactsTimer, &QTimer::timeout, this, &ZaloClient::rebuildContactsNow);

    m_typingTimer = new QTimer(this);
    m_typingTimer->setInterval(1000);
    connect(m_typingTimer, &QTimer::timeout, this, [this]() {
        const qint64 now = QDateTime::currentMSecsSinceEpoch();
        for (auto it = m_typingUntil.begin(); it != m_typingUntil.end();) {
            if (it.value() < now) {
                m_conversationModel->setTyping(it.key(), false);
                const bool current = it.key() == m_currentConvId;
                m_typingUser.remove(it.key());
                it = m_typingUntil.erase(it);
                if (current) emit conversationStatusChanged();
            } else {
                ++it;
            }
        }
        if (m_typingUntil.isEmpty()) m_typingTimer->stop();
    });
    connect(session, &ZaloSession::realtimeStateChanged, this, [this, session](bool connected) {
        m_isConnected = connected;
        m_offlineStore->setOfflineActive(!connected);
        if (connected && m_realtimeWasUp) resyncAfterReconnect();
        if (connected) m_realtimeWasUp = true;
        if (connected) scheduleReadPointSync();
        if (connected && !m_brokenMedia.isEmpty()) {
            m_brokenMedia.clear();
            ++m_brokenMediaRevision;
            emit brokenMediaChanged();
        }
        emit connectionStateChanged(connected);
        if (connected) {
            setSyncing(true);
            session->requestOldMessages(false);
            session->requestOldMessages(true);
            session->requestOldReactions(false);
            session->requestOldReactions(true);
            QTimer::singleShot(8000, this, [this]() { setSyncing(false); });
        }
    });
    connect(session, &ZaloSession::realtimeReplaced, this, [this]() {
        emit notice(L("Zalo đang được mở ở một trình duyệt hoặc máy tính khác nên kết nối tại đây đã tạm dừng.",
                      "Zalo was opened in another browser or computer, so this connection was paused."));
    });
}

void ZaloClient::startLogin() {
    loadSession();

    m_qrTimer = new QTimer(this);
    connect(m_qrTimer, &QTimer::timeout, this, [this]() {
        if (m_isLoggedIn) {
            m_qrTimer->stop();
            return;
        }
        if (m_isLoggingIn || m_qrLoginStep >= 1 || m_qrImageUrl.isEmpty()) return;
        if (m_qrSecondsRemaining > 0) {
            m_qrSecondsRemaining--;
            emit qrTimerTick();
        } else {
            refreshQrCode();
        }
    });
    m_qrTimer->start(1000);

    m_apiClient->setLanguage(m_appLanguage);
    Offline::DataTransfer::setLanguage(m_appLanguage);
    if (m_apiClient->restoreSavedSession(m_appLanguage)) {
        m_restoringSession = true;
        m_isLoggingIn = true;
        m_loginStatusMessage = L("Đang kết nối tới máy chủ...", "Connecting to the server...");
        if (loadOfflineCache()) {
            m_isOfflineMode = true;
            emit offlineModeChanged();
        }
        emit restoringSessionChanged();
    } else {
        m_apiClient->generateQrToken();
    }
}

ServiceHooks ZaloClient::baseHooks() {
    ServiceHooks hooks;
    hooks.session = [this]() -> ZaloSession* {
        return m_isLoggedIn ? m_apiClient->session() : nullptr;
    };
    hooks.notice = [this](const QString& text) { emit notice(text); };
    hooks.friendlyError = [this](const QString& e, int code) { return friendlyError(e, code); };
    hooks.tr = [this](const QString& vi, const QString& en) { return L(vi, en); };
    return hooks;
}

QString ZaloClient::friendlyError(const QString& error, int code) const {
    const bool en = m_appLanguage == QLatin1String("en");
    return ErrorCatalog::render(code, error, en);
}

void ZaloClient::setLoginStatus(const QString& message, bool isError) {
    m_loginStatusMessage = message;
    m_hasLoginError = isError;
    emit loginStatusChanged();
}

void ZaloClient::setSyncing(bool syncing) {
    if (m_syncing == syncing) return;
    m_syncing = syncing;
    emit syncStateChanged();
}

void ZaloClient::loadSession() {
    Platform::AppSettings::Scope settings;
    m_userName = settings.value("auth/userName", "").toString();
    m_userPhone = settings.value("auth/userPhone", "").toString();
    m_userAvatar = settings.value("auth/userAvatar", "").toString();
    m_cachedUid = settings.value("auth/uid", "").toString();
    m_isLoggedIn = false;

    m_appLanguage = settings.value("settings/language", "en").toString();

    m_notifyNewMessage = settings.value("settings/notifyNewMessage", true).toBool();
    m_notifyReactions = settings.value("settings/notifyReactions", true).toBool();
    m_notifyFriendRequests = settings.value("settings/notifyFriendRequests", true).toBool();
    m_notifySound = settings.value("settings/notifySound", false).toBool();
    m_ownMessageSide = settings.value(QLatin1String("settings/ownMessageSide"), QStringLiteral("right")).toString() == QLatin1String("left")
                           ? QStringLiteral("left") : QStringLiteral("right");
    if (settings.contains(QLatin1String("settings/chatBackgroundMode"))) {
        const QString mode = settings.value(QLatin1String("settings/chatBackgroundMode")).toString();
        if (mode == QLatin1String("avatar") || mode == QLatin1String("custom") || mode == QLatin1String("none")) {
            m_chatBackgroundMode = mode;
        } else {
            m_chatBackgroundMode = QStringLiteral("none");
        }
    } else if (settings.contains(QLatin1String("settings/useAvatarAsChatBackground"))) {
        const bool legacyAvatarBackground = settings.value(QLatin1String("settings/useAvatarAsChatBackground"), false).toBool();
        m_chatBackgroundMode = legacyAvatarBackground ? QStringLiteral("avatar") : QStringLiteral("none");
    } else {
        m_chatBackgroundMode = QStringLiteral("none");
    }
    settings.remove(QLatin1String("settings/useAvatarAsChatBackground"));
    m_chatBackgroundOpacity = qBound(0.05, settings.value("settings/chatBackgroundOpacity", 0.15).toReal(), 0.80);
    m_chatBackgroundImage = settings.value("settings/chatBackgroundImage").toString();
    if (!m_chatBackgroundImage.isEmpty() && !QFileInfo::exists(m_chatBackgroundImage)) m_chatBackgroundImage.clear();
    if (m_chatBackgroundMode == QLatin1String("custom") && m_chatBackgroundImage.isEmpty())
        m_chatBackgroundMode = QStringLiteral("none");
    m_showLabelFolders = settings.value("settings/showLabelFolders", false).toBool();
    const QString folderStyle = settings.value("settings/labelFolderStyle", QStringLiteral("classic")).toString();
    if (folderStyle == QLatin1String("classic") || folderStyle == QLatin1String("squircle")
        || folderStyle == QLatin1String("outline") || folderStyle == QLatin1String("glass")) {
        m_labelFolderStyle = folderStyle;
    } else {
        m_labelFolderStyle = QStringLiteral("classic");
    }
    const QString folderBadge = settings.value("settings/labelFolderBadge", QStringLiteral("initials")).toString();
    if (folderBadge == QLatin1String("initials") || folderBadge == QLatin1String("folder")
        || folderBadge == QLatin1String("tag")) {
        m_labelFolderBadge = folderBadge;
    } else {
        m_labelFolderBadge = QStringLiteral("initials");
    }
    m_labelFolderShowCount = settings.value("settings/labelFolderShowCount", false).toBool();
    m_composerCompact = settings.value("settings/composerCompact", true).toBool();
    const QString savedMap = settings.value("settings/mapProvider", "google").toString();
    m_mapProvider = (savedMap == QLatin1String("google") || savedMap == QLatin1String("apple")
                     || savedMap == QLatin1String("osm") || savedMap == QLatin1String("here")
                     || savedMap == QLatin1String("waze") || savedMap == QLatin1String("vietmap"))
                    ? savedMap : QStringLiteral("google");
    m_showBusinessButton = settings.value("settings/showBusinessButton", true).toBool();
    m_showKikiButton = settings.value("settings/showKikiButton", true).toBool();
    m_hardwareAcceleration = Platform::RenderGuard::hardwareAccelerationEnabled();
    m_startupHardwareAcceleration = m_hardwareAcceleration;
    m_hardwareAccelerationFailed = !m_hardwareAcceleration && !Platform::RenderGuard::lastFailure().isEmpty();
    m_renderBackendChoice = Platform::RenderGuard::backendChoice();
    m_startupRenderBackendChoice = m_renderBackendChoice;
    m_interfaceScale = normalizeInterfaceScale(settings.value("appearance/interfaceScale", 100).toInt());
    m_customWindowFrame = Platform::WindowFrame::customFrameEnabled();
    m_startupCustomWindowFrame = m_customWindowFrame;
    m_updates->noteWhatsNewVersion(UpdateController::whatsNewFor(settings.value("settings/lastRunVersion").toString(), appVersion()));
    settings.setValue("settings/lastRunVersion", appVersion());
    const QString savedReaction = settings.value("settings/defaultReaction", "like").toString();
    m_defaultReaction = QStringLiteral("like");
    for (const auto& r : kReactions) {
        if (savedReaction == QLatin1String(r.key)) {
            m_defaultReaction = savedReaction;
            break;
        }
    }
    m_hiddenChats->loadDismissedAt(settings.value("settings/hiddenUnreadDismissedAt", 0).toLongLong());
    m_startHiddenInTray = settings.value("settings/startHiddenInTray", false).toBool();
    m_closeToTray = settings.value("settings/closeToTray", true).toBool();
    m_trayMonochrome = settings.value("settings/trayMonochrome", false).toBool();
    m_antiPeeking = settings.value("settings/antiPeeking", false).toBool();
    m_hideStrangers = settings.value("settings/hideStrangers", false).toBool();
    m_conversationModel->setHideStrangers(m_hideStrangers);

    m_blockTyping = settings.value("privacy/blockTyping", false).toBool();
    m_blockDelivered = settings.value("privacy/blockDelivered", false).toBool();
    m_blockSeen = settings.value("privacy/blockSeen", false).toBool();

    m_selectedRingtone = settings.value("sound/selectedRingtone", "classic").toString();
    m_selectedRingback = settings.value("sound/selectedRingback", "classic").toString();
    m_selectedNotiSound = settings.value("sound/selectedNotiSound", "pop").toString();
    if (!Platform::SoundEngine::isValidKey("ringtone", m_selectedRingtone)) m_selectedRingtone = "classic";
    if (!Platform::SoundEngine::isValidKey("ringback", m_selectedRingback)) m_selectedRingback = "classic";
    if (!Platform::SoundEngine::isValidKey("notification", m_selectedNotiSound)) m_selectedNotiSound = "pop";

    m_currentConvId.clear();
    m_currentConvName.clear();
}

void ZaloClient::saveSession() {
    Platform::AppSettings::Scope settings;
    settings.setValue("auth/isLoggedIn", m_isLoggedIn);
    settings.setValue("auth/userName", m_userName);
    settings.setValue("auth/userPhone", m_userPhone);
    settings.setValue("auth/userAvatar", m_userAvatar);
    settings.setValue("auth/uid", m_isLoggedIn ? m_myUid : m_cachedUid);

    settings.setValue("settings/notifyNewMessage", m_notifyNewMessage);
    settings.setValue("settings/notifyReactions", m_notifyReactions);
    settings.setValue("settings/notifyFriendRequests", m_notifyFriendRequests);
    settings.setValue("settings/notifySound", m_notifySound);
    settings.setValue("settings/antiPeeking", m_antiPeeking);
    settings.setValue("settings/hideStrangers", m_hideStrangers);
    settings.setValue("settings/defaultReaction", m_defaultReaction);
    settings.setValue("appearance/interfaceScale", m_interfaceScale);
    settings.setValue("settings/chatBackgroundMode", m_chatBackgroundMode);
    settings.setValue("settings/chatBackgroundOpacity", m_chatBackgroundOpacity);
    settings.remove(QLatin1String("settings/useAvatarAsChatBackground"));
    settings.setValue("settings/chatBackgroundImage", m_chatBackgroundImage);
    settings.setValue("settings/showLabelFolders", m_showLabelFolders);
    settings.setValue("settings/labelFolderStyle", m_labelFolderStyle);
    settings.setValue("settings/labelFolderBadge", m_labelFolderBadge);
    settings.setValue("settings/labelFolderShowCount", m_labelFolderShowCount);
    settings.setValue("settings/composerCompact", m_composerCompact);
    settings.setValue("settings/mapProvider", m_mapProvider);
    settings.setValue("settings/showBusinessButton", m_showBusinessButton);
    settings.setValue("settings/showKikiButton", m_showKikiButton);
    settings.setValue("settings/startHiddenInTray", m_startHiddenInTray);
    settings.setValue("settings/closeToTray", m_closeToTray);
    settings.setValue("settings/trayMonochrome", m_trayMonochrome);
    settings.setValue("settings/language", m_appLanguage);

    settings.setValue("privacy/blockTyping", m_blockTyping);
    settings.setValue("privacy/blockDelivered", m_blockDelivered);
    settings.setValue("privacy/blockSeen", m_blockSeen);

    settings.setValue("sound/selectedRingtone", m_selectedRingtone);
    settings.setValue("sound/selectedRingback", m_selectedRingback);
    settings.setValue("sound/selectedNotiSound", m_selectedNotiSound);
}

void ZaloClient::setPref(const QString& key, const QVariant& value, void (ZaloClient::*notify)()) {
    Platform::AppSettings::setValue(key, value);
    emit (this->*notify)();
}

void ZaloClient::loginWithPhone(const QString& phone, const QString& password, bool remember) {
    Q_UNUSED(remember);
    if (phone.trimmed().isEmpty() || password.isEmpty()) {
        setLoginStatus(L("Vui lòng nhập số điện thoại và mật khẩu.", "Please enter your phone number and password."), true);
        return;
    }
    setLoginStatus(L("Zalo Web hiện không cho phép đăng nhập bằng mật khẩu từ ứng dụng bên ngoài. "
                     "Vui lòng quét mã QR hoặc dùng phiên trình duyệt.",
                     "Zalo Web doesn't allow password sign-in from third-party apps. "
                     "Please scan the QR code or use your browser session."),
                   true);
}

void ZaloClient::syncFromBrowserSession() {
    m_isLoggingIn = true;
    emit loginStateChanged();
    setLoginStatus(L("Đang đọc phiên đăng nhập từ trình duyệt...", "Reading the sign-in session from your browser..."), false);
    m_apiClient->syncFromBrowserSession();
}

void ZaloClient::cancelQrScan() {
    m_qrLoginStep = 0;
    m_scannedUserName.clear();
    m_scannedUserAvatar.clear();
    emit qrLoginStepChanged();
    refreshQrCode();
}

void ZaloClient::clearLoginError() {
    if (!m_hasLoginError && m_loginStatusMessage.isEmpty()) return;
    m_hasLoginError = false;
    m_loginStatusMessage.clear();
    emit loginStatusChanged();
}

void ZaloClient::refreshQrCode() {
    m_qrSecondsRemaining = kQrLifetimeSeconds;
    m_qrLoginStep = 0;
    m_scannedUserName.clear();
    m_scannedUserAvatar.clear();
    m_qrImageUrl.clear();
    m_qrCodeData.clear();
    generateQrMatrix();
    emit qrCodeChanged();
    emit qrTimerTick();
    emit qrLoginStepChanged();
    m_apiClient->generateQrToken();
}

void ZaloClient::generateQrMatrix() {
    m_qrSize = 0;
    m_qrMatrix.clear();
    m_qrRenderedUrl.clear();
    if (!m_qrCodeData.isEmpty()) {
        if (const auto qr = QrEncoder::encodeBytes(m_qrCodeData.toUtf8())) {
            m_qrSize = qr->size;
            m_qrMatrix.reserve(static_cast<qsizetype>(qr->modules.size()));
            QList<bool> bits;
            bits.reserve(static_cast<qsizetype>(qr->modules.size()));
            for (uint8_t module : qr->modules) {
                m_qrMatrix.append(module != 0);
                bits.append(module != 0);
            }
            m_qrRenderedUrl = Platform::QrImageProvider::publish(m_qrSize, bits, Platform::QrImageProvider::Style::ZaloEyes);
        }
    }
    emit qrMatrixChanged();
}

void ZaloClient::onSessionLoggedIn() {
    ZaloSession* session = m_apiClient->session();
    m_restoreAttempts = 0;
    m_restoringSession = false;
    emit restoringSessionChanged();
    m_myUid = session->uid();
    m_stickerStore->pumpQueue();
    if (m_offlineStore && m_offlineStore->bindOwner(m_myUid)) {
        m_conversationModel->clearAll();
        m_messageModel->clearAll();
        m_rawMessages.clear();
        m_messageThread.clear();
        m_cacheMerged.clear();
        m_labelManager->reset();
        resetReadPoints();
    }
    loadDrafts();
    if (m_mediaArchive) m_mediaArchive->bindAccount(m_myUid);
    if (m_dataTransfer) m_dataTransfer->refreshEstimateAsync();
    m_cachedUid = m_myUid;
    m_isLoggedIn = true;
    m_isLoggingIn = false;
    QTimer::singleShot(15000, this, [this]() {
        releaseFreedMemory();
        startIdleMemoryTrim();
    });
    const bool wasOffline = m_isOfflineMode;
    m_isOfflineMode = false;
    if (wasOffline) emit offlineModeChanged();
    m_hasLoginError = false;
    m_loginStatusMessage = L("Đăng nhập thành công!", "Signed in successfully!");
    m_apiClient->cancelQrLogin();
    session->saveCredentials(ZaloApiClient::credentialsPath());
    saveSession();

    emit loginStateChanged();
    emit loginStatusChanged();
    emit userProfileChanged();
    emit kikiStateChanged();

    m_calls->setLocalUser(m_myUid, m_userName, m_userAvatar);
    m_scheduler->setAccount(m_myUid);
    loadAccountData();
    loadLabels();
    loadAliases();
    loadUnreadMarks();
    loadQuickMessages();
    restoreSharedOrigins();
    loadServerSettings();
    m_hiddenChats->load();
    loadReadOnlyThreads();
    loadArchivedChats();
    loadAutoDeleteSettings();
    m_profileRefreshTimer->start();
    preloadRecentThreads();
    refreshPresence();
    refreshFriendRequests();
    if (m_windowVisible) m_presenceTimer->start();
    session->connectRealtime();
    if (!m_currentConvId.isEmpty() && !m_historyLoaded.contains(m_currentConvId)) {
        fetchInitialConversationHistory(m_currentConvId);
    }
}

void ZaloClient::onSessionLoginUnavailable(const QString& reason) {
    if (!m_restoringSession) {
        m_isLoggingIn = false;
        emit loginStateChanged();
        setLoginStatus(L("Không kết nối được tới máy chủ Zalo. Kiểm tra mạng và thử lại.",
                         "Couldn't reach Zalo's servers. Check your connection and try again."), true);
        return;
    }
    const int delay = qMin(30, 5 << qMin(m_restoreAttempts, 3));
    ++m_restoreAttempts;
    setLoginStatus(L("Chưa kết nối được máy chủ. Thử lại sau %1 giây...", "Can't reach the server. Retrying in %1 s...")
                       .arg(delay), !m_isOfflineMode);
    m_restoreRetryTimer->start(delay * 1000);
}

void ZaloClient::watchConnectivity() {
    m_reconnectProbeTimer = new QTimer(this);
    m_reconnectProbeTimer->setSingleShot(true);
    m_reconnectProbeTimer->setInterval(2000);
    connect(m_reconnectProbeTimer, &QTimer::timeout, this, [this]() {
        if (!m_isLoggedIn && !m_restoringSession) return;
        syncOfflineData();
    });
    if (QNetworkInformation::loadBackendByFeatures(QNetworkInformation::Feature::Reachability)) {
        if (QNetworkInformation* info = QNetworkInformation::instance()) {
            connect(info, &QNetworkInformation::reachabilityChanged, this, [this](QNetworkInformation::Reachability r) {
                if (r == QNetworkInformation::Reachability::Online) scheduleReconnectProbe();
            });
        }
    }
    if (qGuiApp) {
        connect(qGuiApp, &QGuiApplication::applicationStateChanged, this, [this](Qt::ApplicationState state) {
            if (state != Qt::ApplicationActive || !m_isLoggedIn || !m_apiClient) return;
            const qint64 now = QDateTime::currentMSecsSinceEpoch();
            if (now - m_lastPreconnectMs < 90000) return;
            m_lastPreconnectMs = now;
            m_apiClient->session()->preconnect();
        });
    }
#ifndef ZALOS_PLATFORM_ANDROID
    QDBusConnection::systemBus().connect(QStringLiteral("org.freedesktop.login1"), QStringLiteral("/org/freedesktop/login1"),
                                         QStringLiteral("org.freedesktop.login1.Manager"), QStringLiteral("PrepareForSleep"),
                                         this, SLOT(onPrepareForSleep(bool)));
#endif
}

void ZaloClient::onPrepareForSleep(bool sleeping) {
    if (sleeping) m_appLock->lockForSleep();
    else scheduleReconnectProbe();
}

void ZaloClient::forgetPasscodeAndLogout() {
    m_appLock->forgetPasscode();
    logout(true);
}

void ZaloClient::scheduleReconnectProbe() {
    if (!m_reconnectProbeTimer || (!m_isLoggedIn && !m_restoringSession)) return;
    m_reconnectProbeTimer->start();
}

void ZaloClient::onSessionLoginFailed(const QString& reason) {
    m_restoreRetryTimer->stop();
    m_restoreAttempts = 0;
    if (m_isOfflineMode) {
        m_isOfflineMode = false;
        m_conversationModel->clearAll();
        m_messageModel->clearAll();
        m_rawMessages.clear();
        m_messageThread.clear();
        m_cacheMerged.clear();
        resetReadPoints();
        loadDrafts();
        openWelcomeScreen();
        emit offlineModeChanged();
    }
    const bool wasRestoring = m_restoringSession;
    m_restoringSession = false;
    emit restoringSessionChanged();
    m_isLoggingIn = false;
    emit loginStateChanged();
    if (wasRestoring) {
        m_apiClient->forgetSession();
        setLoginStatus(L("Phiên đăng nhập đã hết hạn. Vui lòng đăng nhập lại.",
                         "Your session has expired. Please sign in again."), true);
    } else {
        setLoginStatus(L("Không thể xác thực phiên đăng nhập với máy chủ Zalo.",
                         "Couldn't verify the session with Zalo's servers."), true);
    }
    refreshQrCode();
}

void ZaloClient::logout(bool clearMedia) {
    if (m_dataTransfer) m_dataTransfer->cancel();
    if (clearMedia && m_mediaArchive) m_mediaArchive->clearArchive();
    if (m_mediaArchive) m_mediaArchive->unbindAccount();
    commitPendingRecall();
    ++m_accountLoadGen;
    ++m_logoutGen;
    m_pendingDeleteTimer->stop();
    m_pendingDeleteId.clear();
    m_pendingDeleteItem = {};
    m_deleteRestore.clear();
    m_pendingDraftAttachments.clear();
    m_seenFriendRequestIds.clear();
    m_seenFriendRequestsLoaded = false;
    clearSidebarLookup();
    if (m_unreadFriendRequestCount != 0) {
        m_unreadFriendRequestCount = 0;
        emit unreadFriendRequestCountChanged();
    }
    if (m_screenshot) m_screenshot->closePreview();
    m_notifiedMsgIds.clear();
    m_brokenMedia.clear();
    ++m_brokenMediaRevision;
    m_scrollAnchors.clear();
    m_downloadProgress.clear();
    ++m_fileStateRevision;
    m_pendingAttachments = 0;
    m_bankAccountList->apply(QVariantList{});
    m_gifResults.clear();
    m_gifKeyword.clear();
    m_gifLoading = false;
    m_gifSeq++;
    m_currentMentionIds.clear();
    m_composerUrgency = 0;
    m_pendingUrgency.clear();
    emit pendingDeleteChanged();
    if (m_historySync) m_historySync->cancel();
    if (m_stickerStore) m_stickerStore->reset();
    m_voicePlayback->reset();
    m_groupAdmin->reset();
    m_pinBoard->reset();
    m_labelManager->reset();
    m_compositeLookups.clear();
    m_compositeAsked.clear();
    m_compositeRetries.clear();
    m_compositeLookupInFlight = false;
    if (m_compositeLookupTimer) m_compositeLookupTimer->stop();
    m_syncPromptDismissedThisSession = false;
    if (m_showSyncPrompt) {
        m_showSyncPrompt = false;
        emit syncPromptChanged();
    }
    m_restoreRetryTimer->stop();
    m_restoreAttempts = 0;
    if (m_offlineStore) m_offlineStore->clearCache();
    if (m_apiClient && m_apiClient->session()) m_apiClient->session()->forgetQueueCursors();
    m_cachedUid.clear();
    m_cacheMerged.clear();
    resetReadPoints();
    m_residentThreads.clear();
    m_recentIds.clear();
    m_recentIdOrder.clear();
    m_calls->shutdown();
    m_apiClient->forgetSession();
    m_isLoggedIn = false;
    m_restoringSession = false;
    emit restoringSessionChanged();
    m_isOfflineMode = false;
    m_isConnected = false;
    m_hasLoginError = false;
    m_loadingHistory = false;
    setSyncing(false);
    m_friendsKnown = false;
    m_friendsIngested = false;
    m_userLookupInFlight = false;
    m_qrLoginStep = 0;
    m_userName.clear();
    m_userPhone.clear();
    m_userAvatar.clear();
    m_myUid.clear();
    m_myProfile = {};
    m_activeProfile = {};
    m_profileLoading = false;
    m_business->reset();
    m_loginStatusMessage.clear();
    m_ui->reset();
    m_currentConvId.clear();
    m_lastChatId.clear();
    m_currentConvName.clear();
    m_currentConvAvatar.clear();
    m_users.clear();
    m_groups.clear();
    m_groupVersions.clear();
    m_groupRosters.clear();
    m_groupMembersCache.clear();
    m_friendIds.clear();
    m_groupIds.clear();
    m_pendingUserLookups.clear();
    m_memberLookupInFlight.clear();
    m_unresolvedMembers.clear();
    m_downloadsInFlight.clear();
    m_officialIds.clear();
    m_inactiveIds.clear();
    m_readOnlyThreads.clear();
    m_strangerRanks.clear();
    m_archivedThreads.clear();
    m_archiveOpGen.clear();
    m_autoDeleteTtl.clear();
    m_pollFetchedAt.clear();
    m_pollDetails.clear();
    m_pollGroups.clear();
    for (auto it = m_pollObjects.begin(); it != m_pollObjects.end(); ++it) it.value()->deleteLater();
    m_pollObjects.clear();
    m_quickMessages.clear();
    m_serverSettings.clear();
    m_reminders.clear();
    m_remindersConvId.clear();
    m_loadingReminders = false;
    m_groupInvites.clear();
    m_friendRecommendations.clear();
    m_profileRelatedGroups.clear();
    m_linkedDevices.clear();
    m_linkedDevicesFetchedMs = 0;
    m_linkedDevicesLoading = false;
    m_sentFriendRequests.clear();
    m_social->setSentRequests({});
    m_social->setGroupInvites({});
    m_social->setFriendRecommendations({});
    m_myAvatarHistory.clear();
    m_mutedIds.clear();
    m_muteUntil.clear();
    m_markedUnread.clear();
    m_hiddenChats->reset();
    m_aliases.clear();
    m_lastGroupSender.clear();
    m_realtimeWasUp = false;
    if (m_profileRefreshTimer) m_profileRefreshTimer->stop();
    if (m_userLookupTimer) m_userLookupTimer->stop();
    if (m_typingTimer) m_typingTimer->stop();
    if (m_labelDebounce) m_labelDebounce->stop();
    if (m_expiryTimer) m_expiryTimer->stop();
    if (m_reconnectProbeTimer) m_reconnectProbeTimer->stop();
    m_historyExhausted.clear();
    m_cloudPageState.clear();
    m_replyTarget.clear();
    m_scheduler->clear();
    m_notifications->closeAll();
    m_conversationModel->clearDrafts();
    m_historyLoaded.clear();
    m_rawMessages.clear();
    m_messageThread.clear();
    m_reactions.clear();
    m_reactedIds.clear();
    m_reactionClearedTs.clear();
    m_reactedIdsLoaded = false;
    m_onlineIds.clear();
    m_blockedIds.clear();
    m_blockedUsers.clear();
    m_serverSharedMedia.clear();
    m_bankCardFetching.clear();
    m_bankAccountsRequestsInFlight = 0;
    m_sentRequestsLoading = false;
    m_groupInvitesLoading = false;
    m_recommendationsLoading = false;
    m_seenSent.clear();
    m_seenInFlight.clear();
    m_typingUser.clear();
    m_typingUntil.clear();
    emit blockedUsersChanged();
    m_friendRequests.clear();
    m_friendRequestsSeeded = false;
    m_knownFriendRequestIds.clear();
    m_pendingFriendRequestNotifyUids.clear();
    if (m_screenshot) m_screenshot->closePreview();
    m_currentLastOnline = 0;
    m_presenceTimer->stop();
    if (m_friendEventDebounce) m_friendEventDebounce->stop();
    if (m_rebuildContactsTimer) m_rebuildContactsTimer->stop();
    m_conversationModel->clearAll();
    m_messageModel->clearAll();
    m_contactModel->clearAll();
    saveSession();
    refreshQrCode();
    emit loginStateChanged();
    emit userProfileChanged();
    emit currentConversationChanged();
    emit connectionStateChanged(false);
}

void ZaloClient::loadAccountData() {
    ZaloSession* session = m_apiClient->session();
    const quint64 gen = ++m_accountLoadGen;
    m_userLookupInFlight = false;
    m_compositeLookupInFlight = false;
    setSyncing(true);

    if (m_conversationModel->rowCount() == 0) loadOfflineCache();

    auto pendingJobs = std::make_shared<int>(4);
    auto finishJob = [this, pendingJobs, gen]() {
        if (gen != m_accountLoadGen) return;
        if (--(*pendingJobs) <= 0) {
            setSyncing(false);
            maybeOfferMobileSync();
        }
    };

    session->fetchAccountInfo([this, session, finishJob, gen](bool ok, const QJsonValue& data, const QString&, int) {
        if (gen != m_accountLoadGen) return;
        if (ok) {
            const QJsonObject profile = pickOwnProfileObject(data);
            const QString name = pickName(profile);
            if (!name.isEmpty()) m_userName = name;
            const QString avatar = pickAvatar(profile);
            if (!avatar.isEmpty()) m_userAvatar = avatar;
            m_calls->setLocalUser(m_myUid, m_userName, m_userAvatar);
            QString rawPhone;
            for (const char* key : {"phoneNumber", "phone_number", "phone", "phoneNum"}) {
                const QString v = profile.value(key).toVariant().toString().trimmed();
                if (!v.isEmpty()) {
                    rawPhone = v;
                    break;
                }
            }
            if (!rawPhone.isEmpty()) m_userPhone = normalizeDisplayPhone(rawPhone);

            m_myProfile.userId = m_myUid;
            m_myProfile.displayName = m_userName;
            m_myProfile.zaloName = profile.value("zaloName").toString(profile.value("zalo_name").toString(m_userName));
            m_myProfile.avatar = m_userAvatar;
            m_myProfile.cover = backgroundOf(profile);
            m_myProfile.gender = profile.value("gender").toInt(0);
            m_myProfile.dob = profile.value("dob").toVariant().toLongLong();
            m_myProfile.sdob = profile.value("sdob").toString();
            m_myProfile.status = profile.value("status").toString();
            m_myProfile.phoneNumber = m_userPhone;
            m_myProfile.isFriend = false;
            m_myProfile.isBlocked = false;

            const QJsonValue bizVal = profile.value("bizPkg");
            if (bizVal.isObject()) {
                const QJsonObject bizObj = bizVal.toObject();
                const int pkgId = bizObj.value("pkgId").toVariant().toInt();
                m_business->setPackage(pkgId > 0, bizObj.value("label").toString(bizObj.value("name").toString()));
            } else {
                m_business->setPackage(false, QString());
            }

            if ((m_userName.isEmpty() || m_userAvatar.isEmpty()) && !m_myUid.isEmpty()) {
                QPointer<ZaloClient> guard(this);
                session->fetchUserInfo({m_myUid}, [guard, gen](bool uOk, const QJsonValue& uData, const QString&, int) {
                    if (!guard || gen != guard->m_accountLoadGen || !uOk) return;
                    const QJsonObject changed = uData.toObject().value("changed_profiles").toObject();
                    QJsonObject p = changed.value(guard->m_myUid).toObject();
                    if (p.isEmpty()) p = changed.value(guard->m_myUid + QLatin1String("_0")).toObject();
                    if (p.isEmpty() && !changed.isEmpty()) p = changed.begin().value().toObject();
                    if (p.isEmpty()) return;
                    const QString fallbackName = pickName(p);
                    const QString fallbackAvatar = pickAvatar(p);
                    if (guard->m_userName.isEmpty() && !fallbackName.isEmpty()) {
                        guard->m_userName = fallbackName;
                        guard->m_myProfile.displayName = fallbackName;
                    }
                    if (guard->m_userAvatar.isEmpty() && !fallbackAvatar.isEmpty()) {
                        guard->m_userAvatar = fallbackAvatar;
                        guard->m_myProfile.avatar = fallbackAvatar;
                    }
                    guard->m_calls->setLocalUser(guard->m_myUid, guard->m_userName, guard->m_userAvatar);
                    guard->saveSession();
                    emit guard->userProfileChanged();
                    emit guard->currentProfileChanged();
                });
            }

            saveSession();
            emit userProfileChanged();
            emit currentProfileChanged();
        }
        finishJob();
    });

    session->fetchFriends([this, finishJob, gen](bool ok, const QJsonValue& data, const QString&, int) {
        if (gen != m_accountLoadGen) return;
        const QJsonArray friendList = data.toArray();
        if (ok && data.isArray()) m_friendsKnown = true;
        if (ok && data.isArray() && !friendList.isEmpty()) {
            QSet<QString> fresh;
            QJsonObject friendProfiles;
            for (const QJsonValue& v : friendList) {
                const QJsonObject u = v.toObject();
                const QString uid = idOf(u.value("userId"));
                if (uid.isEmpty()) continue;
                fresh.insert(uid);
                friendProfiles.insert(uid, u);
            }
            const QSet<QString> removed = m_friendIds - fresh;
            const QSet<QString> added = fresh - m_friendIds;
            m_friendIds = fresh;
            if (m_offlineStore) m_offlineStore->beginBatch();
            m_conversationModel->beginBatch();
            ProfileIngestOptions options;
            options.conversations = ProfileIngestOptions::Conversations::Always;
            options.stripDeviceSuffix = false;
            options.requireName = false;
            options.skipUnchanged = m_friendsIngested;
            QSet<QString> changedIds;
            const QSet<QString> resolved = ingestProfiles(friendProfiles, options, &changedIds);
            for (const QString& id : removed) persistProfile(id, false);
            if (options.skipUnchanged) {
                for (const QString& id : added) {
                    if (!changedIds.contains(id)) persistProfile(id, false);
                }
            }
            refreshGroupSenderPrefixes(options.skipUnchanged ? changedIds : resolved);
            m_conversationModel->endBatch();
            if (m_offlineStore) m_offlineStore->endBatch();
            const bool contactsDirty = !options.skipUnchanged || !changedIds.isEmpty() || !removed.isEmpty()
                || !added.isEmpty();
            m_friendsIngested = true;
            if (contactsDirty) {
                m_groupMembersCache.clear();
                rebuildContacts();
            }
            const QString cloudId = myCloudId();
            if (!cloudId.isEmpty() && m_users.value(cloudId).avatar.isEmpty() && !m_unresolvedMembers.contains(cloudId)) {
                m_pendingUserLookups.insert(cloudId);
                m_userLookupTimer->start();
            }
        }
        finishJob();
    });

    session->fetchGroupIds([this, finishJob, gen](bool ok, const QJsonValue& data, const QString&, int) {
        if (gen != m_accountLoadGen) return;
        if (ok) {
            const QJsonObject gridMap = data.toObject().value("gridVerMap").toObject();
            QStringList changedIds;
            for (auto it = gridMap.constBegin(); it != gridMap.constEnd(); ++it) {
                const QString id = it.key();
                m_groupIds.insert(id);
                const QString ver = it.value().toVariant().toString();
                if (ver.isEmpty() || !m_groups.contains(id) || !m_groupRosters.contains(id)
                    || m_groupVersions.value(id) != ver) {
                    changedIds << id;
                    if (!ver.isEmpty()) m_groupVersions.insert(id, ver);
                }
            }
            if (!changedIds.isEmpty()) loadGroupInfo(changedIds);
        }
        finishJob();
    });

    session->fetchPinnedConversations([this, finishJob, gen](bool ok, const QJsonValue& data, const QString&, int) {
        if (gen != m_accountLoadGen) return;
        if (ok) {
            QSet<QString> serverPinned;
            m_conversationModel->beginBatch();
            for (const QJsonValue& v : data.toObject().value("conversations").toArray()) {
                QString raw = v.toString();
                const bool isGroup = raw.startsWith('g');
                if (raw.startsWith('g') || raw.startsWith('u')) raw.remove(0, 1);
                if (raw.isEmpty()) continue;
                serverPinned.insert(raw);
                ensureConversation(raw, isGroup);
                m_conversationModel->setPinned(raw, true);
            }
            QStringList unpinned;
            for (const auto& c : m_conversationModel->conversations()) {
                if (c.isPinned && !serverPinned.contains(c.id)) unpinned << c.id;
            }
            for (const QString& id : std::as_const(unpinned)) m_conversationModel->setPinned(id, false);
            m_conversationModel->endBatch();
        }
        finishJob();
    });

    session->apiGet("profile", "/api/social/profile/getmute", {{"imei", session->imei()}},
                    [this, gen](bool ok, const QJsonValue& data, const QString&, int) {
        if (gen != m_accountLoadGen || !ok) return;
        const MuteSnapshot snap = parseMuteSnapshot(data, QDateTime::currentSecsSinceEpoch());
        if (!snap.valid) return;
        m_conversationModel->beginBatch();
        for (const QString& id : snap.muted) m_conversationModel->setMuted(id, true);
        for (const QString& oldId : std::as_const(m_mutedIds)) {
            if (!snap.muted.contains(oldId)) m_conversationModel->setMuted(oldId, false);
        }
        m_conversationModel->endBatch();
        m_mutedIds = snap.muted;
        m_muteUntil = snap.until;
        emit currentConversationChanged();
    });
    refreshBlockedUsers();
}

void ZaloClient::loadGroupInfo(const QStringList& groupIds) {
    const quint64 gen = m_logoutGen;
    for (int i = 0; i < groupIds.size(); i += kGroupInfoBatch) {
        const QStringList batch = groupIds.mid(i, kGroupInfoBatch);
        m_apiClient->session()->fetchGroupInfo(batch, [this, batch, gen](bool ok, const QJsonValue& data, const QString&, int) {
            if (gen != m_logoutGen) return;
            if (ok) {
                applyGroupInfo(data.toObject().value("gridInfoMap").toObject());
            } else {
                for (const QString& id : batch) m_groupVersions.remove(id);
            }
        });
    }
}

void ZaloClient::applyGroupInfo(const QJsonObject& map) {
    if (m_offlineStore) m_offlineStore->beginBatch();
    m_conversationModel->beginBatch();
    for (auto it = map.begin(); it != map.end(); ++it) {
        const QJsonObject g = it.value().toObject();
        QString avatar = g.value("avt").toString();
        if (avatar.isEmpty()) avatar = g.value("fullAvt").toString();
        m_groups[it.key()] = {g.value("name").toString(), avatar, g.value("totalMember").toInt()};
        m_groupIds.insert(it.key());
        m_groupAdmin->rememberSettings(it.key(), g.value("setting").toObject());
        if (m_conversationModel->contains(it.key())) applyProfileToConversation(it.key());
        persistProfile(it.key(), true);

        GroupRoster roster;
        for (const QJsonValue& v : g.value("memVerList").toArray()) {
            QString id = v.toString();
            const int sep = id.lastIndexOf('_');
            if (sep > 0) id.truncate(sep);
            if (!id.isEmpty()) roster.members << id;
        }
        if (roster.members.isEmpty()) {
            for (const QJsonValue& v : g.value("memberIds").toArray()) roster.members << idOf(v);
        }
        for (const QJsonValue& v : g.value("adminIds").toArray()) roster.admins.insert(idOf(v));
        roster.creator = idOf(g.value("creatorId"));
        if (!roster.creator.isEmpty() && !roster.members.contains(roster.creator)) roster.members.prepend(roster.creator);
        if (!roster.members.isEmpty()) {
            m_groupRosters.insert(it.key(), roster);
            m_groupMembersCache.remove(it.key());
            emit groupMembersChanged(it.key());
            if (it.key() == m_currentConvId) emit composerStateChanged();
        }
        updateGroupComposite(it.key());
    }
    m_conversationModel->endBatch();
    if (m_offlineStore) m_offlineStore->endBatch();
    rebuildContacts();
}

void ZaloClient::updateGroupComposite(const QString& groupId) {
    if (!m_groups.value(groupId).avatar.isEmpty()) {
        m_conversationModel->setMemberAvatars(groupId, {});
        return;
    }
    QVariantList members;
    bool missing = false;
    for (const QString& id : m_groupRosters.value(groupId).members) {
        const bool isMe = !m_myUid.isEmpty() && id == m_myUid;
        const QString avatar = isMe ? m_userAvatar : m_users.value(id).avatar;
        const QString name = isMe ? m_userName : displayNameOf(id);
        if (avatar.isEmpty() && name.isEmpty() && !isMe && !m_compositeAsked.contains(id)) {
            m_compositeLookups.insert(id);
            missing = true;
        }
        members.append(QVariantMap{{"avatar", avatar}, {"name", name}});
        if (members.size() >= 4) break;
    }
    m_conversationModel->setMemberAvatars(groupId, members);
    if (missing && !m_compositeLookupTimer->isActive()) m_compositeLookupTimer->start();
}

QSet<QString> ZaloClient::ingestProfiles(const QJsonObject& profiles, const ProfileIngestOptions& options,
                                         QSet<QString>* changed) {
    QSet<QString> ingested;
    for (auto it = profiles.begin(); it != profiles.end(); ++it) {
        QString uid = it.key();
        if (options.stripDeviceSuffix && uid.endsWith(QLatin1String("_0"))) uid.chop(2);
        if (options.skipExisting && !m_users.value(uid).name.isEmpty()) continue;
        const QJsonObject p = it.value().toObject();
        const bool myDocuments = options.myDocumentsAlias && uid == myCloudId();
        const QString name = myDocuments ? L("My Documents", "My Documents") : pickName(p);
        if (options.requireName && name.isEmpty()) continue;
        const QString avatar = p.value("avatar").toString();
        const auto previous = m_users.constFind(uid);
        const bool sameProfile = previous != m_users.cend() && previous->name == name && previous->avatar == avatar;
        const bool wasOfficial = m_officialIds.contains(uid);
        ingested.insert(uid);
        m_users[uid] = {name, avatar, 0};
        if (myDocuments && avatar.isEmpty()) m_unresolvedMembers.insert(uid);
        noteAccountFlags(uid, p);
        const bool unchanged = sameProfile && wasOfficial == m_officialIds.contains(uid);
        if (!unchanged && changed) changed->insert(uid);
        if (options.skipUnchanged && unchanged) continue;
        const bool applyConversation = options.conversations == ProfileIngestOptions::Conversations::Always
            || (options.conversations == ProfileIngestOptions::Conversations::IfPresent && m_conversationModel->contains(uid));
        if (applyConversation) applyProfileToConversation(uid);
        persistProfile(uid, false);
    }
    return ingested;
}

void ZaloClient::lookupCompositeMembers() {
    if (!m_isLoggedIn || m_compositeLookupInFlight || m_compositeLookups.isEmpty()) return;
    constexpr int kMaxCompositeRetries = 3;
    QStringList batch;
    for (auto it = m_compositeLookups.begin(); it != m_compositeLookups.end() && batch.size() < 100;) {
        batch << *it;
        m_compositeAsked.insert(*it);
        it = m_compositeLookups.erase(it);
    }
    m_compositeLookupInFlight = true;
    const quint64 gen = m_accountLoadGen;
    m_apiClient->session()->fetchGroupMembersInfo(batch, [this, gen, batch](bool ok, const QJsonValue& data, const QString&, int) {
        if (gen != m_accountLoadGen) return;
        m_compositeLookupInFlight = false;
        if (ok) {
            if (m_offlineStore) m_offlineStore->beginBatch();
            m_conversationModel->beginBatch();
            ProfileIngestOptions options;
            options.skipExisting = true;
            const QSet<QString> named = ingestProfiles(data.toObject().value("profiles").toObject(), options);
            refreshGroupSenderPrefixes(named);
            for (auto g = m_groupRosters.cbegin(); g != m_groupRosters.cend(); ++g) {
                bool affected = false;
                for (const QString& id : g->members) {
                    if (named.contains(id)) {
                        affected = true;
                        break;
                    }
                }
                if (!affected) continue;
                m_groupMembersCache.remove(g.key());
                if (m_groups.value(g.key()).avatar.isEmpty()) updateGroupComposite(g.key());
            }
            m_conversationModel->endBatch();
            if (m_offlineStore) m_offlineStore->endBatch();
            m_messageModel->refreshSenders();
        }
        for (const QString& id : batch) {
            if (!displayNameOf(id).isEmpty()) {
                m_compositeRetries.remove(id);
                continue;
            }
            const int attempts = ++m_compositeRetries[id];
            if (attempts > kMaxCompositeRetries) continue;
            m_compositeAsked.remove(id);
            m_compositeLookups.insert(id);
        }
        if (!m_compositeLookups.isEmpty() && !m_compositeLookupTimer->isActive()) m_compositeLookupTimer->start();
    });
}

QVariantList ZaloClient::groupMembers(const QString& groupId) {
    if (groupId.isEmpty()) return {};
    if (!m_groupRosters.contains(groupId)) {
        if (m_isLoggedIn) loadGroupInfo({groupId});
        return {};
    }
    const auto cached = m_groupMembersCache.constFind(groupId);
    if (cached != m_groupMembersCache.cend()) return *cached;
    const GroupRoster& roster = m_groupRosters[groupId];
    QVariantList owner, admins, members;
    bool missing = false;
    for (const QString& id : roster.members) {
        const bool isMe = !m_myUid.isEmpty() && id == m_myUid;
        const QString name = isMe ? m_userName : displayNameOf(id);
        if (name.isEmpty() && !isMe) missing = true;
        const QString role = id == roster.creator ? QStringLiteral("owner")
                             : roster.admins.contains(id) ? QStringLiteral("admin") : QStringLiteral("member");
        const QVariantMap entry{{"id", id}, {"name", name},
                                {"foldedName", Models::foldForSearch(name)},
                                {"avatar", isMe ? m_userAvatar : m_users.value(id).avatar},
                                {"role", role}, {"isMe", isMe}};
        (role == "owner" ? owner : role == "admin" ? admins : members).append(entry);
    }
    if (missing) resolveGroupMembers(groupId);
    const QVariantList result = owner + admins + members;
    m_groupMembersCache.insert(groupId, result);
    return result;
}

QString ZaloClient::myGroupRole(const QString& groupId) const {
    const auto it = m_groupRosters.constFind(groupId);
    if (it == m_groupRosters.cend() || m_myUid.isEmpty()) return {};
    if (it->creator == m_myUid) return QStringLiteral("owner");
    if (it->admins.contains(m_myUid)) return QStringLiteral("admin");
    return it->members.contains(m_myUid) ? QStringLiteral("member") : QString();
}

void ZaloClient::resolveGroupMembers(const QString& groupId) {
    if (!m_isLoggedIn || m_memberLookupInFlight.contains(groupId)) return;
    QStringList unknown;
    for (const QString& id : m_groupRosters.value(groupId).members) {
        if (id != m_myUid && displayNameOf(id).isEmpty() && !m_unresolvedMembers.contains(id)) unknown << id;
        if (unknown.size() >= 100) break;
    }
    if (unknown.isEmpty()) return;
    m_memberLookupInFlight.insert(groupId);
    m_apiClient->session()->fetchGroupMembersInfo(unknown, [this, groupId, unknown](bool ok, const QJsonValue& data,
                                                                                    const QString&, int) {
        m_memberLookupInFlight.remove(groupId);
        if (!ok) return;
        if (m_offlineStore) m_offlineStore->beginBatch();
        m_conversationModel->beginBatch();
        ProfileIngestOptions options;
        options.conversations = ProfileIngestOptions::Conversations::IfPresent;
        const QSet<QString> resolved = ingestProfiles(data.toObject().value("profiles").toObject(), options);
        m_conversationModel->endBatch();
        if (m_offlineStore) m_offlineStore->endBatch();
        m_groupMembersCache.clear();
        refreshGroupSenderPrefixes(resolved);
        for (const QString& id : unknown) {
            if (displayNameOf(id).isEmpty()) {
                if (!m_unresolvedMembers.contains(id)) dropOldestIfFull(m_unresolvedMembers);
                m_unresolvedMembers.insert(id);
            }
        }
        updateGroupComposite(groupId);
        m_messageModel->refreshSenders();
        emit groupMembersChanged(groupId);
    });
}

void ZaloClient::setGroupDeputy(const QString& groupId, const QString& memberId, bool add) {
    if (!m_isLoggedIn || groupId.isEmpty() || memberId.isEmpty()) return;
    m_apiClient->session()->setGroupDeputy(groupId, memberId, add,
        [this, groupId, memberId, add](bool ok, const QJsonValue&, const QString& err, int code) {
            if (!ok) {
                emit notice((add ? L("Không thêm được phó nhóm: ", "Could not add deputy: ")
                                 : L("Không gỡ được phó nhóm: ", "Could not remove deputy: ")) + friendlyError(err, code));
                return;
            }
            if (add) m_groupRosters[groupId].admins.insert(memberId);
            else m_groupRosters[groupId].admins.remove(memberId);
            m_groupMembersCache.remove(groupId);
            emit groupMembersChanged(groupId);
            if (groupId == m_currentConvId) emit composerStateChanged();
            emit notice(add ? L("Đã thêm phó nhóm", "Deputy added") : L("Đã gỡ quyền phó nhóm", "Deputy removed"));
        });
}

void ZaloClient::transferGroupOwner(const QString& groupId, const QString& memberId) {
    if (!m_isLoggedIn || groupId.isEmpty() || memberId.isEmpty()) return;
    m_apiClient->session()->changeGroupOwner(groupId, memberId,
        [this, groupId, memberId](bool ok, const QJsonValue&, const QString& err, int code) {
            if (!ok) {
                emit notice(L("Không chuyển được quyền trưởng nhóm: ", "Could not transfer ownership: ")
                            + friendlyError(err, code));
                return;
            }
            m_groupRosters[groupId].creator = memberId;
            m_groupRosters[groupId].admins.remove(memberId);
            m_groupMembersCache.remove(groupId);
            emit groupMembersChanged(groupId);
            if (groupId == m_currentConvId) emit composerStateChanged();
            loadGroupInfo({groupId});
            emit notice(L("Đã chuyển quyền trưởng nhóm", "Ownership transferred"));
        });
}

void ZaloClient::disperseGroup(const QString& groupId) {
    if (!m_isLoggedIn || groupId.isEmpty()) return;
    m_apiClient->session()->disperseGroup(groupId, [this, groupId](bool ok, const QJsonValue&, const QString& err, int code) {
        if (!ok) {
            emit notice(L("Không giải tán được nhóm: ", "Could not disband the group: ") + friendlyError(err, code));
            return;
        }
        if (groupId == m_currentConvId) openWelcomeScreen();
        m_conversationModel->removeConversation(groupId);
        m_groupIds.remove(groupId);
        m_groups.remove(groupId);
        m_groupVersions.remove(groupId);
        m_groupRosters.remove(groupId);
        m_groupMembersCache.remove(groupId);
        if (m_offlineStore) m_offlineStore->deleteConversation(groupId);
        rebuildContacts();
        emit notice(L("Đã giải tán nhóm", "Group disbanded"));
    });
}

void ZaloClient::openLink(const QString& url, const QString& title, const QString& thumb) {
    if (url.isEmpty()) return;
    if (UrlPolicy::isLocalReference(url)) {
        emit notice(L("Liên kết không hợp lệ.", "This link is not valid."));
        return;
    }
    if (GroupAdmin::isGroupLink(url)) {
        m_groupAdmin->openJoin(url);
        return;
    }
    if (const DeepLink link = DeepLink::parse(QUrl::fromUserInput(url).toString()); link.isValid()) {
        runDeepLink(link);
        return;
    }
    if (isAppOnlyLink(url)) {
        emit appOnlyLinkRequested(url, title, thumb);
        return;
    }
    openExternalUrl(url);
}

QString ZaloClient::mapUrlFor(const QString& provider, double lat, double lng, const QString& label) const {
    if (!std::isfinite(lat) || !std::isfinite(lng)) return {};
    const QString latStr = QString::number(lat, 'f', 6);
    const QString lngStr = QString::number(lng, 'f', 6);
    const QString key = provider.isEmpty() ? m_mapProvider : provider;
    if (key == QLatin1String("apple")) {
        const QString q = label.trimmed().isEmpty() ? (latStr + QLatin1Char(',') + lngStr) : label.trimmed();
        return QStringLiteral("https://maps.apple.com/?ll=%1,%2&q=%3")
            .arg(latStr, lngStr, QString::fromUtf8(QUrl::toPercentEncoding(q)));
    }
    if (key == QLatin1String("osm")) {
        return QStringLiteral("https://www.openstreetmap.org/?mlat=%1&mlon=%2#map=16/%1/%2").arg(latStr, lngStr);
    }
    if (key == QLatin1String("here")) {
        return QStringLiteral("https://share.here.com/l/%1,%2").arg(latStr, lngStr);
    }
    if (key == QLatin1String("waze")) {
        return QStringLiteral("https://waze.com/ul?ll=%1,%2&navigate=yes").arg(latStr, lngStr);
    }
    if (key == QLatin1String("vietmap")) {
        return QStringLiteral("https://tools.vietmap.vn/live/?cp=%1,%2&z=16").arg(latStr, lngStr);
    }
    return QStringLiteral("https://www.google.com/maps/search/?api=1&query=%1,%2").arg(latStr, lngStr);
}

void ZaloClient::openLocationInMap(const QString& provider, double lat, double lng,
                                   const QString& label, const QString& fallbackHref) {
    if (std::isfinite(lat) && std::isfinite(lng) && (lat != 0.0 || lng != 0.0)) {
        const QString url = mapUrlFor(provider, lat, lng, label);
        if (!url.isEmpty()) {
            openExternalUrl(url);
            return;
        }
    }
    if (!fallbackHref.isEmpty()) openLink(fallbackHref);
}

bool ZaloClient::openDeepLink(const QString& url) {
    const DeepLink link = DeepLink::parse(url);
    if (!link.isValid()) {
        if (DeepLink::isLaunchUrl(url))
            emit notice(L("Zalos chưa mở được loại liên kết Zalo này.", "Zalos can't open this kind of Zalo link yet."));
        return false;
    }
    if (!m_isLoggedIn || !m_apiClient->session() || (m_appLock && m_appLock->locked())) {
        m_pendingDeepLink = url.trimmed();
        return true;
    }
    runDeepLink(link);
    return true;
}

void ZaloClient::flushPendingDeepLink() {
    if (m_pendingDeepLink.isEmpty() || !m_isLoggedIn || !m_apiClient->session()) return;
    if (m_appLock && m_appLock->locked()) return;
    const DeepLink link = DeepLink::parse(std::exchange(m_pendingDeepLink, QString()));
    if (link.isValid()) runDeepLink(link);
}

void ZaloClient::runDeepLink(const DeepLink& link) {
    if (!m_isLoggedIn || !m_apiClient->session()) {
        emit notice(L("Bạn cần đăng nhập trước.", "Please sign in first."));
        return;
    }
    QPointer<ZaloClient> self(this);
    switch (link.kind) {
    case DeepLink::Kind::GroupInvite:
        m_groupAdmin->openJoin(link.value);
        return;
    case DeepLink::Kind::CreateGroup:
        setCurrentNavigationTab(QStringLiteral("messages"));
        m_ui->openCreateGroup();
        return;
    case DeepLink::Kind::Thread: {
        const QString id = link.value;
        if (m_conversationModel->contains(id) || m_groupIds.contains(id) || m_users.contains(id)) {
            const bool group = isGroupThread(id);
            const Profile p = group ? m_groups.value(id) : m_users.value(id);
            openConversationWithContact(id, p.name, p.avatar);
        } else {
            viewProfile(id);
        }
        return;
    }
    case DeepLink::Kind::Phone: {
        const bool openChat = link.openChat;
        m_apiClient->session()->findUserByPhone(link.value, [self, openChat](bool ok, const QJsonValue& data, const QString&, int code) {
            if (self) self->openUserFromLookup(ok, data, code, openChat, true);
        });
        return;
    }
    case DeepLink::Kind::Username: {
        const bool openChat = link.openChat;
        m_apiClient->session()->findUserByUsername(link.value, [self, openChat](bool ok, const QJsonValue& data, const QString&, int code) {
            if (self) self->openUserFromLookup(ok, data, code, openChat, false);
        });
        return;
    }
    case DeepLink::Kind::None:
        return;
    }
}

void ZaloClient::openUserFromLookup(bool ok, const QJsonValue& data, int code, bool openChat, bool byPhone) {
    const QJsonObject obj = data.toObject();
    const QString uid = idOf(obj.value("uid"));
    if (!ok || uid.isEmpty()) {
        if (code == 216 || ok) {
            emit notice(byPhone ? L("Số điện thoại chưa đăng ký Zalo hoặc không cho phép tìm kiếm.",
                                    "This number isn't on Zalo or doesn't allow search.")
                                : L("Không tìm thấy người dùng với tên này.", "No user found with this username."));
        } else {
            emit notice(L("Không mở được liên kết: ", "Couldn't open the link: ") + friendlyError(QString(), code));
        }
        return;
    }
    const QString name = pickName(obj);
    const QString avatar = obj.value("avatar").toString();
    m_users[uid] = {name, avatar, 0};
    noteAccountFlags(uid, obj);
    if (openChat && uid != m_myUid) openConversationWithContact(uid, name, avatar);
    else viewProfile(uid);
}

QString ZaloClient::linkifyText(const QString& text) const {
    return Models::MessageModel::linkifyPlain(text);
}

QUrl ZaloClient::externalUrl(const QString& url) {
    const QString trimmed = url.trimmed();
    if (trimmed.isEmpty()) return QUrl();
    const QUrl u = QUrl::fromUserInput(trimmed);
    if (!u.isValid() || u.scheme().isEmpty()) return QUrl();
    if (u.isLocalFile()) return u;
    const QString scheme = u.scheme().toLower();
    if (scheme == QLatin1String("mailto") || scheme == QLatin1String("tel")) return u;
    return UrlPolicy::isWebUrl(u) ? u : QUrl();
}

QString ZaloClient::forwardableLocalPath(const QString& mediaUrl) {
    const QString t = mediaUrl.trimmed();
    if (t.isEmpty()) return {};
    const QUrl u(t);
    const QString path = u.isLocalFile() ? u.toLocalFile() : (u.scheme().isEmpty() ? t : QString());
    if (path.isEmpty() || !QFileInfo(path).isAbsolute()) return {};
    const QFileInfo fi(path);
    return fi.isFile() && fi.isReadable() ? fi.absoluteFilePath() : QString();
}

bool ZaloClient::openExternalUrl(const QString& url) {
    const QUrl u = externalUrl(url);
    if (!u.isValid()) {
        emit notice(L("Liên kết không hợp lệ.", "This link is not valid."));
        return false;
    }
    if (u.isLocalFile()) return openLocalFile(u.toLocalFile());
    if (!Fs::FileUtils::sandboxed()) {
        const QString failureFile = nextOpenFailureFile();
        if (Fs::FileUtils::openUrlDetached(u.toString(QUrl::FullyEncoded), failureFile)) {
            watchOpenFailure(failureFile, u);
            return true;
        }
    }
    if (QDesktopServices::openUrl(u)) return true;
    reportOpenFailure(u);
    return false;
}

QString ZaloClient::nextOpenFailureFile() {
    const QString dir = QStandardPaths::writableLocation(QStandardPaths::CacheLocation) + QStringLiteral("/open");
    if (!QDir().mkpath(dir)) return QString();
    const QDateTime staleBefore = QDateTime::currentDateTime().addSecs(-60);
    const QFileInfoList old = QDir(dir).entryInfoList({QStringLiteral("*.fail")}, QDir::Files);
    for (const QFileInfo& fi : old) {
        if (fi.lastModified() < staleBefore) QFile::remove(fi.absoluteFilePath());
    }
    return dir + QStringLiteral("/%1-%2.fail").arg(QCoreApplication::applicationPid()).arg(++m_openSeq);
}

void ZaloClient::watchOpenFailure(const QString& failureFile, const QUrl& url) {
    if (failureFile.isEmpty()) return;
    auto* timer = new QTimer(this);
    timer->setInterval(250);
    auto ticks = std::make_shared<int>(0);
    connect(timer, &QTimer::timeout, this, [this, timer, ticks, failureFile, url]() {
        if (QFile::exists(failureFile)) {
            QFile::remove(failureFile);
            timer->stop();
            timer->deleteLater();
            reportOpenFailure(url);
            return;
        }
        if (++(*ticks) >= 40) {
            timer->stop();
            timer->deleteLater();
        }
    });
    timer->start();
}

void ZaloClient::reportOpenFailure(const QUrl& url) {
    copyText(url.toString());
    const QString scheme = url.scheme().toLower();
    if (scheme == QLatin1String("http") || scheme == QLatin1String("https")) {
        emit notice(L("Không mở được liên kết vì máy chưa có trình duyệt mặc định. Đã sao chép liên kết — hãy cài "
                      "hoặc chọn trình duyệt mặc định trong cài đặt hệ thống rồi dán vào trình duyệt.",
                      "Couldn't open the link because no default web browser is set up. The link was copied — "
                      "install or choose a default browser in your system settings, then paste it there."));
        return;
    }
    emit notice(L("Không có ứng dụng nào mở được liên kết này. Đã sao chép liên kết.",
                  "No app can open this link. The link was copied."));
}

bool ZaloClient::isRiskyToOpen(const QString& path) {
    static const QSet<QString> kRisky{
        QStringLiteral("desktop"), QStringLiteral("exe"), QStringLiteral("msi"), QStringLiteral("bat"), QStringLiteral("cmd"),
        QStringLiteral("com"), QStringLiteral("scr"), QStringLiteral("jar"), QStringLiteral("sh"), QStringLiteral("bash"),
        QStringLiteral("run"), QStringLiteral("bin"), QStringLiteral("appimage"), QStringLiteral("py"), QStringLiteral("pl"),
        QStringLiteral("ps1"), QStringLiteral("vbs"), QStringLiteral("lnk"), QStringLiteral("flatpakref"),
        QStringLiteral("flatpakrepo")};
    return kRisky.contains(QFileInfo(path).suffix().toLower());
}

bool ZaloClient::openLocalFile(const QString& path) {
    if (isRiskyToOpen(path)) {
        Fs::FileUtils::openLocalPath(QFileInfo(path).absolutePath());
        emit notice(L("Tệp này có thể chạy chương trình nên Zalos mở thư mục chứa tệp thay vì mở trực tiếp.",
                      "This file can run programs, so Zalos opened its folder instead of the file."));
        return true;
    }
    if (Fs::FileUtils::openLocalPath(path)) return true;
    emit notice(L("Không có ứng dụng nào mở được tệp này. Tệp vẫn được lưu tại ", "No app could open this file. It is saved at ")
                + QDir::toNativeSeparators(path));
    return false;
}

bool ZaloClient::isAppOnlyLink(const QString& url) {
    const QUrl u = QUrl::fromUserInput(url);
    const QString host = u.host().toLower();
    if (host == QLatin1String("zalo.video") || host.endsWith(QLatin1String(".zalo.video"))) return true;
    if (host != QLatin1String("zalo.me") && host != QLatin1String("www.zalo.me")) return false;
    const QString path = u.path();
    return path.startsWith(QLatin1String("/v/")) || path.startsWith(QLatin1String("/s/"));
}

QVariantMap ZaloClient::qrModules(const QString& text) const {
    QVariantMap out{{"size", 0}, {"modules", QVariantList{}}};
    if (text.isEmpty()) return out;
    const auto qr = QrEncoder::encodeBytes(text.toUtf8());
    if (!qr) return out;
    QVariantList modules;
    modules.reserve(static_cast<qsizetype>(qr->modules.size()));
    for (uint8_t module : qr->modules)
        modules.append(module != 0);
    out["size"] = qr->size;
    out["modules"] = modules;
    return out;
}

QVariantList ZaloClient::groupsForInvite(const QString& userId) const {
    struct Row {
        QCollatorSortKey key;
        QVariantMap map;
    };
    QCollator collator;
    QVector<Row> rows;
    rows.reserve(m_groupIds.size());
    for (const QString& id : m_groupIds) {
        const Profile p = m_groups.value(id);
        if (p.name.isEmpty()) continue;
        const auto roster = m_groupRosters.constFind(id);
        const bool isMember = roster != m_groupRosters.cend() && roster->members.contains(userId);
        rows.append(Row{collator.sortKey(p.name), QVariantMap{{"id", id}, {"name", p.name}, {"avatar", p.avatar}, {"memberCount", p.memberCount}, {"isMember", isMember}}});
    }
    std::sort(rows.begin(), rows.end(), [](const Row& a, const Row& b) { return a.key < b.key; });
    QVariantList out;
    out.reserve(rows.size());
    for (const Row& row : std::as_const(rows)) out.append(row.map);
    return out;
}

QVariantMap ZaloClient::nextVoiceAfter(const QString& msgId) const {
    const QString conv = threadOfMessage(msgId);
    if (conv.isEmpty()) return {};
    bool after = false;
    for (const auto& m : m_messageModel->threadOf(conv)) {
        if (after && m.messageType == QLatin1String("voice") && !m.isRecalled && !m.href.isEmpty())
            return {{QStringLiteral("id"), m.id}, {QStringLiteral("url"), m.href}};
        if (m.id == msgId) after = true;
    }
    return {};
}

void ZaloClient::setScrollAnchor(const QString& convId, const QString& msgId) {
    if (convId.isEmpty()) return;
    if (msgId.isEmpty()) m_scrollAnchors.remove(convId);
    else m_scrollAnchors.insert(convId, msgId);
}

QString ZaloClient::scrollAnchor(const QString& convId) const {
    return m_scrollAnchors.value(convId);
}

void ZaloClient::loadQuickMessages() {
    if (!m_isLoggedIn) return;
    m_apiClient->session()->fetchQuickMessages([this](bool ok, const QJsonValue& data, const QString&, int) {
        if (!ok) return;
        QVariantList items;
        for (const QJsonValue& v : data.toObject().value("items").toArray()) {
            const QJsonObject q = v.toObject();
            const QString text = q.value("message").toObject().value("title").toString();
            if (text.isEmpty()) continue;
            items.append(QVariantMap{{"id", q.value("id").toVariant().toLongLong()},
                                     {"keyword", q.value("keyword").toString()},
                                     {"text", text},
                                     {"hasMedia", !q.value("media").toObject().value("items").toArray().isEmpty()}});
        }
        m_quickMessages = items;
        emit quickMessagesChanged();
    });
}

void ZaloClient::createQuickMessage(const QString& keyword, const QString& title) {
    if (!m_isLoggedIn || keyword.trimmed().isEmpty() || title.trimmed().isEmpty()) return;
    m_apiClient->session()->createQuickMessage(keyword.trimmed(), title.trimmed(),
        [this](bool ok, const QJsonValue&, const QString& error, int code) {
            if (!ok) { emit notice(L("Không thể tạo tin nhắn nhanh: ", "Couldn't create quick message: ") + friendlyError(error, code)); return; }
            loadQuickMessages();
        });
}

void ZaloClient::updateQuickMessage(qint64 id, const QString& keyword, const QString& title) {
    if (!m_isLoggedIn || id <= 0 || keyword.trimmed().isEmpty() || title.trimmed().isEmpty()) return;
    m_apiClient->session()->updateQuickMessage(id, keyword.trimmed(), title.trimmed(),
        [this](bool ok, const QJsonValue&, const QString& error, int code) {
            if (!ok) { emit notice(L("Không thể cập nhật tin nhắn nhanh: ", "Couldn't update quick message: ") + friendlyError(error, code)); return; }
            loadQuickMessages();
        });
}

void ZaloClient::deleteQuickMessage(qint64 id) {
    if (!m_isLoggedIn || id <= 0) return;
    m_apiClient->session()->deleteQuickMessage(id, [this](bool ok, const QJsonValue&, const QString& error, int code) {
        if (!ok) { emit notice(L("Không thể xóa tin nhắn nhanh: ", "Couldn't delete quick message: ") + friendlyError(error, code)); return; }
        loadQuickMessages();
    });
}

namespace {

bool parseSettingScalar(const QJsonValue& v, int& out) {
    if (v.isBool()) {
        out = v.toBool() ? 1 : 0;
        return true;
    }
    if (v.isDouble()) {
        out = v.toInt();
        return true;
    }
    if (v.isString()) {
        const QString s = v.toString().trimmed();
        if (s.compare(QLatin1String("true"), Qt::CaseInsensitive) == 0) {
            out = 1;
            return true;
        }
        if (s.compare(QLatin1String("false"), Qt::CaseInsensitive) == 0) {
            out = 0;
            return true;
        }
        bool intOk = false;
        const int n = s.toInt(&intOk);
        if (intOk) {
            out = n;
            return true;
        }
    }
    return false;
}

QJsonObject toSettingsObject(const QJsonValue& value) {
    if (value.isObject()) return value.toObject();
    if (value.isString()) {
        const QJsonDocument doc = QJsonDocument::fromJson(value.toString().toUtf8());
        if (doc.isObject()) return doc.object();
    }
    return {};
}

void collectServerSettings(const QJsonObject& obj, QHash<QString, int>& out, int depth) {
    if (obj.isEmpty() || depth > 2) return;
    if (obj.contains(QLatin1String("data"))) {
        const QJsonObject inner = toSettingsObject(obj.value(QLatin1String("data")));
        if (!inner.isEmpty()) {
            collectServerSettings(inner, out, depth + 1);
        }
    }
    for (auto it = obj.constBegin(); it != obj.constEnd(); ++it) {
        const QString& key = it.key();
        if (key == QLatin1String("data") || key == QLatin1String("setting")
            || key == QLatin1String("settings") || key == QLatin1String("setting2")) {
            continue;
        }
        if (it.value().isObject()) {
            collectServerSettings(it.value().toObject(), out, depth + 1);
        }
    }
    for (const char* nestedKey : {"setting2", "settings", "setting"}) {
        const QLatin1String key(nestedKey);
        if (!obj.contains(key)) continue;
        const QJsonObject nested = toSettingsObject(obj.value(key));
        if (!nested.isEmpty()) {
            collectServerSettings(nested, out, depth + 1);
        }
    }
    for (auto it = obj.constBegin(); it != obj.constEnd(); ++it) {
        int val = 0;
        if (parseSettingScalar(it.value(), val)) {
            out[it.key()] = val;
        }
    }
}

}

void ZaloClient::applyServerSettings(const QJsonValue& data) {
    const QJsonObject root = toSettingsObject(data);
    if (root.isEmpty()) return;
    QHash<QString, int> parsed;
    collectServerSettings(root, parsed, 0);
    if (parsed.isEmpty()) return;
    for (auto it = parsed.constBegin(); it != parsed.constEnd(); ++it) {
        m_serverSettings[it.key()] = it.value();
    }
    if (m_conversationModel) m_conversationModel->setSplitPriorityInbox(splitPriorityInbox());
    emit serverSettingsChanged();
}

void ZaloClient::setSplitPriorityInbox(bool enabled) {
    setServerSetting(QStringLiteral("archivedChatStatus"), enabled ? 1 : 0);
}

void ZaloClient::loadServerSettings() {
    if (!m_isLoggedIn || !m_apiClient || !m_apiClient->session()) return;
    QPointer<ZaloClient> self(this);
    m_apiClient->session()->getSettings([self](bool ok, const QJsonValue& data, const QString& error, int code) {
        if (!self || !self->m_isLoggedIn) return;
        if (!ok) {
            qWarning() << "[ZaloClient] loadServerSettings failed:" << code << error;
            return;
        }
        self->applyServerSettings(data);
    });
}

void ZaloClient::setServerSetting(const QString& type, int value) {
    if (!m_isLoggedIn || type.isEmpty() || !m_apiClient || !m_apiClient->session()) return;
    const bool hadPrevious = m_serverSettings.contains(type);
    const int previous = m_serverSettings.value(type);
    m_serverSettings[type] = value;
    if (m_conversationModel && type == QLatin1String("archivedChatStatus")) {
        m_conversationModel->setSplitPriorityInbox(value != 0);
    }
    emit serverSettingsChanged();
    QPointer<ZaloClient> self(this);
    m_apiClient->session()->updateSetting(type, value, [self, type, hadPrevious, previous](bool ok, const QJsonValue&, const QString& error, int) {
        if (!self) return;
        if (ok) return;
        if (hadPrevious) self->m_serverSettings[type] = previous;
        else self->m_serverSettings.remove(type);
        if (self->m_conversationModel && type == QLatin1String("archivedChatStatus")) {
            self->m_conversationModel->setSplitPriorityInbox(self->splitPriorityInbox());
        }
        emit self->serverSettingsChanged();
        emit self->notice(self->L("Không thể cập nhật cài đặt: ", "Couldn't update setting: ") + self->friendlyError(error));
    });
}

bool ZaloClient::kikiAvailable() const {
    return (m_apiClient && m_apiClient->session())
        ? m_apiClient->session()->kikiAssistantConfig().value(QStringLiteral("enable")).toVariant().toBool()
        : false;
}

QString ZaloClient::kikiUrl() const {
    return (m_apiClient && m_apiClient->session())
        ? m_apiClient->session()->kikiAssistantConfig().value(QStringLiteral("h5_url")).toString()
        : QString();
}

void ZaloClient::loadReminders() {
    m_reminders.clear();
    if (!m_isLoggedIn || m_currentConvId.isEmpty()) {
        m_loadingReminders = false;
        emit remindersChanged();
        return;
    }
    const QString conv = m_currentConvId;
    m_loadingReminders = true;
    emit remindersChanged();
    m_apiClient->session()->listReminders(conv, isGroupThread(conv),
        [this, conv](bool ok, const QJsonValue& data, const QString&, int) {
            if (conv != m_currentConvId) return;
            m_loadingReminders = false;
            m_reminders.clear();
            QJsonArray arr;
            if (data.isArray()) {
                arr = data.toArray();
            } else {
                const QJsonObject o = data.toObject();
                for (const char* k : {"list", "items", "data", "reminders", "topics"}) {
                    if (o.value(QLatin1String(k)).isArray()) { arr = o.value(QLatin1String(k)).toArray(); break; }
                }
            }
            for (const QJsonValue& v : arr) {
                const QJsonObject r = v.toObject();
                QString id = r.value("id").toVariant().toString();
                if (id.isEmpty()) id = r.value("topicId").toVariant().toString();
                if (id.isEmpty()) id = r.value("reminderId").toVariant().toString();
                const QJsonValue pv = r.value("params");
                QString title = pv.isObject() ? pv.toObject().value("title").toString()
                              : (pv.isString() ? QJsonDocument::fromJson(pv.toString().toUtf8()).object().value("title").toString()
                                               : r.value("title").toString());
                if (id.isEmpty() && title.isEmpty()) continue;
                m_reminders.append(QVariantMap{{"id", id}, {"title", title}, {"emoji", r.value("emoji").toString()},
                                               {"startTime", r.value("startTime").toVariant().toLongLong()},
                                               {"repeat", r.value("repeat").toInt()},
                                               {"creatorUid", r.value("creatorUid").toVariant().toString()}});
            }
            emit remindersChanged();
        });
}

void ZaloClient::createReminder(const QString& title, qint64 startTimeMs, const QString& emoji, int repeat) {
    if (!m_isLoggedIn || m_currentConvId.isEmpty() || title.trimmed().isEmpty()) return;
    const QString conv = m_currentConvId;
    m_apiClient->session()->createReminder(conv, isGroupThread(conv), title.trimmed(), emoji, startTimeMs, repeat,
        [this, conv](bool ok, const QJsonValue&, const QString& error, int) {
            if (!ok) { emit notice(L("Không thể tạo nhắc hẹn: ", "Couldn't create reminder: ") + friendlyError(error)); return; }
            emit notice(L("Đã tạo nhắc hẹn", "Reminder created"));
            if (conv == m_currentConvId) loadReminders();
        });
}

void ZaloClient::removeReminder(const QString& reminderId) {
    if (!m_isLoggedIn || m_currentConvId.isEmpty() || reminderId.isEmpty()) return;
    const QString conv = m_currentConvId;
    m_apiClient->session()->removeReminder(conv, isGroupThread(conv), reminderId,
        [this, conv](bool ok, const QJsonValue&, const QString& error, int) {
            if (!ok) { emit notice(L("Không thể xóa nhắc hẹn: ", "Couldn't delete reminder: ") + friendlyError(error)); return; }
            if (conv == m_currentConvId) loadReminders();
        });
}

void ZaloClient::createNote(const QString& title) {
    if (!m_isLoggedIn || m_currentConvId.isEmpty() || title.trimmed().isEmpty()) return;
    if (!isGroupThread(m_currentConvId)) {
        emit notice(L("Ghi chú chỉ dùng trong nhóm", "Notes are only available in groups"));
        return;
    }
    const QString conv = m_currentConvId;
    m_apiClient->session()->createNote(conv, title.trimmed(), true,
        [this, conv](bool ok, const QJsonValue&, const QString& error, int) {
            if (!ok) { emit notice(L("Không thể tạo ghi chú: ", "Couldn't create note: ") + friendlyError(error)); return; }
            emit notice(L("Đã tạo ghi chú", "Note created"));
            if (conv == m_currentConvId && m_pinBoard) m_pinBoard->reload();
        });
}

QHash<QString, QJsonArray> ZaloClient::deliveredCandidates(const QJsonArray& msgs, bool isGroup) const {
    QHash<QString, QJsonArray> out;
    for (const QJsonValue& v : msgs) {
        const QJsonObject m = v.toObject();
        const QString from = idOf(m.value("uidFrom"));
        if (from.isEmpty() || from == "0" || from == m_myUid) continue;
        const QString type = m.value("msgType").toString();
        if (type == QLatin1String("chat.delete") || type == QLatin1String("group.poll")) continue;
        if (!undoTargetOf(m).isEmpty()) continue;
        if (idOf(m.value("msgId")).isEmpty()) continue;
        out[isGroup ? idOf(m.value("idTo")) : from].append(m);
    }
    return out;
}

void ZaloClient::sendDeliveredReceipts(const QJsonArray& msgs, bool isGroup) {
    if (!m_isLoggedIn || m_blockDelivered) return;
    const auto byThread = deliveredCandidates(msgs, isGroup);
    for (auto it = byThread.cbegin(); it != byThread.cend(); ++it) {
        m_apiClient->session()->sendDelivered(it.key(), isGroup, it.value(), [](bool, const QJsonValue&, const QString&, int) {});
    }
}

void ZaloClient::resolveUnknownUsers() {
    if (m_pendingUserLookups.isEmpty() || m_userLookupInFlight) return;
    QStringList ids;
    for (auto it = m_pendingUserLookups.begin(); it != m_pendingUserLookups.end() && ids.size() < 100;) {
        ids << *it;
        it = m_pendingUserLookups.erase(it);
    }
    m_userLookupInFlight = true;
    const quint64 gen = m_accountLoadGen;
    m_apiClient->session()->fetchUserInfo(ids, [this, ids, gen](bool ok, const QJsonValue& data, const QString&, int) {
        if (gen != m_accountLoadGen) return;
        m_userLookupInFlight = false;
        if (!m_pendingUserLookups.isEmpty()) m_userLookupTimer->start();
        QSet<QString> resolved;
        if (ok) {
            m_conversationModel->beginBatch();
            ProfileIngestOptions options;
            options.conversations = ProfileIngestOptions::Conversations::Always;
            options.myDocumentsAlias = true;
            resolved = ingestProfiles(data.toObject().value("changed_profiles").toObject(), options);
            refreshGroupSenderPrefixes(resolved);
            m_conversationModel->endBatch();
            m_groupMembersCache.clear();
            m_messageModel->refreshSenders();
        }
        QStringList missing;
        for (const QString& id : ids) {
            if (!resolved.contains(id) && displayNameOf(id).isEmpty() && !m_unresolvedMembers.contains(id)) {
                missing << id;
            }
        }
        if (missing.isEmpty() || !m_isLoggedIn || !m_apiClient->session()) return;
        m_apiClient->session()->fetchGroupMembersInfo(missing, [this, missing, gen](bool ok2, const QJsonValue& d2,
                                                                                    const QString&, int) {
            if (gen != m_accountLoadGen || !ok2) return;
            m_conversationModel->beginBatch();
            ProfileIngestOptions options;
            options.conversations = ProfileIngestOptions::Conversations::IfPresent;
            const QSet<QString> resolved2 = ingestProfiles(d2.toObject().value("profiles").toObject(), options);
            refreshGroupSenderPrefixes(resolved2);
            for (const QString& id : missing) {
                if (displayNameOf(id).isEmpty()) {
                    if (!m_unresolvedMembers.contains(id)) dropOldestIfFull(m_unresolvedMembers);
                    m_unresolvedMembers.insert(id);
                }
            }
            m_conversationModel->endBatch();
            m_groupMembersCache.clear();
            m_messageModel->refreshSenders();
        });
    });
}

void ZaloClient::queueUnknownSenders(int first, int last) {
    bool queued = false;
    QSet<QString> checked;
    auto maybeQueue = [&](const QString& uid) {
        if (uid.isEmpty() || uid == QLatin1String("0") || uid == QLatin1String("-1")
            || uid == QLatin1String("system") || uid == m_myUid) return;
        if (checked.contains(uid)) return;
        checked.insert(uid);
        if (!displayNameOf(uid).isEmpty() || m_groupIds.contains(uid) || m_unresolvedMembers.contains(uid)) return;
        m_pendingUserLookups.insert(uid);
        queued = true;
    };
    const auto& thread = m_messageModel->threadOf(m_currentConvId);
    for (int row = qMax(0, first); row <= last && row < thread.size(); ++row) {
        const auto& item = thread.at(row);
        maybeQueue(item.senderId);
        for (const auto& men : item.mentions) {
            maybeQueue(men.uid);
        }
        if (!m_rawMessages.isEmpty()) {
            const auto raw = m_rawMessages.constFind(item.id);
            if (raw != m_rawMessages.constEnd() && !raw->isEmpty()) {
                maybeQueue(idOf(raw->value("quote").toObject().value("ownerId")));
            }
        }
    }
    if (queued && m_isLoggedIn) m_userLookupTimer->start();
}

void ZaloClient::rebuildContacts() {
    if (m_friendIds.size() + m_groups.size() <= 50) {
        if (m_rebuildContactsTimer) m_rebuildContactsTimer->stop();
        rebuildContactsNow();
        return;
    }
    if (m_rebuildContactsTimer && !m_rebuildContactsTimer->isActive())
        m_rebuildContactsTimer->start();
}

void ZaloClient::rebuildContactsNow() {
    QVector<Models::ContactItem> items;
    items.reserve(m_friendIds.size() + m_groups.size());
    for (const QString& uid : m_friendIds) {
        const Profile p = m_users.value(uid);
        Models::ContactItem c;
        c.id = uid;
        c.name = displayNameOf(uid);
        c.avatarUrl = p.avatar;
        c.isOnline = m_onlineIds.contains(uid);
        c.category = "friends";
        items.append(c);
    }
    for (auto it = m_groups.cbegin(); it != m_groups.cend(); ++it) {
        Models::ContactItem c;
        c.id = it.key();
        c.name = it->name;
        c.avatarUrl = it->avatar;
        c.isGroup = true;
        c.memberCount = it->memberCount;
        c.isOnline = m_onlineIds.contains(c.id);
        c.category = "groups";
        items.append(c);
    }
    for (Models::ContactItem c : m_friendRequests) {
        c.isOnline = m_onlineIds.contains(c.id);
        items.append(c);
    }
    m_contactModel->setContacts(items);
    m_contactModel->setOnlineIds(m_onlineIds);
    syncFriendContext();
}

void ZaloClient::refreshContacts() {
    if (!m_isLoggedIn) return;
    loadAccountData();
}

void ZaloClient::ensureConversation(const QString& threadId, bool isGroup) {
    if (threadId.isEmpty() || m_conversationModel->contains(threadId)) return;
    Models::ConversationItem item;
    item.id = threadId;
    item.isGroup = isGroup;
    item.isMuted = m_mutedIds.contains(threadId);
    item.isOnline = !isGroup && m_onlineIds.contains(threadId);
    item.category = "priority";
    if (isGroup) {
        const Profile g = m_groups.value(threadId);
        item.name = g.name;
        item.avatarUrl = g.avatar;
        item.memberCount = g.memberCount;
        if (!m_groups.contains(threadId)) loadGroupInfo({threadId});
    } else {
        const Profile u = m_users.value(threadId);
        item.name = threadId == myCloudId() ? L("My Documents", "My Documents") : displayNameOf(threadId);
        item.avatarUrl = u.avatar;
        if (!m_users.contains(threadId)
            || (threadId == myCloudId() && m_users.value(threadId).avatar.isEmpty() && !m_unresolvedMembers.contains(threadId))) {
            m_pendingUserLookups.insert(threadId);
            m_userLookupTimer->start();
        }
    }
    m_conversationModel->upsertConversation(item);
    if (m_offlineStore) {
        m_offlineStore->saveConversation(item);
    }
}

void ZaloClient::applyProfileToConversation(const QString& id) {
    const bool isGroup = m_groups.contains(id);
    Profile p = isGroup ? m_groups.value(id) : m_users.value(id);
    if (!isGroup) p.name = displayNameOf(id);
    const bool changed = m_conversationModel->updateProfile(id, p.name, p.avatar, isGroup ? p.memberCount : -1);
    if (changed && m_offlineStore) {
        m_offlineStore->saveConversation(m_conversationModel->conversation(id));
    }
    if (id == m_currentConvId) {
        if (!p.name.isEmpty()) m_currentConvName = p.name;
        if (!p.avatar.isEmpty()) m_currentConvAvatar = p.avatar;
        emit currentConversationChanged();
    }
}

QString ZaloClient::resolvedSenderName(const Models::MessageItem& item) const {
    if (item.isMine) return m_userName;
    const QString alias = m_aliases.value(item.senderId);
    if (!alias.isEmpty()) return alias;
    if (!item.senderName.isEmpty()) return item.senderName;
    return displayNameOf(item.senderId);
}

QString ZaloClient::previewPrefixFor(const Models::MessageItem& item, bool isGroup) const {
    if (item.isMine) return L("Bạn: ", "You: ");
    if (isGroup && item.messageType != QLatin1String("system")) {
        const QString name = resolvedSenderName(item);
        if (!name.isEmpty()) return name + QStringLiteral(": ");
    }
    return QString();
}

void ZaloClient::refreshGroupSenderPrefixes(const QSet<QString>& uids) {
    if (uids.isEmpty() || m_lastGroupSender.isEmpty()) return;
    for (auto it = m_lastGroupSender.cbegin(); it != m_lastGroupSender.cend(); ++it) {
        if (!uids.contains(it.value().uid)) continue;
        const QString& convId = it.key();
        const auto conv = m_conversationModel->conversation(convId);
        if (conv.id.isEmpty() || !conv.isGroup || conv.lastTs != it.value().ts) continue;
        const QString name = displayNameOf(it.value().uid);
        if (name.isEmpty()) continue;
        m_conversationModel->setSenderPrefix(convId, name + QStringLiteral(": "));
        if (m_offlineStore) m_offlineStore->saveConversation(m_conversationModel->conversation(convId));
    }
}

}
