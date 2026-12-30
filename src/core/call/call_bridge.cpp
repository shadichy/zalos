#include "base/epoch_time.h"
#include "call_bridge.h"
#ifdef ZALOS_PLATFORM_ANDROID
#include "platform/android/android_bridge.h"
#endif

#include "h264_codec.h"
#include "peer_video.h"
#include "network/zalo_session.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSet>
#include <QFileInfo>
#include <QThread>
#include <QTimer>

#include "fs/file_utils.h"
#include "base/app_settings.h"

#include <algorithm>
#include <utility>

namespace Zalos::Core::Call {

namespace AppSettings = Zalos::Core::AppSettings;

namespace {

constexpr qint64 kMaxUiFrameBytes = 4 * 1024 * 1024;
constexpr qsizetype kQuickReplyChoiceLimit = 5;

}

bool CallBridge::openRecordingsFolder() const {
    const QString dir = CallWire::recordingFolder();
    QDir().mkpath(dir);
    return Fs::FileUtils::openLocalPath(dir);
}

CallBridge::CallBridge(Network::ZaloSession* session, QObject* parent)
    : QObject(parent), m_session(session), m_engine(this), m_groupTileModel(new GroupCallTileModel(this)) {
    connect(this, &CallBridge::stateChanged, this, &CallBridge::syncStateViews);
    connect(this, &CallBridge::groupVideoChanged, this, &CallBridge::syncGroupVideoViews);

    m_devices = new CallDevices(this);
    connect(m_devices, &CallDevices::engineAction, this, &CallBridge::sendUi);

    m_capture = new CallCapture(captureLink(), this);
    m_capture->setPreferredCamera(m_devices->selectedCameraId());
    connect(m_capture, &CallCapture::stateChanged, this, &CallBridge::syncGroupTiles);
    connect(m_devices, &CallDevices::cameraSelected, m_capture, &CallCapture::setPreferredCamera);

    m_idleShutdownTimer = new QTimer(this);
    m_idleShutdownTimer->setSingleShot(true);
    m_idleShutdownTimer->setInterval(1500);
    connect(m_idleShutdownTimer, &QTimer::timeout, this, [this] {
        if (phase().isEmpty() || phase() == QLatin1String("ended")) shutdown();
    });

    m_hangupWatchdog = new QTimer(this);
    m_hangupWatchdog->setSingleShot(true);
    m_hangupWatchdog->setInterval(1500);
    connect(m_hangupWatchdog, &QTimer::timeout, this, [this] {
        const QString p = phase();
        if (p.isEmpty() || p == QLatin1String("ended")) return;
        if (isGroup()) sendGroupEndFallback(m_groupEndParams);
        const QString savedName = peerName();
        const QString savedAvatar = peerAvatar();
        const bool savedGroup = isGroup();
        const QString savedPeer = m_activePeer;
        const bool savedOutgoing = m_activeOutgoing;
        const bool savedVideo = m_isVideoMode;
        const bool savedBubble = m_bubbleEmitted;
        const int savedSeconds = connectedSeconds();
        if (m_engine.isRunning() && m_engine.isEngineReady() && m_engine.isSendOpen()) {
            sendToEngine({{"type", "request"}, {"command", "endCall"}, {"data", QJsonObject()}});
            m_engine.flushSend();
        }
        shutdown();
        m_ui = QJsonObject{{"phase", "ended"}, {"name", savedName}, {"avatar", savedAvatar},
                           {"group", savedGroup}, {"statusCode", "ended"}};
        emit stateChanged();
        emit m_capture->stateChanged();
        if (!savedPeer.isEmpty() && !savedBubble) {
            m_bubbleEmitted = true;
            emit callFinished(savedGroup && !m_groupConvId.isEmpty() ? m_groupConvId : savedPeer, savedOutgoing, savedGroup ? savedSeconds : 0, savedVideo, savedGroup);
        }
    });
    refreshAvailability();
    QTimer::singleShot(4000, this, [this] { recoverPendingGroupEnd(); });
}

CallCapture::Link CallBridge::captureLink() {
    CallCapture::Link link;
    link.connected = [this] { return phase() == QLatin1String("connected"); };
    link.isVideo = [this] { return isVideo(); };
    link.isGroup = [this] { return isGroup(); };
    link.prepareVideo = [this] { startVideoPipeline(); };
    link.sendAction = [this](const QJsonObject& action) { sendUi(action); };
    link.unsentBytes = [this]() -> qint64 {
        return m_engine.uiBytesToWrite();
    };
    link.sendVideo = [this](const QJsonObject& head, const QByteArray& data) {
        m_engine.writeRawUi(QJsonDocument(head).toJson(QJsonDocument::Compact) + '\n', data);
    };
    return link;
}

CallBridge::~CallBridge() {
    m_engine.clearQueuedStart();
    shutdown();
    m_engine.drainRetiring();
}

bool CallBridge::videoSupported() { return OpenH264::instance().available(); }

void CallBridge::startVideoPipeline() {
    if (m_videoThread || !videoSupported()) return;
    m_videoThread = new QThread(this);
    m_videoThread->setObjectName(QStringLiteral("zalos-video"));
    m_videoDecoder = new PeerVideoDecoder;
    m_videoDecoder->setPendingCounter(&m_pendingVideoFrames);
    m_videoDecoder->moveToThread(m_videoThread);
    connect(this, &CallBridge::videoFrameReceived, m_videoDecoder, &PeerVideoDecoder::decode, Qt::QueuedConnection);
    connect(this, &CallBridge::peerVideoResetRequested, m_videoDecoder, &PeerVideoDecoder::reset, Qt::QueuedConnection);
    connect(m_videoDecoder, &PeerVideoDecoder::frameDecoded, this, &CallBridge::onPeerFrame, Qt::QueuedConnection);
    connect(m_videoDecoder, &PeerVideoDecoder::keyFrameNeeded, this, &CallBridge::requestKeyFrame, Qt::QueuedConnection);
    m_peerVideoIdle = new QTimer(this);
    m_peerVideoIdle->setSingleShot(true);
    m_peerVideoIdle->setInterval(2000);
    connect(m_peerVideoIdle, &QTimer::timeout, this, [this] {
        m_peerVideoActive = false;
        emit peerVideoChanged();
    });
    m_videoThread->start();
}

void CallBridge::setPeerVideoSink(Media::ZVideoSink* sink) { m_peerSink = sink; }

void CallBridge::setMemberVideoSink(int src, Media::ZVideoSink* sink) {
    if (src == 0) return;
    if (sink) m_memberSinks.insert(src, sink);
    else m_memberSinks.remove(src);
}

void CallBridge::reportTileWidth(int src, int width) {
    if (src <= 0 || width <= 0) return;
    if (m_tileWidths.value(src, 0) == width) return;
    m_tileWidths.insert(src, width);
    sendUi({{"action", "tile"}, {"src", src}, {"width", width}});
}

void CallBridge::sendTileWidths() {
    for (auto it = m_tileWidths.constBegin(); it != m_tileWidths.constEnd(); ++it)
        sendUi({{"action", "tile"}, {"src", it.key()}, {"width", it.value()}});
}

void CallBridge::syncStateViews() {
    const QJsonArray members = m_ui.value(QStringLiteral("members")).toArray();
    syncViews(m_memberViews, this, members.toVariantList());
    syncGroupTiles();
}

void CallBridge::syncGroupVideoViews() {
    QVariantList rows;
    for (auto it = m_groupVideoSeen.cbegin(); it != m_groupVideoSeen.cend(); ++it) {
        rows.append(QVariantMap{{QStringLiteral("src"), it.key()}});
    }
    syncViews(m_groupVideoViews, this, rows);
    syncGroupTiles();
}

void CallBridge::syncGroupTiles() {
    if (m_groupTileModel) m_groupTileModel->setTiles(buildGroupTiles());
}

void CallBridge::noteGroupVideo(int src) {
    const bool added = !m_groupVideoSeen.contains(src);
    m_groupVideoSeen.insert(src, QDateTime::currentMSecsSinceEpoch());
    if (!m_groupVideoPrune) {
        m_groupVideoPrune = new QTimer(this);
        m_groupVideoPrune->setInterval(1000);
        connect(m_groupVideoPrune, &QTimer::timeout, this, [this] {
            const qint64 now = QDateTime::currentMSecsSinceEpoch();
            bool changed = false;
            for (auto it = m_groupVideoSeen.begin(); it != m_groupVideoSeen.end();) {
                if (now - it.value() > kGroupVideoStaleMs) {
                    it = m_groupVideoSeen.erase(it);
                    changed = true;
                } else {
                    ++it;
                }
            }
            if (m_groupVideoSeen.isEmpty()) m_groupVideoPrune->stop();
            if (changed) emit groupVideoChanged();
        });
    }
    if (!m_groupVideoPrune->isActive()) m_groupVideoPrune->start();
    if (added) emit groupVideoChanged();
}

void CallBridge::clearGroupVideo() {
    if (m_groupVideoPrune) m_groupVideoPrune->stop();
    const bool had = !m_groupVideoSeen.isEmpty();
    m_groupVideoSeen.clear();
    m_tileWidths.clear();
    if (had) emit groupVideoChanged();
}

void CallBridge::onPeerFrame(const Media::ZVideoFrame& frame, int src) {
    if (phase().isEmpty() || phase() == "ended") return;
    if (src != 0) {
        if (!isGroup()) return;
        const auto it = m_memberSinks.constFind(src);
        if (it != m_memberSinks.constEnd() && it.value()) it.value()->setVideoFrame(frame);
        return;
    }
    if (m_peerSink) m_peerSink->setVideoFrame(frame);
    m_peerVideoIdle->start();
    if (!m_peerVideoActive) {
        m_peerVideoActive = true;
        emit peerVideoChanged();
    }
}

void CallBridge::requestKeyFrame(const QString& why, int src) {
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    if (now - m_lastKeyRequestMs < 1000) return;
    m_lastKeyRequestMs = now;
    QJsonObject action{{"action", "needkey"}, {"why", why}};
    if (src != 0) action["src"] = src;
    sendUi(action);
}

void CallBridge::refreshAvailability() {
    QString reason;
    const QString path = CallWire::findEngine();
    m_engine.setEnginePath(path);
    if (path.isEmpty() || CallWire::audioEngineFor(path).isEmpty()) reason = "engine_missing";
    if (reason != m_unavailableReason) {
        m_unavailableReason = reason;
        emit availabilityChanged();
    }
}

void CallBridge::setLocalUser(const QString& uid, const QString& name, const QString& avatar) {
    m_local = QJsonObject{{"id", uid}, {"name", name}, {"avatar", avatar}};
    if (m_engine.isEngineReady()) sendToEngine({{"type", "update"}, {"command", "updateLocal"}, {"data", QJsonObject{{"local", m_local}}}});
    syncGroupTiles();
}

void CallBridge::setProfileResolver(std::function<QPair<QString, QString>(const QString&)> resolver) {
    m_resolver = std::move(resolver);
}

void CallBridge::setQuickReplyPort(std::function<QVariantList()> quickMessages,
                                   std::function<bool(const QString& convId, const QString& text)> sendText) {
    m_quickMessagesSource = std::move(quickMessages);
    m_quickReplySender = std::move(sendText);
}

void CallBridge::setGroupInfoResolver(std::function<QVariantMap(const QString& convId)> resolver) {
    m_groupInfoResolver = std::move(resolver);
}

bool CallBridge::ensureEngine() {
    if (m_idleShutdownTimer) m_idleShutdownTimer->stop();
    if (m_engine.isRunning()) return true;
    if (m_engine.hasRetiring()) return false;
    refreshAvailability();
    if (!isAvailable()) return false;
    if (!m_engine.ensureKeyFile()) {
        if (m_unavailableReason != QLatin1String("key_missing")) {
            m_unavailableReason = QStringLiteral("key_missing");
            emit availabilityChanged();
        }
        return false;
    }

    m_uiBuffer.clear();
    m_uiSkipBytes = 0;
    m_uiDiscardBytes = 0;

    CallEngineProcess::Callbacks cbs;
    cbs.onEngineFrame = [this](const QJsonObject& f) { onEngineFrame(f); };
    cbs.onUiBytes = [this](const QByteArray& bytes) {
        m_uiBuffer += bytes;
        drainUiBuffer();
    };
    cbs.onUiAuthed = [this]() {
        m_devices->sendSelection();
        sendTileWidths();
    };
    cbs.onProcessFinished = [this]() {
        const bool wasInCall = !m_activePeer.isEmpty();
        const bool showing = !phase().isEmpty() && phase() != QLatin1String("ended");
        const QString peer = m_activePeer;
        const QJsonValue callId = m_activeCallId;
        const int callType = m_activeCallType;
        const bool outgoing = m_activeOutgoing;
        const bool wasVideo = m_isVideoMode;
        const bool connected = m_activeConnected;
        const bool isGroup = m_isGroupMode;
        const bool endSent = m_endSignalSent;
        const bool bubbleEmitted = m_bubbleEmitted;
        const QJsonObject groupEnd = m_groupEndParams;
        const int secondsBefore = connectedSeconds();
        shutdown();
        if (!peer.isEmpty() && !isGroup && !endSent && !callId.isUndefined() && !callId.isNull() && m_session) {
            const QString imei = m_session->imei();
            const QString path = connected ? QStringLiteral("/api/voicecall/endcall")
                                           : QStringLiteral("/api/voicecall/cancel");
            const QJsonObject params = connected
                ? QJsonObject{{"uidTo", peer}, {"callId", callId}, {"status", 3}, {"imei", imei}}
                : QJsonObject{{"callerId", peer}, {"callId", callId}, {"callType", callType}, {"status", 0}, {"imei", imei}};
            qWarning() << "CallBridge: call engine exited before sending" << path << "for peer" << peer;
            m_session->apiGet("voice_call", path, params, [path](bool ok, const QJsonValue&, const QString& err, int code) {
                if (!ok) qWarning() << "CallBridge fallback" << path << "failed:" << code << err;
            });
        }
        if (isGroup && !endSent) sendGroupEndFallback(groupEnd);
        if (wasInCall || showing) {
            m_ui = QJsonObject{{"phase", "ended"}, {"name", peerName()}, {"avatar", peerAvatar()}, {"group", isGroup},
                               {"statusCode", "disconnected"}};
            emit stateChanged();
        }
        if (!peer.isEmpty() && !bubbleEmitted) {
            m_bubbleEmitted = true;
            emit callFinished(isGroup && !m_groupConvId.isEmpty() ? m_groupConvId : peer, outgoing, isGroup ? secondsBefore : 0, wasVideo, isGroup);
        }
    };
    cbs.onStartFailed = [this]() {
        shutdown();
        m_ui = QJsonObject{{"phase", "ended"}, {"name", peerName()}, {"avatar", peerAvatar()}, {"statusCode", "disconnected"}};
        emit stateChanged();
    };
    if (!m_engine.start(cbs)) {
        shutdown();
        return false;
    }
    return true;
}

bool CallBridge::deferUntilEngineRetired(std::function<void()> start) {
    return m_engine.deferUntilRetired(std::move(start));
}

int CallBridge::connectedSeconds() const {
    if (m_connectedAtMs <= 0) return 0;
    return int((QDateTime::currentMSecsSinceEpoch() - m_connectedAtMs) / 1000);
}

void CallBridge::rememberPendingGroupEnd() {
    if (m_groupEndParams.isEmpty() || !m_isGroupMode) return;
    AppSettings::setValue(QStringLiteral("call/pendingGroupEnd"),
                          QString::fromUtf8(QJsonDocument(m_groupEndParams).toJson(QJsonDocument::Compact)));
}

void CallBridge::clearPendingGroupEnd() {
    if (!AppSettings::value(QStringLiteral("call/pendingGroupEnd")).toString().isEmpty())
    AppSettings::removeKey(QStringLiteral("call/pendingGroupEnd"));
}

void CallBridge::recoverPendingGroupEnd() {
    const QString raw = AppSettings::value(QStringLiteral("call/pendingGroupEnd")).toString();
    if (raw.isEmpty() || !m_session) return;
    const QJsonObject params = QJsonDocument::fromJson(raw.toUtf8()).object();
    m_session->apiGet("voice_call", QStringLiteral("/api/voicecall/group/endcall"), params,
        [](bool ok, const QJsonValue&, const QString& err, int code) {
            if (ok) AppSettings::removeKey(QStringLiteral("call/pendingGroupEnd"));
        });
}

void CallBridge::sendGroupEndFallback(const QJsonObject& params) {
    if (!m_session || params.isEmpty() || m_endSignalSent) return;
    m_endSignalSent = true;
    m_session->apiGet("voice_call", QStringLiteral("/api/voicecall/group/endcall"), params,
        [](bool ok, const QJsonValue&, const QString& err, int code) {
            if (!ok) qWarning() << "CallBridge group end fallback failed:" << code << err;
        });
    clearPendingGroupEnd();
}

void CallBridge::shutdown() {
    m_groupEndParams = QJsonObject();
    if (m_idleShutdownTimer) m_idleShutdownTimer->stop();
    if (m_hangupWatchdog) m_hangupWatchdog->stop();
    if (m_peerVideoIdle) m_peerVideoIdle->stop();
    m_devices->cancelPendingVolume();
    m_engine.stop();
    m_uiBuffer.clear();
    m_uiBuffer.squeeze();
    m_activePeer.clear();
    m_activeCallId = QJsonValue();
    m_activeCallType = 0;
    m_activeConnected = false;
    m_endSignalSent = false;
    m_bubbleEmitted = false;
    m_connectedAtMs = 0;
    m_isVideoMode = false;
    m_isGroupMode = false;
    clearGroupVideo();
    m_capture->stop();
    m_cameraOffAnnounced = false;
    m_uiSkipBytes = 0;
    m_uiDiscardBytes = 0;
    if (m_peerSink) m_peerSink->setVideoFrame(Media::ZVideoFrame());
    for (auto it = m_memberSinks.begin(); it != m_memberSinks.end();) {
        if (it.value()) {
            it.value()->setVideoFrame(Media::ZVideoFrame());
            ++it;
        } else {
            it = m_memberSinks.erase(it);
        }
    }
    m_pendingVideoFrames.store(0, std::memory_order_relaxed);
    if (m_peerVideoActive) {
        m_peerVideoActive = false;
        emit peerVideoChanged();
    }
    if (m_videoThread) {
        m_videoThread->quit();
        m_videoThread->wait();
        delete m_videoDecoder;
        m_videoDecoder = nullptr;
        delete m_videoThread;
        m_videoThread = nullptr;
    }
    if (m_peerVideoIdle) {
        delete m_peerVideoIdle;
        m_peerVideoIdle = nullptr;
    }
    emit peerVideoResetRequested();
}

void CallBridge::sendToEngine(const QJsonObject& frame) {
    m_engine.sendToEngine(frame);
}

void CallBridge::onEngineFrame(const QJsonObject& frame) {
    const QString type = frame.value("type").toString();
    const QString command = frame.value("command").toVariant().toString();
    const QJsonObject data = frame.value("data").toObject();

    if (type == "update") {
        if (command == "native-ready") {
            m_engine.setEngineReady(true);
            m_engine.prependPending(QJsonObject{{"type", "update"}, {"command", "init"},
                                                {"data", QJsonObject{{"local", m_local}}}});
            m_engine.flushPending();
        } else if (command == "callState" && data.value("state").toString() == "free") {
            m_activePeer.clear();
            clearGroupVideo();
            const QString p = phase();
            if (!p.isEmpty() && p != QLatin1String("ended")) {
                if (m_hangupWatchdog) m_hangupWatchdog->stop();
                m_ui = QJsonObject{{"phase", "ended"}, {"name", peerName()}, {"avatar", peerAvatar()},
                                   {"group", isGroup()}, {"statusCode", "ended"}};
                m_isVideoMode = false;
                m_capture->stop();
                emit stateChanged();
                emit m_capture->stateChanged();
                if (m_engine.isRunning() && m_idleShutdownTimer) m_idleShutdownTimer->start();
            }
        } else if (command == "bubble") {
            if (m_bubbleEmitted) return;
            m_bubbleEmitted = true;
            clearPendingGroupEnd();
            const QString peer = data.value("partnerId").toVariant().toString();
            const bool group = data.value("group").toBool();
            const QString activeOrLast = !m_activePeer.isEmpty() ? m_activePeer : m_lastCallPeer;
            const QString target = (group && !activeOrLast.isEmpty()) || peer.isEmpty() ? activeOrLast : peer;
            const bool wasVideo = m_isVideoMode || m_lastCallVideo;
            emit callFinished(group && !m_groupConvId.isEmpty() ? m_groupConvId : target, data.value("role").toBool(), data.value("duration").toInt(), wasVideo, group);
        }
        return;
    }
    if (type == "sendSignal") {
        onSendSignal(frame.value("command").toInt(), data);
        return;
    }
    if (type == "request") {
        if (command == "getAliasName") {
            const QString uid = data.value("noisedId").toVariant().toString();
            const auto profile = m_resolver ? m_resolver(uid) : QPair<QString, QString>();
            QJsonObject reply{{"noisedId", uid}, {"aliasName", profile.first}, {"avatar", profile.second}};
            if (data.contains("requestId")) reply["requestId"] = data.value("requestId");
            sendToEngine({{"type", "response"}, {"command", "getAliasName"}, {"data", reply}});
        } else if (command == "killMe") {
            shutdown();
        }
    }
}

void CallBridge::onSendSignal(int command, const QJsonObject& d) {
    if (!m_session) return;
    const std::optional<CallWire::SignalRequest> request = CallWire::signalRequest(command, d, m_session->imei());
    if (!request) return;
    noteSentSignal(command, d);
    sendSignalRequest(command, request->path, request->params, d.value("callId"), m_engine.gen(), command == 12433);
}

void CallBridge::noteSentSignal(int command, const QJsonObject& d) {
    switch (command) {
    case 401:
        noteCallBegins(d.value("calleeId").toVariant().toString(), d.value("callId"), true);
        m_activeCallType = d.value("type").toInt() == 3 ? 1 : 0;
        break;
    case 407:
        noteCallBegins(d.value("callerId").toVariant().toString(), d.value("callId"), false);
        break;
    case 416:
        m_activeCallId = d.value("callId");
        break;
    case 402:
        m_activeCallId = d.value("callId");
        if (d.value("status").toInt() != 0) m_endSignalSent = true;
        break;
    case 405:
    case 409:
        m_endSignalSent = true;
        break;
    case 12437:
    case 12438:
        m_endSignalSent = true;
        clearPendingGroupEnd();
        break;
    case 12446:
        clearPendingGroupEnd();
        break;
    case 12439:
    case 12445:
        if (const QJsonObject keep = CallWire::groupEndParams(d); !keep.isEmpty()) {
            m_groupEndParams = keep;
            rememberPendingGroupEnd();
        }
        break;
    default:
        break;
    }
}

void CallBridge::noteCallBegins(const QString& peer, const QJsonValue& callId, bool outgoing) {
    m_activePeer = peer;
    m_activeCallId = callId;
    m_activeOutgoing = outgoing;
    m_endSignalSent = false;
    m_bubbleEmitted = false;
    m_connectedAtMs = 0;
}

void CallBridge::sendSignalRequest(int command, const QString& path, const QJsonObject& params, const QJsonValue& callId,
                                   quint64 gen, bool mayEnableGroup) {
    if (!m_session) return;
    const QPointer<CallBridge> self(this);
    m_session->apiGet("voice_call", path, params,
        [this, self, gen, command, callId, path, params, mayEnableGroup](bool ok, const QJsonValue& data,
                                                                          const QString& error, int code) {
            if (!ok && (command == 405 || command == 406 || command == 409 || command == 12437 || command == 12438)) {
                qWarning() << "CallBridge signal" << command << path << "failed:" << code << error;
            }
            if (!self || gen != m_engine.gen()) return;
            if (ok && mayEnableGroup && m_session) {
                QJsonObject answer = data.toObject();
                if (answer.isEmpty() && data.isString()) answer = QJsonDocument::fromJson(data.toString().toUtf8()).object();
                if (answer.value("status").toVariant().toInt() != 0) {
                    qInfo() << "CallBridge: group call refused for this session; enabling group calls and retrying";
                    m_session->enableGroupCalls([this, self, gen, command, path, params, callId](bool enabled) {
                        if (!self || gen != m_engine.gen()) return;
                        qInfo() << "CallBridge: group call enable" << (enabled ? "done" : "failed");
                        sendSignalRequest(command, path, params, callId, gen, false);
                    });
                    return;
                }
            }
            if (ok) {
                QJsonObject reply = data.isObject() ? data.toObject() : QJsonObject();
                if (!reply.contains(QLatin1String("callId")) && !callId.isUndefined() && !callId.isNull()) {
                    reply.insert(QLatin1String("callId"), callId);
                }
                sendToEngine({{"type", "recvSignal"}, {"command", command}, {"data", reply}});
            } else if (command == 401 || command == 12433 || command == 411 || command == 413 || command == 12056
                       || command == 12043) {
                sendToEngine({{"type", "recvSignal"}, {"command", command},
                              {"data", QJsonObject{{"status", code != 0 ? code : -1}, {"msg", error}, {"callId", callId},
                                                   {"failed", true}}}});
            }
        });
}

void CallBridge::startVoiceCall(const QString& peerId, const QString& peerName, const QString& peerAvatar) {
    if (!m_activePeer.isEmpty()) return;
    if (deferUntilEngineRetired([this, peerId, peerName, peerAvatar]() { startVoiceCall(peerId, peerName, peerAvatar); })) return;
    if (!ensureEngine()) return;
    m_activePeer = peerId;
    m_activeCallId = QJsonValue();
    m_activeCallType = 0;
    m_activeOutgoing = true;
    m_activeConnected = false;
    m_endSignalSent = false;
    m_bubbleEmitted = false;
    m_connectedAtMs = 0;
    m_isVideoMode = false;
    m_isGroupMode = false;
    m_groupName.clear();
    m_groupConvId.clear();
    m_groupAvatar.clear();
    m_lastCallPeer = peerId;
    m_lastCallVideo = false;
    m_groupMemberAvatars.clear();
    m_groupMemberCount = 0;
    m_ui = QJsonObject{{"phase", "outgoing"}, {"name", peerName}, {"avatar", peerAvatar}, {"video", false}};
    emit stateChanged();
    sendToEngine({{"type", "request"}, {"command", "makeCall"},
                  {"data", QJsonObject{{"partner", QJsonArray{QJsonObject{{"id", peerId}, {"name", peerName},
                                                                         {"avatar", peerAvatar}}}},
                                       {"type", 1}}}});
}

void CallBridge::startVideoCall(const QString& peerId, const QString& peerName, const QString& peerAvatar) {
    if (!m_activePeer.isEmpty()) return;
    if (deferUntilEngineRetired([this, peerId, peerName, peerAvatar]() { startVideoCall(peerId, peerName, peerAvatar); })) return;
    if (!ensureEngine()) return;
    startVideoPipeline();
    m_activePeer = peerId;
    m_activeCallId = QJsonValue();
    m_activeCallType = 1;
    m_activeOutgoing = true;
    m_activeConnected = false;
    m_endSignalSent = false;
    m_bubbleEmitted = false;
    m_connectedAtMs = 0;
    m_isVideoMode = true;
    m_isGroupMode = false;
    m_groupName.clear();
    m_groupConvId.clear();
    m_groupAvatar.clear();
    m_lastCallPeer = peerId;
    m_lastCallVideo = true;
    m_groupMemberAvatars.clear();
    m_groupMemberCount = 0;
    m_capture->prepareCall(m_capture->cameraAvailable());
    m_ui = QJsonObject{{"phase", "outgoing"}, {"name", peerName}, {"avatar", peerAvatar}, {"video", true}};
    emit stateChanged();
    emit m_capture->stateChanged();
    sendToEngine({{"type", "request"}, {"command", "makeCall"},
                  {"data", QJsonObject{{"partner", QJsonArray{QJsonObject{{"id", peerId}, {"name", peerName},
                                                                         {"avatar", peerAvatar}}}},
                                       {"type", 3}}}});
}

void CallBridge::joinGroupCall(const QString& callId, const QString& groupId, const QString& hostId, const QString& name,
                               const QString& avatar, bool isVideo) {
    if (deferUntilEngineRetired([this, callId, groupId, hostId, name, avatar, isVideo]() {
            joinGroupCall(callId, groupId, hostId, name, avatar, isVideo);
        })) {
        return;
    }
    if (!ensureEngine()) return;
    if (m_activePeer.isEmpty()) {
        if (isVideo) startVideoPipeline();
        m_activePeer = groupId;
        m_groupConvId = groupId;
        m_activeCallId = callId;
        m_activeCallType = 0;
        m_activeOutgoing = false;
        m_activeConnected = false;
        m_endSignalSent = false;
        m_bubbleEmitted = false;
        m_isVideoMode = isVideo;
        m_isGroupMode = true;
        m_capture->prepareCall(false);
        m_ui = QJsonObject{
            {"phase", "outgoing"},
            {"name", name.isEmpty() ? QStringLiteral("Cuộc gọi nhóm") : name},
            {"avatar", avatar},
            {"video", isVideo},
            {"group", true}
        };
        emit stateChanged();
        emit m_capture->stateChanged();
    }
    sendToEngine({
        {"type", "request"},
        {"command", "joinGroup"},
        {"data", QJsonObject{
            {"callId", callId},
            {"groupId", groupId},
            {"hostCall", hostId},
            {"groupName", name},
            {"groupAvatar", avatar},
            {"video", isVideo}
        }}
    });
}

void CallBridge::setHold(bool on) { sendUi({{"action", "hold"}, {"on", on}}); }

void CallBridge::requestVideoUpgrade() { sendUi({{"action", "upgradeRequest"}}); }

void CallBridge::respondVideoUpgrade(bool accept) { sendUi({{"action", "upgradeResponse"}, {"accept", accept}}); }

void CallBridge::startGroupCall(const QString& groupId, const QString& groupName, const QString& groupAvatar,
                               const QVariantList& members, bool isVideo,
                               const QVariantList& groupMemberAvatars, int groupMemberCount) {
    if (!m_activePeer.isEmpty()) return;
    if (deferUntilEngineRetired([this, groupId, groupName, groupAvatar, members, isVideo,
                                 groupMemberAvatars, groupMemberCount]() {
            startGroupCall(groupId, groupName, groupAvatar, members, isVideo,
                           groupMemberAvatars, groupMemberCount);
        })) {
        return;
    }
    if (!ensureEngine()) return;
    m_groupName = groupName;
    m_groupAvatar = groupAvatar;
    m_groupConvId = groupId;
    if (isVideo) startVideoPipeline();
    m_activePeer = groupId;
    m_activeCallId = QJsonValue();
    m_activeCallType = 0;
    m_activeOutgoing = true;
    m_activeConnected = false;
    m_endSignalSent = false;
    m_bubbleEmitted = false;
    m_connectedAtMs = 0;
    m_isVideoMode = isVideo;
    m_isGroupMode = true;
    m_lastCallPeer = groupId;
    m_lastCallVideo = isVideo;
    m_groupMemberAvatars.clear();
    if (!groupMemberAvatars.isEmpty()) {
        m_groupMemberAvatars = groupMemberAvatars;
    } else {
        for (const QVariant& item : members) {
            if (m_groupMemberAvatars.size() >= 4) break;
            const QVariantMap m = item.toMap();
            if (m.value("isMe").toBool()) continue;
            m_groupMemberAvatars.append(QVariantMap{
                {QStringLiteral("name"), m.value("name").toString()},
                {QStringLiteral("avatar"), m.value("avatar").toString()}
            });
        }
    }
    m_groupMemberCount = groupMemberCount > 0
        ? groupMemberCount
        : qMax(static_cast<int>(members.size()), static_cast<int>(m_groupMemberAvatars.size()));
    m_capture->prepareCall(isVideo && m_capture->cameraAvailable());

    QJsonArray partners;
    for (const QVariant& item : members) {
        const QVariantMap m = item.toMap();
        const QString uid = m.value("id").toString();
        if (uid.isEmpty() || m.value("isMe").toBool()) continue;
        partners.append(QJsonObject{
            {"id", uid},
            {"name", m.value("name").toString()},
            {"avatar", m.value("avatar").toString()}
        });
    }

    m_ui = QJsonObject{
        {"phase", "outgoing"},
        {"name", groupName.isEmpty() ? QStringLiteral("Cuộc gọi nhóm") : groupName},
        {"avatar", groupAvatar},
        {"video", isVideo},
        {"group", true}
    };
    emit stateChanged();
    if (isVideo) emit m_capture->stateChanged();
    emit groupCallStarted(groupId, isVideo);

    sendToEngine({
        {"type", "request"},
        {"command", "makeCall"},
        {"data", QJsonObject{
            {"type", isVideo ? 6 : 5},
            {"partner", partners},
            {"groupInfo", QJsonObject{
                {"id", groupId},
                {"name", groupName},
                {"avatar", groupAvatar},
                {"maxUsers", 8}
            }}
        }}
    });
}

void CallBridge::handleVoipControl(const QJsonObject& rawContent) {
    QJsonObject content = rawContent;
    if (content.value("data").isString()) {
        content["data"] = QJsonDocument::fromJson(content.value("data").toString().toUtf8()).object();
    }
    const QString act = content.value("act").toString();
    qint64 ts = content.value("data").toObject().value("ts").toVariant().toLongLong();
    ts = Zalos::Core::epochMs(ts);

    const bool incoming = act == "request" || act == "group_request";
    if (incoming && ts > 0 && QDateTime::currentMSecsSinceEpoch() - ts > 60000) return;
    if (CallWire::placedByOwnAccount(act, content.value("data").toObject(), m_local.value("id").toString())) return;
    if (incoming) {
        content["inCallStatus"] = m_activePeer.isEmpty() ? QJsonValue(QJsonValue::Null) : QJsonValue("zalo");
    }
    if (act == QLatin1String("group_request")) {
        const QJsonObject groupData = content.value("data").toObject();
        const QString groupId = groupData.value(QLatin1String("groupId")).toVariant().toString();
        const QString callId = groupData.value(QLatin1String("id")).toVariant().toString();
        const QString callerId = groupData.value(QLatin1String("fromId")).toVariant().toString();
        m_groupConvId = groupData.value(QLatin1String("groupNoiseId")).toVariant().toString();
        const QVariantMap local = (m_groupInfoResolver && !m_groupConvId.isEmpty())
            ? m_groupInfoResolver(m_groupConvId) : QVariantMap();
        m_groupName = local.value(QStringLiteral("name")).toString();
        m_groupAvatar.clear();
        m_groupMemberAvatars = local.value(QStringLiteral("memberAvatars")).toList();
        m_groupMemberCount = local.value(QStringLiteral("memberCount")).toInt();
        emit groupCallIncoming(m_groupConvId.isEmpty() ? groupId : m_groupConvId, callId, callerId);
        if (!groupId.isEmpty() && groupId != QLatin1String("0")) {
            m_activePeer = groupId;
            m_isGroupMode = true;
        }
    }
    if (!m_engine.isRunning() && !incoming) return;
    if (!ensureEngine()) return;
    sendToEngine({{"type", "control"}, {"data", content}});
}

void CallBridge::drainUiBuffer() {
    qsizetype pos = 0;
    const auto compact = [this, &pos]() {
        if (pos > 0) {
            m_uiBuffer.remove(0, pos);
            pos = 0;
        }
    };
    for (;;) {
        const qsizetype available = m_uiBuffer.size() - pos;
        if (m_uiDiscardBytes > 0) {
            const qint64 n = qMin<qint64>(m_uiDiscardBytes, available);
            pos += n;
            m_uiDiscardBytes -= n;
            if (m_uiDiscardBytes > 0) break;
            continue;
        }
        if (m_uiSkipBytes > 0) {
            if (available < m_uiSkipBytes) break;
            QByteArray payload;
            if (pos == 0 && available == m_uiSkipBytes) {
                payload = std::move(m_uiBuffer);
                m_uiBuffer.clear();
            } else {
                payload = m_uiBuffer.mid(pos, m_uiSkipBytes);
                pos += m_uiSkipBytes;
            }
            m_uiSkipBytes = 0;
            const bool groupFrame = m_lastVideoSrc != 0 && isGroup();
            if (groupFrame) noteGroupVideo(m_lastVideoSrc);
            if (m_lastVideoSrc == 0 || groupFrame) {
                if (!m_lastVideoKey && m_pendingVideoFrames.load(std::memory_order_relaxed) >= (groupFrame ? 12 : 4)) {
                    continue;
                }
                compact();
                startVideoPipeline();
                if (m_videoDecoder) m_pendingVideoFrames.fetch_add(1, std::memory_order_relaxed);
                emit videoFrameReceived(m_lastVideoKey, m_lastVideoCodec, payload, m_lastVideoSrc);
            }
        }
        const qsizetype nl = m_uiBuffer.indexOf('\n', pos);
        if (nl < 0) break;
        const QByteArray line = m_uiBuffer.mid(pos, nl - pos);
        pos = nl + 1;
        if (line.trimmed().isEmpty()) continue;
        const QJsonObject head = QJsonDocument::fromJson(line).object();
        if (head.contains("bin")) {
            const qint64 bin = head.value("bin").toVariant().toLongLong();
            if (bin <= 0 || bin > kMaxUiFrameBytes) {
                m_uiDiscardBytes = qMax<qint64>(bin, 0);
                continue;
            }
            m_uiSkipBytes = bin;
            m_lastVideoKey = head.value("key").toBool();
            m_lastVideoCodec = head.value("codec").toString();
            m_lastVideoSrc = head.value("src").toInt();
            continue;
        }
        compact();
        onUiMessage(head);
    }
    compact();
}

void CallBridge::sendUi(const QJsonObject& action) {
    if (m_recordUiActions) m_sentUiActions.push_back(action);
    m_engine.sendUi(action);
}

void CallBridge::onUiLine(const QByteArray& line) {
    onUiMessage(QJsonDocument::fromJson(line).object());
}

void CallBridge::onUiMessage(const QJsonObject& msg) {
    const QString type = msg.value("type").toString();
    if (type == "state") {
        const QString previous = phase();
        const QString knownAvatar = m_ui.value("avatar").toString();
        const QString knownName = m_ui.value("name").toString();
        m_ui = msg;
        if (m_ui.value("avatar").toString().isEmpty() && !knownAvatar.isEmpty()) m_ui["avatar"] = knownAvatar;
        if (m_ui.value("name").toString().isEmpty() && !knownName.isEmpty()) m_ui["name"] = knownName;
        if (phase() == QLatin1String("connected")) m_activeConnected = true;
        if (phase() != previous && phase() == QLatin1String("connected")) {
            m_connectedAtMs = QDateTime::currentMSecsSinceEpoch();
            sendTileWidths();
        }
        const bool connected = phase() == QLatin1String("connected");
        m_capture->setCallConnected(connected, connected && previous != QLatin1String("connected"));
        if (msg.contains("video")) {
            m_isVideoMode = msg.value("video").toBool();
            if (m_isVideoMode && !m_cameraOffAnnounced && msg.value("phase").toString() != QLatin1String("incoming")) {
                m_cameraOffAnnounced = true;
                m_capture->setCamera(m_capture->cameraOn());
            }
        }
        m_capture->applyEngineState(msg);
        if (msg.value("group").toBool()) m_isGroupMode = true;
        if (msg.value("phase").toString() == "incoming" && previous != "incoming") {
            if (!msg.value("group").toBool()) {
                m_groupName.clear();
                m_groupAvatar.clear();
            }
            emit incomingCall(msg.value("name").toString());
        }
        m_devices->applyEngineState(msg);
        emit stateChanged();
    } else if (type == "micLevel") {
        m_devices->applyMicLevel(msg.value("level").toInt(60));
    } else if (type == "speaking") {
        m_groupTileModel->noteSpeaking(msg.value("src").toInt(), msg.value("on").toBool());
    } else if (type == "keyframe") {
        m_capture->requestKeyFrame();
    } else if (type == "close") {
        if (m_hangupWatchdog) m_hangupWatchdog->stop();
        m_activePeer.clear();
        m_ui = QJsonObject{{"phase", "ended"}, {"name", peerName()}, {"avatar", peerAvatar()}, {"group", isGroup()},
                           {"text", msg.value("text")}, {"statusCode", msg.value("statusCode")},
                           {"statusParams", msg.value("statusParams")}};
        m_isVideoMode = false;
        m_capture->stop();
        m_devices->resetMic();
        emit stateChanged();
        emit m_capture->stateChanged();
        if (m_engine.isRunning() && m_idleShutdownTimer) m_idleShutdownTimer->start();
    }
}

void CallBridge::resetUi() {
    if (m_hangupWatchdog) m_hangupWatchdog->stop();
    emit peerVideoResetRequested();
    if (m_peerSink) m_peerSink->setVideoFrame(Media::ZVideoFrame());
    for (auto it = m_memberSinks.begin(); it != m_memberSinks.end();) {
        if (it.value()) {
            it.value()->setVideoFrame(Media::ZVideoFrame());
            ++it;
        } else {
            it = m_memberSinks.erase(it);
        }
    }
    m_pendingVideoFrames.store(0, std::memory_order_relaxed);
    if (m_peerVideoIdle) m_peerVideoIdle->stop();
    if (m_peerVideoActive) {
        m_peerVideoActive = false;
        emit peerVideoChanged();
    }
    m_ui = {};
    m_activePeer.clear();
    m_activeCallId = QJsonValue();
    m_activeCallType = 0;
    m_activeConnected = false;
    m_endSignalSent = false;
    m_bubbleEmitted = false;
    m_connectedAtMs = 0;
    m_cameraOffAnnounced = false;
    m_isVideoMode = false;
    m_lastCallPeer.clear();
    m_lastCallVideo = false;
    m_groupMemberAvatars.clear();
    m_groupMemberCount = 0;
    m_capture->stop();
    m_uiDiscardBytes += m_uiSkipBytes;
    m_uiSkipBytes = 0;
    m_devices->resetMic();
    emit stateChanged();
    emit m_capture->stateChanged();
}

void CallBridge::accept(bool camStartOff) {
    const bool cam = !camStartOff && m_isVideoMode && m_capture->cameraAvailable();
    if (m_isVideoMode) startVideoPipeline();
    m_capture->planCamera(cam);
    m_cameraOffAnnounced = false;
    sendUi({{"action", "accept"}, {"camStartOff", camStartOff || !cam}});
    emit m_capture->stateChanged();
}
void CallBridge::reject() { sendUi({{"action", "reject"}}); }

QVariantList CallBridge::quickReplyChoices() const {
    QVariantList choices;
    if (!m_quickMessagesSource) return choices;
    for (const QVariant& item : m_quickMessagesSource()) {
        if (choices.size() >= kQuickReplyChoiceLimit) break;
        choices.append(item);
    }
    return choices;
}

void CallBridge::rejectWithQuickReply(qint64 quickMessageId) {
    if (phase() != QLatin1String("incoming") || isGroup()) return;
    const QString convId = peerUid();
    QString text;
    if (m_quickMessagesSource) {
        for (const QVariant& item : m_quickMessagesSource()) {
            const QVariantMap entry = item.toMap();
            if (entry.value(QStringLiteral("id")).toLongLong() != quickMessageId) continue;
            text = entry.value(QStringLiteral("text")).toString();
            break;
        }
    }
    if (convId.isEmpty() || text.isEmpty() || !m_quickReplySender) {
        emit quickReplyFailed();
        return;
    }
    if (!m_quickReplySender(convId, text)) return;
    reject();
}

void CallBridge::hangup() {
    if (phase() == QLatin1String("ended")) {
        if (m_hangupWatchdog) m_hangupWatchdog->stop();
        resetUi();
        return;
    }
    if (m_engine.isUiOpen()) {
        sendUi({{"action", "hangup"}});
        if (m_hangupWatchdog) m_hangupWatchdog->start();
        return;
    }
    if (m_engine.isRunning() && m_engine.isEngineReady() && m_engine.isSendOpen()) {
        sendToEngine({{"type", "request"}, {"command", "endCall"}, {"data", QJsonObject()}});
        m_engine.flushSend();
        m_ui = QJsonObject{{"phase", "ended"}, {"name", peerName()}, {"avatar", peerAvatar()}, {"group", isGroup()},
                           {"statusCode", "ended"}};
        emit stateChanged();
        if (m_idleShutdownTimer) m_idleShutdownTimer->start();
        return;
    }
    if (m_engine.isRunning()) shutdown();
    resetUi();
}

void CallBridge::setRecording(bool on) {
    if (phase().isEmpty() || phase() == QLatin1String("ended")) return;
    m_ui.insert(QStringLiteral("recording"), on);
    emit stateChanged();
    sendUi({{"action", "record"}, {"on", on}});
}

void CallBridge::setMuted(bool muted) {
    sendUi({{"action", "mute"}, {"on", muted}});
    m_ui["muted"] = muted;
    emit stateChanged();
}

void CallBridge::setSpeakerOff(bool off) {
    sendUi({{"action", "speaker"}, {"on", off}});
    m_ui["speakerOff"] = off;
    emit stateChanged();
}

#ifdef ZALOS_PLATFORM_ANDROID
void CallBridge::setSpeakerphoneOn(bool on) {
    Platform::Android::setSpeakerphoneOn(on);
    emit stateChanged();
}

bool CallBridge::speakerphoneOn() const {
    return Platform::Android::speakerphoneOn();
}
#endif

QVariantList CallBridge::peerMemberAvatars() const {
    if (!isGroup()) return {};
    if (!m_groupConvId.isEmpty() && m_groupInfoResolver) {
        const QVariantList local = m_groupInfoResolver(m_groupConvId).value(QStringLiteral("memberAvatars")).toList();
        if (!local.isEmpty()) return local;
    }
    return m_groupMemberAvatars;
}

QString CallBridge::ringKind() const {
    const QString now = phase();
    if (now == QLatin1String("incoming")) return QStringLiteral("ringtone");
    if (now != QLatin1String("outgoing")) return {};
    static const QSet<QString> kFailures{QStringLiteral("groupCallFailed"), QStringLiteral("groupCallFailedReason"),
                                         QStringLiteral("groupJoinRejected"), QStringLiteral("callFailed"),
                                         QStringLiteral("serverUnreachable")};
    return kFailures.contains(m_ui.value(QLatin1String("statusCode")).toString()) ? QString() : QStringLiteral("ringback");
}

CallNotice CallBridge::noticeOf(const char* codeKey, const char* paramsKey) const {
    const QJsonObject params = m_ui.value(QLatin1String(paramsKey)).toObject();
    const QJsonArray names = params.value(QLatin1String("names")).toArray();
    CallNotice notice;
    notice.code = m_ui.value(QLatin1String(codeKey)).toString();
    notice.inviter = params.value(QLatin1String("inviter")).toString();
    notice.count = params.value(QLatin1String("count")).toDouble();
    notice.duration = params.value(QLatin1String("duration")).toDouble();
    notice.names.reserve(names.size());
    for (const QJsonValue& name : names) notice.names.append(name.toString());
    return notice;
}

int CallBridge::peerMemberCount() const {
    if (!isGroup()) return 0;
    if (!m_groupConvId.isEmpty() && m_groupInfoResolver) {
        const int local = m_groupInfoResolver(m_groupConvId).value(QStringLiteral("memberCount")).toInt();
        if (local > 0) return local;
    }
    return m_groupMemberCount;
}

QVector<GroupCallTileItem> CallBridge::buildGroupTiles() const {
    if (!isGroup() || phase().isEmpty() || phase() == QLatin1String("ended") || phase() == QLatin1String("incoming")) {
        return {};
    }
    QSet<int> live;
    for (const CallVideoSourceView* video : m_groupVideoViews) live.insert(video->src());
    QSet<int> seen;
    QSet<QString> usedIds;
    QVector<GroupCallTileItem> items;
    items.reserve(1 + m_memberViews.size() + m_groupVideoViews.size());

    auto uniqueKey = [&usedIds](int sid, const QString& name, int seq) -> QString {
        if (sid != 0) {
            const QString k = QStringLiteral("s:") + QString::number(sid);
            if (!usedIds.contains(k)) {
                usedIds.insert(k);
                return k;
            }
        }
        const QString base = QStringLiteral("z:") + name;
        const QString k = !usedIds.contains(base) ? base : base + QLatin1Char('#') + QString::number(seq);
        usedIds.insert(k);
        return k;
    };

    int seq = 0;
    {
        GroupCallTileItem self;
        self.id = QStringLiteral("self");
        usedIds.insert(self.id);
        self.sid = -1;
        self.avatar = m_local.value(QStringLiteral("avatar")).toString();
        self.hasVideo = m_capture->cameraOn() || m_capture->screenShareOn();
        self.camOff = !m_capture->cameraOn() && !m_capture->screenShareOn();
        self.shared = m_capture->screenShareOn();
        self.memberState = QStringLiteral("incall");
        self.muted = muted();
        items.append(std::move(self));
    }
    for (const CallMemberView* member : m_memberViews) {
        const int sid = member->src();
        seen.insert(sid);
        GroupCallTileItem item;
        item.id = uniqueKey(sid, member->name(), seq++);
        item.sid = sid;
        item.name = member->name();
        item.avatar = member->avatar();
        item.hasVideo = live.contains(sid) && !member->camOff();
        item.camOff = member->camOff();
        item.shared = false;
        item.memberState = member->state();
        item.muted = member->muted();
        items.append(std::move(item));
    }
    for (const CallVideoSourceView* video : m_groupVideoViews) {
        const int sid = video->src();
        if (seen.contains(sid)) continue;
        GroupCallTileItem item;
        item.id = uniqueKey(sid, QString(), seq++);
        item.sid = sid;
        item.hasVideo = true;
        item.camOff = false;
        item.shared = true;
        item.memberState = QStringLiteral("incall");
        item.muted = false;
        items.append(std::move(item));
    }
    return items;
}

}
