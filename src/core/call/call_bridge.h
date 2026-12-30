#pragma once

#include <QtQml/qqmlregistration.h>

#include <QByteArray>
#include <QHash>
#include <QJsonArray>
#include <QJsonObject>
#include <QList>
#include <QMap>
#include <QObject>
#include <QPointer>
#include <QString>
#include <QVariantMap>
#include <QVector>
#include "core/media/z_video_frame.h"
#include <QStringList>
#include "call_capture.h"
#include "call_devices.h"
#include "call_engine_process.h"
#include "call_texts.h"
#include "call_views.h"
#include "call_wire.h"
#include "group_call_tiles.h"

#include <atomic>
#include <functional>
#include <memory>

class QThread;
class QTimer;

namespace Zalos::Core::Network {
class ZaloSession;
}

namespace Zalos::Core::Call {

class PeerVideoDecoder;

class CallBridge : public QObject {
    Q_OBJECT
    QML_ANONYMOUS
    Q_PROPERTY(bool available READ isAvailable NOTIFY availabilityChanged FINAL)
    Q_PROPERTY(QString unavailableReason READ unavailableReason NOTIFY availabilityChanged FINAL)
    Q_PROPERTY(QString phase READ phase NOTIFY stateChanged FINAL)
    Q_PROPERTY(QString peerName READ peerName NOTIFY stateChanged FINAL)
    Q_PROPERTY(QString peerAvatar READ peerAvatar NOTIFY stateChanged FINAL)
    Q_PROPERTY(QVariantList peerMemberAvatars READ peerMemberAvatars NOTIFY stateChanged FINAL)
    Q_PROPERTY(int peerMemberCount READ peerMemberCount NOTIFY stateChanged FINAL)
    Q_PROPERTY(QString statusText READ statusText NOTIFY stateChanged FINAL)
    Q_PROPERTY(bool plainMedia READ plainMedia NOTIFY stateChanged FINAL)
    Q_PROPERTY(qint64 since READ since NOTIFY stateChanged FINAL)
    Q_PROPERTY(bool muted READ muted NOTIFY stateChanged FINAL)
    Q_PROPERTY(bool speakerOff READ speakerOff NOTIFY stateChanged FINAL)
    Q_PROPERTY(bool peerMuted READ peerMuted NOTIFY stateChanged FINAL)
    Q_PROPERTY(bool canAnswer READ canAnswer NOTIFY stateChanged FINAL)
    Q_PROPERTY(bool isVideo READ isVideo NOTIFY stateChanged FINAL)
    Q_PROPERTY(bool isGroup READ isGroup NOTIFY stateChanged FINAL)
    Q_PROPERTY(QQmlListProperty<Zalos::Core::Call::CallMemberView> groupMembers READ groupMembers NOTIFY stateChanged FINAL)
    Q_PROPERTY(bool peerCamOff READ peerCamOff NOTIFY stateChanged FINAL)
    Q_PROPERTY(bool peerSharing READ peerSharing NOTIFY stateChanged FINAL)
    Q_PROPERTY(bool weakNetwork READ weakNetwork NOTIFY stateChanged FINAL)
    Q_PROPERTY(bool held READ held NOTIFY stateChanged FINAL)
    Q_PROPERTY(bool peerHeld READ peerHeld NOTIFY stateChanged FINAL)
    Q_PROPERTY(bool upgradeRequest READ upgradeRequest NOTIFY stateChanged FINAL)
    Q_PROPERTY(bool videoSupported READ videoSupported CONSTANT FINAL)
    Q_PROPERTY(bool peerVideoActive READ peerVideoActive NOTIFY peerVideoChanged FINAL)
    Q_PROPERTY(bool recording READ recording NOTIFY stateChanged FINAL)
    Q_PROPERTY(QQmlListProperty<Zalos::Core::Call::CallVideoSourceView> groupVideoSources READ groupVideoSources NOTIFY groupVideoChanged FINAL)
    Q_PROPERTY(Zalos::Core::Call::GroupCallTileModel* groupTiles READ groupTiles CONSTANT FINAL)
    Q_PROPERTY(Zalos::Core::Call::CallDevices* devices READ devices CONSTANT FINAL)
    Q_PROPERTY(Zalos::Core::Call::CallCapture* capture READ capture CONSTANT FINAL)

public:
    explicit CallBridge(Network::ZaloSession* session, QObject* parent = nullptr);
    ~CallBridge() override;

    bool isAvailable() const { return m_unavailableReason.isEmpty(); }
    QString unavailableReason() const { return m_unavailableReason; }
    QString phase() const { return m_ui.value("phase").toString(); }
    QString ringKind() const;
    QString peerName() const {
        return m_groupName.isEmpty() ? m_ui.value("name").toString() : m_groupName;
    }
    QString peerAvatar() const {
        if (isGroup()) return QString();
        const QString avatar = m_ui.value("avatar").toString();
        if (!avatar.isEmpty() || !m_resolver) return avatar;
        const QString peer = !m_activePeer.isEmpty() ? m_activePeer : m_lastCallPeer;
        return peer.isEmpty() ? avatar : m_resolver(peer).second;
    }
    QString peerUid() const { return !m_activePeer.isEmpty() ? m_activePeer : m_lastCallPeer; }
    QVariantList peerMemberAvatars() const;
    int peerMemberCount() const;
    QString statusText() const { return m_ui.value("text").toString(); }
    CallNotice statusNotice() const { return noticeOf("statusCode", "statusParams"); }
    CallNotice activeNotice() const { return noticeOf("noticeCode", "noticeParams"); }
    bool plainMedia() const { return m_ui.value("plainMedia").toBool(); }
    qint64 since() const { return m_ui.value("since").toVariant().toLongLong(); }
    bool muted() const { return m_ui.value("muted").toBool(); }
    bool speakerOff() const { return m_ui.value("speakerOff").toBool(); }
    bool peerMuted() const { return m_ui.value("peerMuted").toBool(); }
    bool canAnswer() const { return phase() == "incoming" && !m_ui.value("noAnswer").toBool(); }
    bool isVideo() const { return m_ui.value("video").toBool() || m_isVideoMode; }
    bool isGroup() const { return m_ui.value("group").toBool() || m_isGroupMode || !m_groupName.isEmpty(); }
    QQmlListProperty<CallMemberView> groupMembers() { return viewList(this, &m_memberViews); }
    bool peerCamOff() const { return m_ui.value("peerCamOff").toBool(); }
    bool peerSharing() const { return m_ui.value("peerSharing").toBool(); }
    bool weakNetwork() const { return m_ui.value("network").toObject().value("weak").toBool(); }
    bool held() const { return m_ui.value("held").toBool(); }
    bool peerHeld() const { return m_ui.value("peerHeld").toBool(); }
    bool upgradeRequest() const { return m_ui.value("upgradeRequest").toBool(); }
    static bool videoSupported();
    bool peerVideoActive() const { return m_peerVideoActive; }


    Q_INVOKABLE void setPeerVideoSink(Zalos::Core::Media::ZVideoSink* sink);
    Q_INVOKABLE void setMemberVideoSink(int src, Zalos::Core::Media::ZVideoSink* sink);
    Q_INVOKABLE void reportTileWidth(int src, int width);
    QQmlListProperty<CallVideoSourceView> groupVideoSources() { return viewList(this, &m_groupVideoViews); }
    GroupCallTileModel* groupTiles() const { return m_groupTileModel; }
    CallDevices* devices() const { return m_devices; }
    CallCapture* capture() const { return m_capture; }

    void setLocalUser(const QString& uid, const QString& name, const QString& avatar);
    void setProfileResolver(std::function<QPair<QString, QString>(const QString& uid)> resolver);
    void setGroupInfoResolver(std::function<QVariantMap(const QString& convId)> resolver);
    void setQuickReplyPort(std::function<QVariantList()> quickMessages,
                           std::function<bool(const QString& convId, const QString& text)> sendText);

    Q_INVOKABLE void startVoiceCall(const QString& peerId, const QString& peerName, const QString& peerAvatar);
    Q_INVOKABLE void startVideoCall(const QString& peerId, const QString& peerName, const QString& peerAvatar);
    void startGroupCall(const QString& groupId, const QString& groupName, const QString& groupAvatar,
                        const QVariantList& members, bool isVideo = false,
                        const QVariantList& groupMemberAvatars = {}, int groupMemberCount = 0);
    Q_INVOKABLE void joinGroupCall(const QString& callId, const QString& groupId, const QString& hostId,
                                   const QString& name, const QString& avatar, bool isVideo = false);
    Q_INVOKABLE void setHold(bool on);
    Q_INVOKABLE void requestVideoUpgrade();
    Q_INVOKABLE void respondVideoUpgrade(bool accept);

    Q_INVOKABLE void accept(bool camStartOff = false);
    Q_INVOKABLE void reject();
    Q_INVOKABLE QVariantList quickReplyChoices() const;
    Q_INVOKABLE void rejectWithQuickReply(qint64 quickMessageId);
    Q_INVOKABLE void hangup();
    Q_INVOKABLE void setMuted(bool muted);
    bool recording() const { return m_ui.value(QStringLiteral("recording")).toBool(); }
    Q_INVOKABLE void setRecording(bool on);
    Q_INVOKABLE bool openRecordingsFolder() const;
    Q_INVOKABLE void setSpeakerOff(bool off);
#ifdef ZALOS_PLATFORM_ANDROID
    // Earpiece/speaker routing replaces the desktop device pickers on mobile.
    Q_PROPERTY(bool speakerphoneOn READ speakerphoneOn WRITE setSpeakerphoneOn NOTIFY stateChanged)
    Q_INVOKABLE void setSpeakerphoneOn(bool on);
    Q_INVOKABLE bool speakerphoneOn() const;
#endif

    void injectUiLineForTesting(const QByteArray& line) { onUiLine(line); }
    void injectEngineFrameForTesting(const QJsonObject& frame) { onEngineFrame(frame); }
    void injectUiBytesForTesting(const QByteArray& bytes) { m_uiBuffer += bytes; drainUiBuffer(); }
    void callSendSignalForTesting(int command, const QJsonObject& data) { onSendSignal(command, data); }
    int pendingEngineFrameCountForTesting() const { return m_engine.pendingCount(); }
    void recordUiActionsForTesting() { m_recordUiActions = true; }
    QList<QJsonObject> sentUiActionsForTesting() const { return m_sentUiActions; }

    void handleVoipControl(const QJsonObject& content);
    void shutdown();
    void sendGroupEndFallback(const QJsonObject& params);
    int connectedSeconds() const;
    void rememberPendingGroupEnd();
    void clearPendingGroupEnd();
    void recoverPendingGroupEnd();
    void refreshAvailability();



signals:
    void availabilityChanged();
    void stateChanged();
    void incomingCall(const QString& peerName);
    void groupCallStarted(const QString& groupId, bool isVideo);
    void groupCallIncoming(const QString& conversationId, const QString& callId, const QString& callerId);
    void callFinished(const QString& peerId, bool outgoing, int durationSec, bool isVideo, bool isGroup);
    void videoFrameReceived(bool isKey, const QString& codec, const QByteArray& data, int src);
    void peerVideoChanged();
    void groupVideoChanged();
    void peerVideoResetRequested();
    void quickReplyFailed();

private:
    bool ensureEngine();
    void sendToEngine(const QJsonObject& frame);
    void onEngineFrame(const QJsonObject& frame);
    void onSendSignal(int command, const QJsonObject& data);
    void noteSentSignal(int command, const QJsonObject& data);
    void noteCallBegins(const QString& peer, const QJsonValue& callId, bool outgoing);
    void sendSignalRequest(int command, const QString& path, const QJsonObject& params, const QJsonValue& callId,
                           quint64 gen, bool mayEnableGroup);
    void sendUi(const QJsonObject& action);
    void onUiLine(const QByteArray& line);
    void onUiMessage(const QJsonObject& msg);
    void drainUiBuffer();
    void resetUi();
    void startVideoPipeline();
    void onPeerFrame(const Zalos::Core::Media::ZVideoFrame& frame, int src);
    void requestKeyFrame(const QString& why, int src);

    Network::ZaloSession* m_session{nullptr};
    std::function<QPair<QString, QString>(const QString&)> m_resolver;
    std::function<QVariantMap(const QString&)> m_groupInfoResolver;
    std::function<QVariantList()> m_quickMessagesSource;
    std::function<bool(const QString&, const QString&)> m_quickReplySender;
    QString m_unavailableReason;
    QJsonObject m_local;

    CallEngineProcess m_engine;
    QByteArray m_uiBuffer;
    qint64 m_uiSkipBytes{0};
    qint64 m_uiDiscardBytes{0};
    bool m_lastVideoKey{false};
    QString m_lastVideoCodec;
    int m_lastVideoSrc{0};
    QHash<int, QPointer<Media::ZVideoSink>> m_memberSinks;
    QHash<int, int> m_tileWidths;
    bool m_recordUiActions{false};
    QList<QJsonObject> m_sentUiActions;
    void sendTileWidths();
    QMap<int, qint64> m_groupVideoSeen;
    QTimer* m_groupVideoPrune{nullptr};
    static constexpr qint64 kGroupVideoStaleMs = 3000;
    void noteGroupVideo(int src);
    void clearGroupVideo();
    bool m_isVideoMode{false};
    bool m_isGroupMode{false};
    QString m_groupName;
    QString m_groupConvId;
    QString m_groupAvatar;
    QString m_lastCallPeer;
    bool m_lastCallVideo{false};
    QVariantList m_groupMemberAvatars;
    int m_groupMemberCount{0};
    QList<CallMemberView*> m_memberViews;
    QList<CallVideoSourceView*> m_groupVideoViews;
    GroupCallTileModel* m_groupTileModel{nullptr};
    CallDevices* m_devices{nullptr};
    CallCapture* m_capture{nullptr};
    CallCapture::Link captureLink();
    bool m_cameraOffAnnounced{false};
    bool deferUntilEngineRetired(std::function<void()> start);
    void syncStateViews();
    void syncGroupVideoViews();
    void syncGroupTiles();
    QVector<GroupCallTileItem> buildGroupTiles() const;
    CallNotice noticeOf(const char* codeKey, const char* paramsKey) const;
    QThread* m_videoThread{nullptr};
    PeerVideoDecoder* m_videoDecoder{nullptr};
    QPointer<Media::ZVideoSink> m_peerSink;
    QTimer* m_peerVideoIdle{nullptr};
    QTimer* m_idleShutdownTimer{nullptr};
    QTimer* m_hangupWatchdog{nullptr};
    bool m_peerVideoActive{false};
    qint64 m_lastKeyRequestMs{0};
    std::atomic<int> m_pendingVideoFrames{0};

    QJsonObject m_ui;
    QString m_activePeer;
    QJsonValue m_activeCallId;
    int m_activeCallType{0};
    bool m_activeOutgoing{false};
    bool m_activeConnected{false};
    bool m_endSignalSent{false};
    qint64 m_connectedAtMs{0};
    QJsonObject m_groupEndParams;
    bool m_bubbleEmitted{false};
};

}
