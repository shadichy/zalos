#include "call_wire.h"

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QStandardPaths>
#include <QTemporaryFile>

#include <atomic>
#include <initializer_list>
#include <utility>

#include "network/zalo_crypto.h"
#ifdef ZALOS_PLATFORM_ANDROID
#include "platform/android/android_platform.h"
#include "platform/android/android_bridge.h"
#endif

namespace Zalos::Core::Call::CallWire {

namespace {

constexpr int kMaxHexPerFrame = 4000;

}

bool tokenMatches(const QByteArray& got, const QByteArray& expected) {
    if (expected.isEmpty() || got.size() != expected.size()) return false;
    unsigned char diff = 0;
    for (qsizetype i = 0; i < expected.size(); ++i)
        diff |= static_cast<unsigned char>(got.at(i) ^ expected.at(i));
    return diff == 0;
}

QStringList engineArguments(quint16 recvPort, quint16 sendPort, quint16 uiPort, const QString& keyFile) {
    QStringList args{QStringLiteral("--recv"), QString::number(recvPort),
                     QStringLiteral("--send"), QString::number(sendPort),
                     QStringLiteral("--media"), QStringLiteral("zrtc"), QStringLiteral("--send-udp"), QStringLiteral("--group"),
                     QStringLiteral("--key-file"), keyFile,
                     QStringLiteral("--ui-port"), QString::number(uiPort)};
    const QString logDir = qEnvironmentVariable("ZALOS_CALL_LOG_DIR");
    if (!logDir.isEmpty()) args << QStringLiteral("--log-dir") << logDir;
    return args;
}

QString recordingFolder() {
#ifdef ZALOS_PLATFORM_ANDROID
    // Scoped storage: the shared Music folder is not writable without a
    // permission; keep recordings in the app-specific external dir instead.
    const QString base = Platform::Android::externalFilesDir(QStringLiteral("Music"));
    if (!base.isEmpty()) return base + QStringLiteral("/Zalos/CallRecordings");
#endif
    return QStandardPaths::writableLocation(QStandardPaths::MusicLocation) + QStringLiteral("/Zalos/CallRecordings");
}

QProcessEnvironment engineEnvironment(QProcessEnvironment base, const QString& token, const QString& uiToken) {
    base.insert(QStringLiteral("ZCALL_TOKEN"), token);
    base.insert(QStringLiteral("ZCALL_UI_TOKEN"), uiToken);
    base.insert(QStringLiteral("ZCALL_RECORD_DIR"), recordingFolder());
    return base;
}

QString findEngine() {
#ifdef ZALOS_PLATFORM_ANDROID
    // The engine is an embedded shared library in the APK's native lib dir.
    const QString candidate = Platform::Android::nativeLibraryDir() + QStringLiteral("/libzalos-call.so");
    return QFileInfo(candidate).isExecutable() ? candidate : QString();
#else
    const QString app = QCoreApplication::applicationDirPath();
    QStringList candidates{app + QStringLiteral("/../libexec/zalos/zalos-call")};
#ifdef ZALOS_CALL_BUILD_PATH
    candidates << QStringLiteral(ZALOS_CALL_BUILD_PATH);
#endif
    for (const QString& candidate : candidates) {
        if (QFileInfo(candidate).isExecutable()) return QDir::cleanPath(candidate);
    }
    return {};
#endif
}

QString audioEngineFor(const QString& callEnginePath) {
    if (callEnginePath.isEmpty()) return {};
#ifdef ZALOS_PLATFORM_ANDROID
    const QString candidate = QFileInfo(callEnginePath).absolutePath() + QStringLiteral("/libzalos-call-audio.so");
#else
    const QString candidate = QFileInfo(callEnginePath).absolutePath() + QStringLiteral("/zalos-call-audio");
#endif
    return QFileInfo(candidate).isExecutable() ? candidate : QString();
}

bool writeKeyFile(QTemporaryFile* file, const QByteArray& key) {
    if (!file || key.size() != 16) return false;
    if (!file->isOpen() && !file->open()) return false;
    file->setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner);
    file->resize(0);
    file->seek(0);
    const QByteArray line = key.toBase64() + "\n";
    return file->write(line) == line.size() && file->flush();
}

QByteArray encodeFrame(const QJsonObject& frame, const QByteArray& key) {
    const QByteArray hex = Network::ZaloCrypto::aesCbcEncrypt(key, QJsonDocument(frame).toJson(QJsonDocument::Compact)).toHex();
    if (hex.size() <= kMaxHexPerFrame) return hex + '$';
    const int total = int((hex.size() + kMaxHexPerFrame - 1) / kMaxHexPerFrame);
    static std::atomic<quint64> nextChunkId{0};
    const QByteArray id = QByteArray::number(++nextChunkId);
    const QByteArray totalText = QByteArray::number(total);
    QByteArray out;
    out.reserve(hex.size() + qint64(total) * (id.size() + totalText.size() + 16));
    for (int i = 0; i < total; ++i) {
        out.append(hex.mid(qint64(i) * kMaxHexPerFrame, kMaxHexPerFrame));
        out.append('#').append(id).append('#').append(totalText).append('#').append(QByteArray::number(i)).append("#$");
    }
    return out;
}

QList<QJsonObject> decodeFrames(QByteArray& buffer, const QByteArray& key, FrameChunks* chunks) {
    QList<QJsonObject> frames;
    qsizetype pos = 0;
    qsizetype end;
    while ((end = buffer.indexOf('$', pos)) >= 0) {
        const QByteArray token = buffer.mid(pos, end - pos);
        pos = end + 1;
        if (token.isEmpty()) continue;

        QByteArray hex;
        if (token.contains('#')) {
            const QList<QByteArray> f = token.split('#');
            if (f.size() < 4 || !chunks) continue;
            const QByteArray& id = f.at(1);
            const int total = f.at(2).toInt();
            const int index = f.at(3).toInt();
            if (total <= 0 || total > 4096 || index < 0 || index >= total) continue;
            auto it = chunks->pending.find(id);
            if (it == chunks->pending.end()) {
                while (chunks->pending.size() >= 64 && !chunks->order.isEmpty())
                    chunks->pending.remove(chunks->order.takeFirst());
                chunks->order.append(id);
                it = chunks->pending.insert(id, FrameChunks::Pending{});
            }
            FrameChunks::Pending& p = it.value();
            if (p.parts.size() < total) {
                p.parts.resize(total);
                p.have.resize(total, false);
            }
            if (!p.have.at(index)) {
                p.have[index] = true;
                ++p.received;
            }
            p.parts[index] = f.at(0);
            if (p.received < p.parts.size()) continue;
            qsizetype size = 0;
            for (const QByteArray& part : std::as_const(p.parts)) size += part.size();
            hex.reserve(size);
            for (const QByteArray& part : std::as_const(p.parts)) hex += part;
            chunks->pending.erase(it);
            chunks->order.removeOne(id);
        } else {
            hex = token;
        }
        bool ok = false;
        const QByteArray plain = Network::ZaloCrypto::aesCbcDecrypt(key, QByteArray::fromHex(hex), &ok);
        const QJsonObject obj = QJsonDocument::fromJson(plain).object();
        if (ok && !obj.isEmpty()) frames.append(obj);
    }
    if (pos > 0) buffer.remove(0, pos);
    return frames;
}

namespace {
using Keys = std::initializer_list<const char*>;

QJsonObject picked(const QJsonObject& d, Keys keys) {
    QJsonObject out;
    for (const char* key : keys) out.insert(QLatin1String(key), d.value(QLatin1String(key)));
    return out;
}

QJsonObject withExtendData(const QJsonObject& d, QJsonObject params) {
    if (!d.value("extendData").toString().isEmpty()) {
        params["extendData"] = d.value("extendData");
        params["subCommand"] = 3;
    }
    return params;
}

QJsonObject withDeviceStates(const QJsonObject& d, QJsonObject params) {
    params["audiostate"] = d.value("audioState").toVariant().toInt();
    params["videostate"] = d.value("videoState").toVariant().toInt();
    return params;
}

std::optional<SignalRequest> peerRequest(int command, const QJsonObject& d, const QString& imei) {
    switch (command) {
    case 401:
        return SignalRequest{"requestcall", {{"calleeId", d.value("calleeId")}, {"callId", d.value("callId")},
                                             {"codec", d.value("codec").isNull() ? QJsonValue("[]") : d.value("codec")},
                                             {"typeRequest", d.value("type")}, {"imei", imei}}};
    case 402:
        return SignalRequest{"answer", withExtendData(d, {{"callerId", d.value("callerId")}, {"callId", d.value("callId")},
                                                          {"status", d.value("status")}, {"codec", d.value("codec").toString()},
                                                          {"rtcpAddress", d.value("rtcpAddress")},
                                                          {"rtpAddress", d.value("rtpAddress")}, {"session_id", d.value("session")}})};
    case 405:
        return SignalRequest{"cancel", {{"callerId", d.value("toId")}, {"callId", d.value("callId")},
                                        {"callType", d.value("callType")}, {"status", 0}, {"imei", imei}}};
    case 406:
        return SignalRequest{"logendcall", {{"call_id", d.value("callId")}, {"partner_id", d.value("partnerId")},
                                            {"status", d.value("status")}, {"logdata", d.value("data")},
                                            {"duration", d.value("duration")}, {"role", d.value("role")}, {"imei", imei}}};
    case 407:
        return SignalRequest{"ringring", {{"callerId", d.value("callerId")}, {"callId", d.value("callId")}, {"status", 0},
                                          {"imei", imei}}};
    case 408:
        return SignalRequest{"answerack", {{"calleeId", d.value("calleeId")}, {"callId", d.value("callId")}, {"status", 0},
                                           {"imei", imei}}};
    case 409:
        return SignalRequest{"endcall", {{"uidTo", d.value("toId")}, {"callId", d.value("callId")}, {"status", 3},
                                         {"imei", imei}}};
    case 411:
        return SignalRequest{"holdreq", picked(d, {"toId", "callId"})};
    case 413:
        return SignalRequest{"unholdreq", picked(d, {"toId", "callId"})};
    case 412:
    case 414:
        return SignalRequest{command == 412 ? "holdresp" : "unholdresp",
                             {{"toId", d.value("toId")}, {"callId", d.value("callId")}, {"status", d.value("status").toInt(0)}}};
    case 416: {
        QJsonObject params = picked(d, {"calleeId", "rtcpAddress", "rtpAddress", "codec", "session", "callId"});
        params["imei"] = imei;
        return SignalRequest{"request", withExtendData(d, params)};
    }
    case 12006:
        return SignalRequest{"conf", picked(d, {"calleeId", "callId", "isOnCam", "isOnMic", "data"})};
    case 12056:
    case 12065: {
        QJsonObject params = picked(d, {"callId", "calleeId", "toId", "uidTo", "status"});
        params["imei"] = imei;
        return SignalRequest{command == 12056 ? "requestaudio2video" : "sharescreen", params};
    }
    case 12064:
        return SignalRequest{"requestsharescreen", picked(d, {"uidTo", "callId", "status"})};
    default:
        return std::nullopt;
    }
}

std::optional<SignalRequest> groupRequest(int command, const QJsonObject& d) {
    switch (command) {
    case 12043:
        return SignalRequest{"group/join", picked(d, {"userId", "callId", "hostCall", "status", "srcJoinCall", "audioState",
                                                      "videoState", "data"})};
    case 12044:
        return SignalRequest{"group/sharescreen", withDeviceStates(d, picked(d, {"userId", "callId", "hostCall", "status", "data"}))};
    case 12097:
    case 12098: {
        QJsonObject params = withDeviceStates(d, picked(d, {"callId", "hostCall", "userId", "params"}));
        params["callstate"] = d.value("callState").toVariant().toInt();
        return SignalRequest{command == 12097 ? "group/ping" : "group/broadcast", params};
    }
    case 12433:
        return SignalRequest{"group/requestcall", picked(d, {"groupId", "callId", "typeRequest", "data", "partners"})};
    case 12434:
        return SignalRequest{"group/request", picked(d, {"calleeId", "callId", "callType", "data", "session", "partners", "groupId"})};
    case 12435:
        return SignalRequest{"group/adduser", picked(d, {"calleeId", "callId", "callType", "hostCall", "data", "session", "partners",
                                                         "groupId"})};
    case 12436:
        return SignalRequest{"group/answer", picked(d, {"calleeId", "callId", "callType", "hostCall", "data", "partners", "groupId",
                                                        "status", "session"})};
    case 12437:
    case 12438:
        return SignalRequest{command == 12437 ? "group/cancel" : "group/endcall", groupEndParams(d)};
    case 12439:
        return SignalRequest{"group/ringring", picked(d, {"calleeId", "callId", "callType", "hostCall", "data", "partners", "session",
                                                          "status"})};
    case 12445:
        return SignalRequest{"group/state", picked(d, {"callId", "hostCall", "callType"})};
    case 12446:
        return SignalRequest{"group/finish", picked(d, {"callId", "callType", "data", "duration", "hostCall", "partners", "status",
                                                        "joinTime"})};
    case 12447:
        return SignalRequest{"group/notify", picked(d, {"callId", "hostCall", "callType", "status", "data"})};
    default:
        return std::nullopt;
    }
}
}

bool placedByOwnAccount(const QString& act, const QJsonObject& data, const QString& ownUid) {
    const auto idAt = [&data](QLatin1StringView key) {
        const QString id = data.value(key).toVariant().toString();
        return id == QLatin1String("0") ? QString() : id;
    };
    if (act == QLatin1String("request")) return !ownUid.isEmpty() && idAt(QLatin1StringView("uidN")) == ownUid;
    if (act != QLatin1String("group_request")) return false;
    const QString receiver = idAt(QLatin1StringView("receiverId"));
    return !receiver.isEmpty()
        && (receiver == idAt(QLatin1StringView("fromId")) || receiver == idAt(QLatin1StringView("hostCall")));
}

QJsonObject groupEndParams(const QJsonObject& d) {
    return picked(d, {"calleeId", "callId", "callType", "hostCall", "data", "partners", "groupId"});
}

std::optional<SignalRequest> signalRequest(int command, const QJsonObject& d, const QString& imei) {
    std::optional<SignalRequest> request = peerRequest(command, d, imei);
    if (!request) request = groupRequest(command, d);
    if (request) request->path.prepend(QLatin1String("/api/voicecall/"));
    return request;
}

}
