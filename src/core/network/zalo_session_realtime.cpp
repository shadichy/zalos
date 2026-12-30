#include "base/timeouts.h"
#include "zalo_session.h"
#include "core/base/app_settings.h"
#include "error_catalog.h"
#include "base/json_view.h"
#include "log_redaction.h"
#include "proxy_resolver.h"
#include "realtime_socket.h"
#include "zalo_crypto.h"

#include <QDateTime>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPointer>
#include <QRandomGenerator>
#include <QThreadPool>
#include <QtEndian>

namespace Zalos::Core::Network {

namespace {
constexpr int kWsReconnectFirstMs = 5000;
constexpr int kWsReconnectMaxMs = 30000;
constexpr int kWsAuthCooldownFirstMs = 30000;
constexpr int kWsAuthCooldownMaxMs = 300000;
constexpr int kWsReconnectMaxShift = 3;
constexpr int kWsAuthCooldownMaxShift = 4;
constexpr quint16 kWsCloseReplaced = 3000;
}

bool ZaloSession::isWsAuthRefusalCode(int code) {
    return code == 600 || code == -102;
}

int ZaloSession::wsFrameErrorCode(const QJsonObject& frame) {
    const QJsonValue raw = frame.value(QStringLiteral("error_code"));
    if (raw.isDouble()) return int(raw.toInteger());
    if (raw.isString()) {
        bool ok = false;
        const int code = raw.toString().trimmed().toInt(&ok);
        return ok ? code : 0;
    }
    return 0;
}

int ZaloSession::wsReconnectBaseMs(int attempt) {
    const int shift = qBound(0, attempt, kWsReconnectMaxShift);
    return qMin(kWsReconnectMaxMs, kWsReconnectFirstMs * (1 << shift));
}

int ZaloSession::wsReconnectDelayMs(int attempt, int jitterMs) {
    const int half = wsReconnectBaseMs(attempt) / 2;
    return half + qBound(0, jitterMs, half);
}

int ZaloSession::wsAuthCooldownMs(int refusals) {
    const int shift = qBound(0, refusals - 1, kWsAuthCooldownMaxShift);
    return qMin(kWsAuthCooldownMaxMs, kWsAuthCooldownFirstMs * (1 << shift));
}

void ZaloSession::scheduleWsReconnect() {
    if (m_secretKey.isEmpty() || m_wsReconnectTimer.isActive()) return;
    if (m_wsAuthedAt.isValid() && m_wsAuthedAt.elapsed() >= Timeouts::kWsHealthyResetMs) m_wsReconnectAttempts = 0;
    m_wsAuthedAt.invalidate();
    const int attempt = m_wsReconnectAttempts++;
    const int jitterMs = int(QRandomGenerator::global()->bounded(quint32(wsReconnectBaseMs(attempt) / 2) + 1U));
    m_wsReconnectTimer.start(wsReconnectDelayMs(attempt, jitterMs));
}

void ZaloSession::onWsAuthRefused(int code) {
    const int refusals = ++m_wsAuthRefusals;
    disconnectRealtime();
    m_wsReconnectTimer.start(wsAuthCooldownMs(refusals));
    if (refusals == 1) emit realtimeAuthRefused(code);
}

bool ZaloSession::onWsThread() const {
    return m_wsThread && QThread::currentThread() == m_wsThread;
}

void ZaloSession::wsTeardown() {
    if (onWsThread()) {
        m_wsReconnectTimer.stop();
        m_pingTimer.stop();
        m_pongWatchdog.stop();
        m_queueCursorSaveTimer.stop();
        if (!m_queueCursors.isEmpty()) saveQueueCursors();
        m_pendingWsFrames.clear();
        m_pullPages.clear();
        m_queueCursors.clear();
        m_queueCursorsLoaded = false;
        return;
    }
    QMetaObject::invokeMethod(m_wsHost, [this]() { wsTeardown(); }, Qt::QueuedConnection);
}

QString ZaloSession::realtimeCookieHeader() const {
    // Called on the main thread only (the cookie jar is not thread-safe).
    QStringList cookieParts;
    bool hasUin = false;
    bool hasSek = false;
    for (const QNetworkCookie& c : m_jar->cookiesForUrl(QUrl("https://chat.zalo.me/"))) {
        const QByteArray name = c.name();
        const bool authCookie = name == "zpw_uin" || name == "zpw_sek";
        if (authCookie && c.value().isEmpty()) continue;
        if (name == "zpw_uin") hasUin = true;
        if (name == "zpw_sek") hasSek = true;
        cookieParts << QString::fromUtf8(name) + "=" + QString::fromUtf8(c.value());
    }
    if (!hasUin && !m_uid.isEmpty()) cookieParts << QStringLiteral("zpw_uin=") + m_uid;
    const QString sek = m_loginInfo.value(QStringLiteral("zpw_sek")).toString();
    if (!hasSek && !sek.isEmpty()) cookieParts << QStringLiteral("zpw_sek=") + sek;
    return cookieParts.join("; ");
}

void ZaloSession::probeRealtime(int pongTimeoutMs) {
    if (m_secretKey.isEmpty() || m_replacedByOtherClient) return;
    if (!onWsThread()) {
        // Refresh the cookie header while we are on the main thread (the jar
        // is not thread-safe), then continue on the realtime worker.
        {
            QMutexLocker l(&m_wsMutex);
            m_wsCookieHeader = realtimeCookieHeader();
        }
        QMetaObject::invokeMethod(m_wsHost, [this, pongTimeoutMs]() { probeRealtime(pongTimeoutMs); }, Qt::QueuedConnection);
        return;
    }
    if (m_wsAuthRefusals > 0 && m_wsReconnectTimer.isActive()) return;
    m_wsReconnectAttempts = 0;
    m_wsReconnectTimer.stop();
    if (!m_ws) {
        connectRealtime();
        return;
    }
    if (!m_realtimeReady) {
        disconnectRealtime();
        connectRealtime();
        return;
    }
    sendWs(2, 1, QJsonObject{{"eventId", QDateTime::currentMSecsSinceEpoch()}}, QString());
    m_pongWatchdog.start(pongTimeoutMs);
}

void ZaloSession::setReplacedByOtherClient(bool replaced) {
    if (m_replacedByOtherClient == replaced) return;
    m_replacedByOtherClient = replaced;
    emit realtimePausedChanged(replaced);
    if (replaced) emit realtimeReplaced();
}

void ZaloSession::resumeRealtime() {
    if (!m_replacedByOtherClient || m_secretKey.isEmpty()) return;
    const bool wasReady = m_realtimeReady;
    if (m_ws) disconnectRealtime();
    m_wsReconnectAttempts = 0;
    if (wasReady) emit realtimeStateChanged(false);
    connectRealtime();
}

void ZaloSession::connectRealtime() {
    if (!onWsThread()) {
        {
            QMutexLocker l(&m_wsMutex);
            m_wsCookieHeader = realtimeCookieHeader();
        }
        QMetaObject::invokeMethod(m_wsHost, [this]() { connectRealtime(); }, Qt::QueuedConnection);
        return;
    }
    m_wsReconnectTimer.stop();
    setReplacedByOtherClient(false);
    const QJsonArray urls = m_loginInfo.value("zpw_ws").toArray();
    if (urls.isEmpty() || m_ws) return;

    resetWsInbox();
    // No QObject parent: the socket must live on the realtime worker thread,
    // and a parent owned by the main thread would force it to the wrong one.
    m_ws = new RealtimeSocket(QStringLiteral("https://chat.zalo.me"));
    // The socket lives on the realtime worker thread; connect directly so the
    // frames are handled there instead of being queued to the (suspended)
    // main thread while the activity is backgrounded.
    connect(m_ws, &RealtimeSocket::binaryMessageReceived, this, &ZaloSession::onWsBinary, Qt::DirectConnection);
    connect(m_ws, &RealtimeSocket::textMessageReceived, this, [this](const QString&) { m_pongWatchdog.stop(); },
            Qt::DirectConnection);
    connect(m_ws, &RealtimeSocket::pong, this, [this](quint64, const QByteArray&) { m_pongWatchdog.stop(); },
            Qt::DirectConnection);
    RealtimeSocket* socket = m_ws;
    connect(m_ws, &RealtimeSocket::errorOccurred, this, [socket](QAbstractSocket::SocketError err) {
        qWarning() << "[ZaloSession] realtime socket error" << int(err) << socket->errorString();
    }, Qt::DirectConnection);
    connect(m_ws, &RealtimeSocket::disconnected, this, [this]() {
        const bool wasReady = m_realtimeReady;
        const quint16 closeCode = m_ws ? m_ws->closeCode() : WsClose::Normal;
        qWarning() << "[ZaloSession] realtime closed code" << int(closeCode) << "ready" << wasReady
                   << "replaced" << m_replacedByOtherClient << "reason" << (m_ws ? m_ws->closeReason() : QString());
        m_pingTimer.stop();
        m_pongWatchdog.stop();
        m_realtimeReady = false;
        m_cipherKey.clear();
        m_cipherKeyBytes.clear();
        m_serverQueues.clear();
        m_pullPages.clear();
        m_catchUpCmds.clear();
        m_pullRequested.clear();
        if (m_ws) {
            m_ws->deleteLater();
            m_ws = nullptr;
        }
        if (closeCode == kWsCloseReplaced && !m_secretKey.isEmpty()) setReplacedByOtherClient(true);
        if (wasReady) emit realtimeStateChanged(false);
        if (m_replacedByOtherClient || m_secretKey.isEmpty()) return;
        const QJsonArray all = m_loginInfo.value("zpw_ws").toArray();
        m_wsUrlIndex = all.isEmpty() ? 0 : (m_wsUrlIndex + 1) % all.size();
        scheduleWsReconnect();
    }, Qt::DirectConnection);

    const QString base = urls.at(qMin(m_wsUrlIndex, int(urls.size()) - 1)).toString();
    QUrl wsUrl = makeUrl(base, {{"t", QString::number(QDateTime::currentMSecsSinceEpoch())}});
    if (wsUrl.path().isEmpty()) wsUrl.setPath(QStringLiteral("/"));
    QNetworkRequest req(wsUrl);
    req.setHeader(QNetworkRequest::UserAgentHeader, m_userAgent.isEmpty() ? defaultUserAgent() : m_userAgent);
    req.setRawHeader("Accept-Language", "vi-VN,vi;q=0.9,en-US;q=0.8,en;q=0.7");
    req.setRawHeader("Cache-Control", "no-cache");
    QByteArray cookieHeader;
    {
        QMutexLocker l(&m_wsMutex);
        cookieHeader = m_wsCookieHeader.toUtf8();
    }
    req.setRawHeader("Cookie", cookieHeader);
    const int cookieCount = cookieHeader.isEmpty() ? 0 : int(cookieHeader.count(';')) + 1;
    QStringList queryKeys;
    for (const auto& item : QUrlQuery(req.url()).queryItems()) queryKeys << item.first;
    int headerBytes = 0;
    for (const QByteArray& name : req.rawHeaderList()) headerBytes += int(name.size() + req.rawHeader(name).size()) + 4;
    m_wsAttempt = QStringLiteral("host=%1 path=%2 query=%3 cookies=%4 headerBytes=%5 client=zalos")
                      .arg(req.url().host(), req.url().path(), queryKeys.join(','))
                      .arg(cookieCount)
                      .arg(headerBytes);
    m_ws->setProxy(ProxyResolver::forUrl(wsUrl));
    m_ws->open(req);
    m_pongWatchdog.start(20000);
}

void ZaloSession::disconnectRealtime() {
    if (!onWsThread()) {
        QMetaObject::invokeMethod(m_wsHost, [this]() { disconnectRealtime(); }, Qt::QueuedConnection);
        return;
    }
    flushQueueCursors();
    m_wsReconnectTimer.stop();
    m_pingTimer.stop();
    m_pongWatchdog.stop();
    m_realtimeReady = false;
    m_cipherKey.clear();
    m_cipherKeyBytes.clear();
    m_pendingWsFrames.clear();
    resetWsInbox();
    if (m_ws) {
        RealtimeSocket* ws = m_ws;
        m_ws = nullptr;
        ws->disconnect(this);
        ws->close();
        ws->deleteLater();
    }
}


namespace {
bool isHistoryQueue(int cmd, int subCmd) {
    return subCmd == 1 && (cmd == 510 || cmd == 511 || cmd == 610 || cmd == 611);
}
constexpr int kMaxPullPages = 150;

bool parsePullMoreFlag(const QJsonValue& v) {
    if (v.isBool()) return v.toBool();
    if (v.isDouble()) return v.toInteger() == 1;
    if (v.isString()) {
        const QString s = v.toString().trimmed();
        return s == QLatin1String("1") || s.compare(QLatin1String("true"), Qt::CaseInsensitive) == 0;
    }
    return false;
}

QJsonValue lastMessageIdOf(const QJsonObject& data) {
    for (const char* key : {"msgs", "groupMsgs"}) {
        const QJsonArray items = data.value(key).toArray();
        if (items.isEmpty()) continue;
        const QString id = jsonStr(items.last().toObject().value("msgId")).trimmed();
        if (!id.isEmpty() && id != QLatin1String("0")) return QJsonValue(id);
    }
    return QJsonValue();
}

bool parseCursorUint64(const QJsonValue& v, quint64* out) {
    if (v.isDouble()) {
        const qint64 n = v.toInteger(-1);
        if (n <= 1) return false;
        if (out) *out = static_cast<quint64>(n);
        return true;
    }
    if (v.isString()) {
        const QString s = v.toString().trimmed();
        if (s.isEmpty() || s == QLatin1String("0") || s == QLatin1String("1")) return false;
        bool ok = false;
        const quint64 n = s.toULongLong(&ok);
        if (!ok || n <= 1) return false;
        if (out) *out = n;
        return true;
    }
    return false;
}

bool isValidQueueCursor(const QJsonValue& v) {
    if (v.isDouble()) return v.toInteger(0) > 1;
    if (v.isString()) {
        const QString s = v.toString().trimmed();
        return !s.isEmpty() && s != QLatin1String("0") && s != QLatin1String("1");
    }
    return false;
}
}

QJsonValue ZaloSession::extractQueueCursor(const QJsonObject& data, int cmd, int subCmd) {
    const QJsonValue direct = data.value("lastActionId");
    if (isValidQueueCursor(direct)) return direct;

    const QJsonValue statusLast = data.value("queueStatus").toObject()
                                      .value(QStringLiteral("%1_%2").arg(cmd).arg(subCmd)).toObject()
                                      .value("lastId");
    if (isValidQueueCursor(statusLast)) return statusLast;

    const QJsonArray controls = data.value("controls").toArray();
    quint64 bestNum = 0;
    QString bestText;
    for (const QJsonValue& item : controls) {
        const QJsonValue raw = item.toObject().value("actionId");
        quint64 num = 0;
        if (!parseCursorUint64(raw, &num)) continue;
        if (num > bestNum) {
            bestNum = num;
            bestText = raw.isString() ? raw.toString().trimmed() : QString::number(num);
        }
    }
    return bestNum > 1 ? QJsonValue(bestText) : QJsonValue();
}

QJsonObject ZaloSession::initialPullPayload(const QJsonValue& cursor) {
    if (!cursor.isUndefined() && !cursor.isNull()) {
        return {{"first", false}, {"lastId", cursor}, {"preIds", QJsonArray()}};
    }
    return {{"first", true}, {"lastId", 1}, {"preIds", QJsonArray()}};
}

QList<QPair<int, int>> ZaloSession::queuesFromAuth(const QJsonObject& auth) {
    QList<QPair<int, int>> out;
    const QJsonObject data = auth.value("data").toObject();
    for (const char* key : {"ctrl_qCmds", "qCmds"}) {
        for (const QJsonValue& v : data.value(key).toArray()) {
            const QJsonObject q = v.toObject();
            if (!q.contains("cmd")) continue;
            const QPair<int, int> pair(q.value("cmd").toInt(), q.value("subCmd").toInt(0));
            if (pair.first > 0 && !out.contains(pair)) out.append(pair);
        }
    }
    return out;
}

QJsonObject ZaloSession::nextPullPage(const QJsonObject& data, int cmd, int subCmd, const QJsonValue& requested) {
    if (!parsePullMoreFlag(data.value("more"))) return {};
    const QJsonObject status = data.value("queueStatus").toObject()
                                   .value(QStringLiteral("%1_%2").arg(cmd).arg(subCmd)).toObject();
    QJsonValue lastId = data.value("lastActionId");
    if (lastId.isUndefined() || lastId.isNull()) lastId = status.value("lastId");
    if (lastId.isUndefined() || lastId.isNull()) lastId = lastMessageIdOf(data);
    if (lastId.isUndefined() || lastId.isNull()) return {};
    if (!requested.isUndefined() && !requested.isNull()
        && jsonStr(lastId) == jsonStr(requested)) {
        return {};
    }
    return {{"first", false}, {"lastId", lastId}, {"preIds", status.value("ids").toArray()}};
}

QPair<QString, QString> ZaloSession::seenTargetOf(const QJsonObject& seen, const QString& myUid) {
    QString msgId;
    for (const char* key : {"msgId", "realMsgId"}) {
        const QString id = jsonStr(seen.value(key));
        if (!id.isEmpty() && id != QLatin1String("0")) {
            msgId = id;
            break;
        }
    }
    QString thread;
    for (const char* key : {"idTo", "uidFrom"}) {
        const QString id = jsonStr(seen.value(key));
        if (!id.isEmpty() && id != QLatin1String("0") && id != myUid) {
            thread = id;
            break;
        }
    }
    return {thread, msgId};
}

void ZaloSession::restoreQueueCursors() {
    if (m_uid.isEmpty()) return;
    m_queueCursorsLoaded = true;
    const QJsonObject saved = QJsonDocument::fromJson(
        AppSettings::queueCursorsJson(m_uid).toUtf8()).object();
    for (auto it = saved.constBegin(); it != saved.constEnd(); ++it) {
        const QStringList parts = it.key().split(QLatin1Char('_'));
        if (parts.size() != 2) continue;
        bool cmdOk = false;
        bool subOk = false;
        const int cmd = parts.at(0).toInt(&cmdOk);
        const int subCmd = parts.at(1).toInt(&subOk);
        if (!cmdOk || !subOk || cmd <= 0 || isHistoryQueue(cmd, subCmd)) continue;
        if (!isValidQueueCursor(it.value())) continue;
        const int queueKey = (cmd << 8) | subCmd;
        if (!m_queueCursors.contains(queueKey)) m_queueCursors.insert(queueKey, it.value());
    }
}

void ZaloSession::saveQueueCursors() {
    if (m_uid.isEmpty()) return;
    QJsonObject out;
    for (auto it = m_queueCursors.constBegin(); it != m_queueCursors.constEnd(); ++it) {
        out.insert(QStringLiteral("%1_%2").arg(it.key() >> 8).arg(it.key() & 0xff), it.value());
    }
    AppSettings::setQueueCursorsJson(
        m_uid, QString::fromUtf8(QJsonDocument(out).toJson(QJsonDocument::Compact)));
}

void ZaloSession::flushQueueCursors() {
    if (!m_queueCursorSaveTimer.isActive()) return;
    m_queueCursorSaveTimer.stop();
    saveQueueCursors();
}

void ZaloSession::scheduleQueueCursorSave() {
    if (!m_queueCursorSaveTimer.isActive()) m_queueCursorSaveTimer.start();
}

void ZaloSession::forgetQueueCursors() {
    m_queueCursorSaveTimer.stop();
    m_queueCursors.clear();
    m_queueCursorsLoaded = false;
    AppSettings::clearQueueCursors(m_uid);
}

void ZaloSession::pullServerQueues() {
    if (!m_queueCursorsLoaded) restoreQueueCursors();
    for (const auto& q : std::as_const(m_serverQueues)) {
        if (isHistoryQueue(q.first, q.second)) continue;
        const int queueKey = (q.first << 8) | q.second;
        const QJsonValue cursor = m_queueCursors.value(queueKey);
        if (isValidQueueCursor(cursor)) m_catchUpCmds.insert(q.first);
        sendWs(q.first, q.second, initialPullPayload(cursor), QStringLiteral("reqId"));
    }
}

void ZaloSession::requestOldMessages(bool isGroup, const QString& lastMsgId) {
    m_pullPages.remove(((isGroup ? 511 : 510) << 8) | 1);
    m_pullRequested.remove(((isGroup ? 511 : 510) << 8) | 1);
    sendWs(isGroup ? 511 : 510, 1,
           {{"first", true}, {"lastId", lastMsgId.isEmpty() ? QJsonValue(QJsonValue::Null) : QJsonValue(lastMsgId)},
            {"preIds", QJsonArray()}});
}

void ZaloSession::requestOldReactions(bool isGroup) {
    const int cmd = isGroup ? 611 : 610;
    if (!canPullQueue(cmd, 1)) return;
    m_pullPages.remove((cmd << 8) | 1);
    m_pullRequested.remove((cmd << 8) | 1);
    sendWs(cmd, 1, {{"first", true}, {"lastId", QJsonValue(QJsonValue::Null)}, {"preIds", QJsonArray()}});
}

bool ZaloSession::canPullQueue(int cmd, int subCmd) const {
    if (m_serverQueues.isEmpty()) return true;
    const QPair<int, int> pair(cmd, subCmd);
    return m_serverQueues.contains(pair);
}

void ZaloSession::enqueuePendingWsFrame(int cmd, int subCmd, QJsonObject data, const QString& reqIdKey) {
    if (cmd == 2 && subCmd == 1) return;
    constexpr int kMaxPendingOutbound = 32;
    while (m_pendingWsFrames.size() >= kMaxPendingOutbound) m_pendingWsFrames.removeFirst();
    m_pendingWsFrames.append(PendingWsFrame{cmd, subCmd, std::move(data), reqIdKey});
}

void ZaloSession::sendWs(int cmd, int subCmd, QJsonObject data, const QString& reqIdKey) {
    if (!onWsThread()) {
        QMetaObject::invokeMethod(m_wsHost,
            [this, cmd, subCmd, data = std::move(data), reqIdKey]() mutable {
                sendWs(cmd, subCmd, std::move(data), reqIdKey);
            }, Qt::QueuedConnection);
        return;
    }
    if (!m_ws) return;
    const auto state = m_ws->state();
    if (state == QAbstractSocket::ConnectingState || (state == QAbstractSocket::ConnectedState && !m_realtimeReady)) {
        enqueuePendingWsFrame(cmd, subCmd, std::move(data), reqIdKey);
        return;
    }
    if (state != QAbstractSocket::ConnectedState) return;
    if (!reqIdKey.isEmpty()) data[reqIdKey] = QStringLiteral("req_%1").arg(m_wsRequestId++);
    if (cmd == 590 && !reqIdKey.isEmpty()) m_syncV2ReqId = data.value(reqIdKey).toString();
    if (cmd == 591 && !reqIdKey.isEmpty()) m_syncV2ReleaseReqId = data.value(reqIdKey).toString();
    if (cmd == 591 || cmd == 592) {
        ErrorCatalog::trace("phone-sync", QStringLiteral("ws send cmd=%1 %2").arg(cmd).arg(
                                              jsonShapeForLog(QJsonDocument(data).toJson(QJsonDocument::Compact))));
    }
    const QByteArray payload = QJsonDocument(data).toJson(QJsonDocument::Compact);
    QByteArray frame(4, '\0');
    frame[0] = 1;
    qToLittleEndian<quint16>(static_cast<quint16>(cmd), frame.data() + 1);
    frame[3] = static_cast<char>(subCmd);
    m_ws->sendBinaryMessage(frame + payload);
    if (cmd == 590) emit syncV2RequestSent();
}

QJsonObject ZaloSession::inAppLinkPayload(const QString& domain) {
    return QJsonObject{{QStringLiteral("data"), QJsonObject{{QStringLiteral("domain"), domain}}}};
}

bool ZaloSession::inAppLinkReplyOf(const QJsonObject& body, QString* reqId, int* err, QString* url) {
    const QJsonObject inner = body.value(QStringLiteral("data")).toObject();
    const QString id = jsonStr(inner.value(QStringLiteral("reqId")));
    if (id.isEmpty()) return false;
    const QJsonValue nested = inner.value(QStringLiteral("data"));
    const QJsonObject result = nested.isObject() ? nested.toObject() : inner;
    int code = jsonInt32(result.value(QStringLiteral("err")));
    if (code == 0) code = jsonInt32(body.value(QStringLiteral("error_code")));
    if (reqId) *reqId = id;
    if (err) *err = code;
    if (url) *url = code == 0 ? result.value(QStringLiteral("domain")).toString() : QString();
    return true;
}

int ZaloSession::inAppLinkTimeoutMs() const {
    const int configured = jsonInt32(m_serverSettings.value(QStringLiteral("features")).toObject()
                                       .value(QStringLiteral("inapp_payment")).toObject()
                                       .value(QStringLiteral("action_timeout")));
    return configured >= 1000 ? qMin(configured, 30000) : 2000;
}

QString ZaloSession::addInAppLinkWaiter(InAppLinkCallback cb, int timeoutMs) {
    const QString reqId = QStringLiteral("req_%1").arg(m_wsRequestId++);
    m_inAppLinkWaiters.insert(reqId, std::move(cb));
    QTimer::singleShot(timeoutMs, this, [this, reqId]() {
        const auto it = m_inAppLinkWaiters.find(reqId);
        if (it == m_inAppLinkWaiters.end()) return;
        const InAppLinkCallback waiter = it.value();
        m_inAppLinkWaiters.erase(it);
        ErrorCatalog::trace(QStringLiteral("kiki"), QStringLiteral("ws cmd=701 timed out"));
        if (waiter) waiter(InAppLinkResult::TimedOut, 0, QString());
    });
    return reqId;
}

bool ZaloSession::requestInAppLink(const QString& domain, InAppLinkCallback cb) {
    if (domain.isEmpty() || !m_ws || m_ws->state() != QAbstractSocket::ConnectedState || !m_realtimeReady) return false;
    QJsonObject data = inAppLinkPayload(domain);
    data.insert(QStringLiteral("reqId"), addInAppLinkWaiter(std::move(cb), inAppLinkTimeoutMs()));
    sendWs(kInAppLinkCmd, 0, std::move(data), QString());
    return true;
}

void ZaloSession::handleInAppLinkFrame(const QJsonObject& parsed, const std::optional<QJsonObject>& decodedData) {
    const QJsonValue raw = parsed.value(QStringLiteral("data"));
    QJsonObject body = parsed;
    if (decodedData.has_value()) {
        if (!decodedData->isEmpty()) body = QJsonObject{{QStringLiteral("data"), *decodedData}};
        else if (raw.isString()) body = QJsonDocument::fromJson(raw.toString().toUtf8()).object();
        else body = QJsonObject();
    } else if (raw.isString()) {
        bool ok = false;
        const QByteArray json = ZaloCrypto::decodeEventData(raw.toString(), parsed.value(QStringLiteral("encrypt")).toInt(-1),
                                                            QByteArrayView(m_cipherKeyBytes), &ok);
        body = ok ? QJsonDocument::fromJson(json).object() : QJsonObject();
        if (body.isEmpty()) body = QJsonDocument::fromJson(raw.toString().toUtf8()).object();
    }
    if (!body.contains(QStringLiteral("error_code")) && parsed.contains(QStringLiteral("error_code")))
        body.insert(QStringLiteral("error_code"), parsed.value(QStringLiteral("error_code")));
    QString reqId;
    QString url;
    int err = 0;
    if (!inAppLinkReplyOf(body, &reqId, &err, &url)) return;
    const auto it = m_inAppLinkWaiters.find(reqId);
    if (it == m_inAppLinkWaiters.end()) return;
    const InAppLinkCallback waiter = it.value();
    m_inAppLinkWaiters.erase(it);
    const bool ok = err == 0 && !url.isEmpty();
    ErrorCatalog::trace(QStringLiteral("kiki"), QStringLiteral("ws cmd=701 err=%1 link=%2").arg(err).arg(ok ? QStringLiteral("yes") : QStringLiteral("no")));
    if (waiter) waiter(ok ? InAppLinkResult::Ok : InAppLinkResult::Failed, err, url);
}

void ZaloSession::resetWsInbox() {
    m_wsInbox.clear();
    ++m_wsInboxGen;
}

void ZaloSession::drainWsInbox() {
    while (!m_wsInbox.empty() && m_wsInbox.front()->ready) {
        const std::shared_ptr<WsInboxEntry> entry = m_wsInbox.front();
        m_wsInbox.pop_front();
        handleWsFrame(*entry);
    }
}

void ZaloSession::onWsBinary(const QByteArray& frame) {
    m_pongWatchdog.stop();
    if (frame.size() < 4) return;
    constexpr qsizetype kWsOffloadBytes = 32 * 1024;
    if (frame.size() <= kWsOffloadBytes) {
        if (m_wsInbox.empty()) {
            handleWsFrame(WsInboxEntry{frame});
            return;
        }
        auto entry = std::make_shared<WsInboxEntry>();
        entry->frame = frame;
        m_wsInbox.push_back(entry);
        drainWsInbox();
        return;
    }
    auto entry = std::make_shared<WsInboxEntry>();
    entry->frame = frame;
    entry->ready = false;
    entry->key = m_cipherKey;
    m_wsInbox.push_back(entry);
    QPointer<ZaloSession> self(this);
    const quint64 gen = m_wsInboxGen;
    QThreadPool::globalInstance()->start([self, entry, frame, keyBytes = m_cipherKeyBytes, gen]() {
        const QJsonObject parsed = QJsonDocument::fromJson(QByteArray::fromRawData(frame.constData() + 4, frame.size() - 4)).object();
        bool ok = false;
        QByteArray json;
        if (!keyBytes.isEmpty() && parsed.value("data").isString()) {
            json = ZaloCrypto::decodeEventData(parsed.value("data").toString(), parsed.value("encrypt").toInt(-1), QByteArrayView(keyBytes), &ok);
        }
        const QJsonObject jsonData = ok ? QJsonDocument::fromJson(json).object().value("data").toObject() : QJsonObject();
        ZaloSession* target = self.data();
        if (!target) return;
        // Dispatch back onto the realtime worker, NOT the session (main
        // thread): Qt suspends the main event loop in background, which
        // stalled every >32 KB frame until the app was resumed.
        QMetaObject::invokeMethod(target->m_wsHost, [self, entry, parsed, jsonData, ok, gen]() {
            if (!self || gen != self->m_wsInboxGen) return;
            entry->parsed = parsed;
            entry->jsonData = jsonData;
            entry->jsonOk = ok;
            entry->preDecoded = true;
            entry->ready = true;
            self->drainWsInbox();
        }, Qt::QueuedConnection);
    });
}

namespace {
namespace WsCmd {
constexpr int Auth = 1;
constexpr int UserMessages = 501;
constexpr int UserReceipts = 502;
constexpr int UserHistory = 510;
constexpr int GroupHistory = 511;
constexpr int GroupMessages = 521;
constexpr int GroupReceipts = 522;
constexpr int QueueCheck = 533;
constexpr int UserMessagesAlt = 551;
constexpr int QueueConfirm = 570;
constexpr int SyncRequest = 590;
constexpr int SyncRelease = 591;
constexpr int SyncNotice = 592;
constexpr int Controls = 601;
constexpr int Actions = 602;
constexpr int ControlQueue = 603;
constexpr int ControlQueueAlt = 604;
constexpr int UserReactions = 610;
constexpr int GroupReactions = 611;
constexpr int LiveReactions = 612;
constexpr int FriendList = 617;
constexpr int CloudPush = 620;
constexpr int Replaced = 3000;
}

enum class FrameKind { Other, UserLive, GroupLive, UserHistory, GroupHistory, Offline, QueueCheck, Reactions, Actions, Receipts, Controls };

FrameKind frameKindOf(int cmd, int subCmd) {
    switch (cmd) {
    case WsCmd::UserMessages:
    case WsCmd::UserMessagesAlt:
        return subCmd == 0 ? FrameKind::UserLive : FrameKind::Other;
    case WsCmd::GroupMessages:
        return subCmd == 0 ? FrameKind::GroupLive : FrameKind::Other;
    case WsCmd::UserHistory:
        return subCmd == 1 ? FrameKind::UserHistory : FrameKind::Other;
    case WsCmd::GroupHistory:
        return subCmd == 1 ? FrameKind::GroupHistory : FrameKind::Other;
    case 513: case 514: case 515: case 517: case 518: case 534:
    case WsCmd::QueueConfirm:
        return FrameKind::Offline;
    case WsCmd::QueueCheck:
        return FrameKind::QueueCheck;
    case WsCmd::UserReactions:
    case WsCmd::GroupReactions:
    case WsCmd::LiveReactions:
        return FrameKind::Reactions;
    case WsCmd::Actions:
        return FrameKind::Actions;
    case WsCmd::UserReceipts:
    case WsCmd::GroupReceipts:
        return FrameKind::Receipts;
    case WsCmd::Controls:
    case WsCmd::ControlQueue:
    case WsCmd::ControlQueueAlt:
        return FrameKind::Controls;
    default:
        return FrameKind::Other;
    }
}

QByteArray openedBody(const QJsonObject& parsed, QByteArrayView keyBytes, bool* ok) {
    return ZaloCrypto::decodeEventData(parsed.value("data").toString(), parsed.value("encrypt").toInt(-1), keyBytes, ok);
}

QString idIn(const QJsonObject& object, const char* key) {
    return jsonStr(object.value(key));
}
}

void ZaloSession::handleWsFrame(const WsInboxEntry& entry) {
    const QByteArray& frame = entry.frame;
    const int version = static_cast<quint8>(frame.at(0));
    const int cmd = qFromLittleEndian<quint16>(frame.constData() + 1);
    const int subCmd = static_cast<quint8>(frame.at(3));
    const QJsonObject parsed = entry.preDecoded
                                   ? entry.parsed
                                   : QJsonDocument::fromJson(QByteArray::fromRawData(frame.constData() + 4, frame.size() - 4)).object();
    if (parsed.isEmpty() || version != 1) return;
    if (handleLinkFrame(cmd, subCmd, parsed)) return;

    if (cmd == WsCmd::FriendList) emit friendListChanged();
    if (cmd == WsCmd::CloudPush) emit cloudPushReceived();
    const bool other = frameKindOf(cmd, subCmd) == FrameKind::Other;
    const std::optional<QJsonObject> data = frameData(entry, parsed);
    if (other && !m_inAppLinkWaiters.isEmpty()) handleInAppLinkFrame(parsed, data ? data : std::optional<QJsonObject>(QJsonObject{}));
    if (!data) return;
    if (!other) handleDataFrame(cmd, subCmd, *data);
    const QJsonArray readPoints = cmd == WsCmd::QueueCheck ? QJsonArray() : readPointsOf(*data);
    if (!readPoints.isEmpty()) emit readPointsReceived(readPoints);
}

bool ZaloSession::handleLinkFrame(int cmd, int subCmd, const QJsonObject& parsed) {
    if (cmd == WsCmd::Auth && subCmd == 1 && parsed.contains("key")) {
        onWsAuthenticated(parsed);
        return true;
    }
    if (cmd == WsCmd::Auth && subCmd == 1 && isWsAuthRefusalCode(wsFrameErrorCode(parsed))) {
        onWsAuthRefused(wsFrameErrorCode(parsed));
        return true;
    }
    if (cmd == WsCmd::Replaced) {
        setReplacedByOtherClient(true);
        QMetaObject::invokeMethod(this, [this, ws = QPointer<RealtimeSocket>(m_ws)]() {
            if (ws && ws == m_ws) ws->close(kWsCloseReplaced);
        }, Qt::QueuedConnection);
        return true;
    }
    if (cmd == kInAppLinkCmd) {
        handleInAppLinkFrame(parsed);
        return true;
    }
    if (cmd == WsCmd::SyncRequest || cmd == WsCmd::SyncRelease || cmd == WsCmd::SyncNotice) {
        handleSyncV2Frame(cmd, subCmd, parsed);
        return true;
    }
    return false;
}

void ZaloSession::onWsAuthenticated(const QJsonObject& parsed) {
    m_cipherKey = parsed.value("key").toString();
    m_cipherKeyBytes = QByteArray::fromBase64(m_cipherKey.toLatin1());
    m_serverQueues.clear();
    m_pullPages.clear();
    m_catchUpCmds.clear();
    m_pullRequested.clear();
    if (parsed.value("data").isString()) {
        bool opened = false;
        const QByteArray body = openedBody(parsed, m_cipherKeyBytes, &opened);
        if (opened) m_serverQueues = queuesFromAuth(QJsonDocument::fromJson(body).object());
    }
    const int interval = m_serverSettings.value("features").toObject().value("socket").toObject()
                             .value("ping_interval").toInt(60000);
    // Keep the cadence tight: the server stops pushing events to
    // connections that go quiet, which killed background delivery when we
    // honored its (much longer) ping_interval verbatim.
    m_pingTimer.start(qBound(15000, interval, 30000));
    m_wsAuthedAt.start();
    m_wsAuthRefusals = 0;
    m_realtimeReady = true;
    emit realtimeStateChanged(true);
    pullServerQueues();
    const auto queued = std::exchange(m_pendingWsFrames, {});
    for (const auto& f : queued) sendWs(f.cmd, f.subCmd, f.data, f.reqIdKey);
}

void ZaloSession::handleSyncV2Frame(int cmd, int subCmd, const QJsonObject& parsed) {
    QByteArray detail;
    bool opened = false;
    if (parsed.value("data").isString()) detail = openedBody(parsed, m_cipherKeyBytes, &opened);
    if (!opened) detail = QJsonDocument(parsed).toJson(QJsonDocument::Compact);
    QString reqId;
    int err = 0;
    bool acked = false;
    if (cmd != WsCmd::SyncNotice) {
        const QJsonValue data = parsed.value("data");
        acked = syncV2AckOf(data.isObject() ? data.toObject() : QJsonDocument::fromJson(detail).object(), &reqId, &err);
    }
    if (cmd == WsCmd::SyncRequest && acked && !m_syncV2ReqId.isEmpty() && reqId == m_syncV2ReqId) {
        m_syncV2ReqId.clear();
        emit syncV2RequestAcked(err);
    }
    ErrorCatalog::trace("phone-sync", QStringLiteral("ws cmd=%1 sub=%2 %3").arg(cmd).arg(subCmd).arg(jsonShapeForLog(detail)));
    if (cmd == WsCmd::SyncRelease && acked) emit syncV2ReleaseAcked(reqId);
}

std::optional<QJsonObject> ZaloSession::frameData(const WsInboxEntry& entry, const QJsonObject& parsed) const {
    if (entry.preDecoded && entry.key == m_cipherKey) {
        if (!entry.jsonOk) return std::nullopt;
        return entry.jsonData;
    }
    bool opened = false;
    const QByteArray json = openedBody(parsed, m_cipherKeyBytes, &opened);
    if (!opened) return std::nullopt;
    return QJsonDocument::fromJson(json).object().value("data").toObject();
}

void ZaloSession::handleDataFrame(int cmd, int subCmd, const QJsonObject& data) {
    const FrameKind kind = frameKindOf(cmd, subCmd);
    if (kind == FrameKind::QueueCheck) {
        if (data.contains("queueId") && data.contains("ids")) {
            sendWs(WsCmd::QueueConfirm, 0, {{"queueId", data.value("queueId")}, {"ids", data.value("ids")}, {"lastId", "1"}},
                   QStringLiteral("reqId"));
        }
        return;
    }
    const bool replayed = trackQueue(cmd, subCmd, data);
    switch (kind) {
    case FrameKind::UserLive:
    case FrameKind::GroupLive:
    case FrameKind::UserHistory:
    case FrameKind::GroupHistory: {
        const bool isGroup = kind == FrameKind::GroupLive || kind == FrameKind::GroupHistory;
        emitMessages(data, isGroup, kind == FrameKind::UserHistory || kind == FrameKind::GroupHistory, replayed);
        break;
    }
    case FrameKind::Offline:
        emitMessageBuckets(data, false, replayed || cmd != WsCmd::QueueConfirm);
        break;
    case FrameKind::Reactions:
        emitReactionArrays(data, cmd != WsCmd::GroupReactions, cmd != WsCmd::UserReactions, cmd == WsCmd::LiveReactions);
        break;
    case FrameKind::Actions:
        emitActions(data.value("actions").toArray());
        break;
    case FrameKind::Receipts:
        emitDelivered(data.value("delivereds").toArray(), cmd == WsCmd::GroupReceipts);
        if (cmd == WsCmd::GroupReceipts) emitGroupSeen(data.value("groupSeens").toArray());
        else emitSeen(data.value("seens").toArray());
        break;
    case FrameKind::Controls:
        handleControls(data.value("controls").toArray(), replayed);
        handleGroupEvents(data.value("groupEvents").toArray(), replayed);
        emitReactionArrays(data, true, true, true);
        break;
    case FrameKind::QueueCheck:
    case FrameKind::Other:
        break;
    }
}

bool ZaloSession::trackQueue(int cmd, int subCmd, const QJsonObject& data) {
    const int queueKey = (cmd << 8) | subCmd;
    const bool history = isHistoryQueue(cmd, subCmd);
    const QJsonObject next = nextPullPage(data, cmd, subCmd, m_pullRequested.value(queueKey));
    const bool replayed = m_catchUpCmds.contains(cmd) && !history;
    if (next.isEmpty()) m_catchUpCmds.remove(cmd);
    if (!history) rememberQueueCursor(queueKey, extractQueueCursor(data, cmd, subCmd));
    if (!next.isEmpty() && m_pullPages[queueKey]++ < kMaxPullPages) {
        m_pullRequested.insert(queueKey, next.value("lastId"));
        sendWs(cmd, subCmd, next, history ? QStringLiteral("req_id") : QStringLiteral("reqId"));
    } else {
        m_pullPages.remove(queueKey);
        m_pullRequested.remove(queueKey);
    }
    return replayed;
}

void ZaloSession::rememberQueueCursor(int queueKey, const QJsonValue& cursor) {
    if (!isValidQueueCursor(cursor)) return;
    quint64 known = 0;
    quint64 offered = 0;
    const bool hasKnown = parseCursorUint64(m_queueCursors.value(queueKey), &known);
    const bool hasOffered = parseCursorUint64(cursor, &offered);
    if (hasKnown && (!hasOffered || offered < known)) return;
    m_queueCursors.insert(queueKey, cursor);
    scheduleQueueCursorSave();
}

void ZaloSession::emitMessages(const QJsonObject& data, bool isGroup, bool isOld, bool replayed) {
    QJsonArray raw = data.value(isGroup ? "groupMsgs" : "msgs").toArray();
    if (!isGroup && !isOld) {
        for (const QJsonValue& v : officialMessagesOf(data)) raw.append(v);
    }
    const QJsonArray msgs = splitReactionMessages(raw, isGroup, !isOld);
    if (!msgs.isEmpty() || isOld) emit messagesReceived(msgs, isGroup, isOld, replayed);
}

void ZaloSession::emitActions(const QJsonArray& actions) {
    for (const QJsonValue& v : actions) {
        const QJsonObject action = v.toObject();
        if (jsonStringIs(action.value("act_type"), QLatin1StringView("online_status"))) {
            if (const auto presence = presenceOfAction(action)) {
                emit presenceReceived(presence->userId, presence->lastOnline, presence->online);
            }
            continue;
        }
        if (!jsonStringIs(action.value("act_type"), QLatin1StringView("typing"))) continue;
        QString rawData = action.value("data").toString().trimmed();
        if (!rawData.startsWith('{') && !rawData.isEmpty()) rawData = "{" + rawData + "}";
        const QJsonObject typing = QJsonDocument::fromJson(rawData.toUtf8()).object();
        const bool isGroup = jsonStringIs(action.value("act"), QLatin1StringView("gtyping"));
        const QString uid = idIn(typing, "uid");
        emit typingReceived(isGroup ? idIn(typing, "gid") : uid, uid, isGroup);
    }
}

void ZaloSession::emitDelivered(const QJsonArray& delivereds, bool isGroup) {
    for (const QJsonValue& v : delivereds) {
        const QJsonObject delivered = v.toObject();
        const QString thread = idIn(delivered, isGroup ? "groupId" : "idTo");
        const QString msgId = idIn(delivered, "msgId");
        if (thread.isEmpty()) continue;
        if (!msgId.isEmpty()) {
            emit deliveredReceived(thread, msgId, isGroup);
            continue;
        }
        if (isGroup) continue;
        qint64 ts = 0;
        for (const char* key : {"ts", "dTs", "deliveredTs"}) {
            ts = jsonInt64(delivered.value(key));
            if (ts > 0) break;
        }
        if (ts > 0) emit deliveredTsReceived(thread, ts, false);
    }
}

void ZaloSession::emitSeen(const QJsonArray& seens) {
    for (const QJsonValue& v : seens) {
        const auto [thread, msgId] = seenTargetOf(v.toObject(), m_uid);
        if (!thread.isEmpty() && !msgId.isEmpty()) emit seenReceived(thread, msgId, thread, false);
    }
}

void ZaloSession::emitGroupSeen(const QJsonArray& seens) {
    for (const QJsonValue& v : seens) {
        const QJsonObject seen = v.toObject();
        const QString groupId = idIn(seen, "groupId");
        const QString msgId = idIn(seen, "msgId");
        if (groupId.isEmpty() || msgId.isEmpty()) continue;
        for (const QJsonValue& u : seen.value("seenUids").toArray()) {
            const QString uid = jsonStr(u);
            if (!uid.isEmpty()) emit seenReceived(groupId, msgId, uid, true);
        }
    }
}

void ZaloSession::emitReactionArrays(const QJsonObject& data, bool users, bool groups, bool live) {
    auto normalise = [](const QJsonArray& in) {
        QJsonArray out;
        for (const QJsonValue& v : in) {
            QJsonObject r = v.toObject();
            if (r.value("content").isString())
                r["content"] = jsonObjectOf(r.value("content"));
            out.append(r);
        }
        return out;
    };
    if (users) {
        const QJsonArray reacts = normalise(data.value("reacts").toArray());
        if (!reacts.isEmpty()) emit reactionsReceived(reacts, false, live);
    }
    if (groups) {
        const QJsonArray reactGroups = normalise(data.value("reactGroups").toArray());
        if (!reactGroups.isEmpty()) emit reactionsReceived(reactGroups, true, live);
    }
}

QJsonArray ZaloSession::splitReactionMessages(const QJsonArray& msgs, bool isGroup, bool live) {
    QJsonArray kept, reactions;
    for (const QJsonValue& v : msgs) {
        const QJsonObject m = v.toObject();
        if (!jsonStringIs(m.value("msgType"), QLatin1StringView("chat.reaction"))) {
            kept.append(v);
            continue;
        }
        QJsonObject c = jsonObjectOf(m.value("content"));
        if (c.value("params").isString()) {
            const QJsonObject inner = jsonObjectOf(c.value("params"));
            if (inner.contains("rMsg")) c = inner;
        }
        if (!c.contains("rMsg")) continue;
        QJsonObject r = m;
        r["content"] = c;
        reactions.append(r);
    }
    if (!reactions.isEmpty()) emit reactionsReceived(reactions, isGroup, live);
    return kept;
}

void ZaloSession::emitMessageBuckets(const QJsonObject& data, bool isOld, bool replayed) {
    QJsonArray users = data.value("msgs").toArray();
    for (const QJsonValue& v : officialMessagesOf(data)) users.append(v);
    users = splitReactionMessages(users, false, false);
    const QJsonArray groups = splitReactionMessages(data.value("groupMsgs").toArray(), true, false);
    emitReactionArrays(data, true, true, false);
    if (!users.isEmpty()) emit messagesReceived(users, false, isOld, replayed);
    if (!groups.isEmpty()) emit messagesReceived(groups, true, isOld, replayed);
}

void ZaloSession::handleControls(const QJsonArray& controls, bool replayed) {
    for (const QJsonValue& v : controls) {
        const QJsonObject content = jsonObjectOf(v.toObject().value("content"));
        const QString type = content.value("act_type").toString();
        if (type == "file_done" || type == "voice_aac_success") {
            const QString fileId = jsonStr(content.value("fileId"));
            QJsonObject fileData = jsonObjectOf(content.value("data"));
            if (type == "voice_aac_success") {
                if (!fileData.contains("amr") && fileData.contains("5")) fileData.insert("amr", fileData.value("5"));
                if (!fileData.contains("aac") && fileData.contains("6")) fileData.insert("aac", fileData.value("6"));
            }
            auto waiter = m_uploadWaiters.take(fileId);
            if (waiter) {
                waiter(fileData);
            } else if (!fileId.isEmpty()) {
                m_earlyFileDone.insert(fileId, fileData);
                QTimer::singleShot(120000, this, [this, fileId]() { m_earlyFileDone.remove(fileId); });
            }
        } else if (type == "voip") {
            emit voipControlReceived(content);
        } else if (type == "syncmsgmb" || type == "transfer_msg" || type == "transfer_sync2"
                   || type == "transfer_after_login") {
            emit mobileSyncControlReceived(content);
        } else if (type == "fr") {
            const QString act = content.value("act").toString();
            if (act == "pin_create" || act == "pin_unpin") {
                emit controlReceived("pin_board", act, parseMaybeJsonString(content.value("data")), replayed);
            } else if (act != "req") {
                emit friendEventReceived(act, parseMaybeJsonString(content.value("data")));
            }
        } else if (!type.isEmpty()) {
            emit controlReceived(type, content.value("act").toString(), parseMaybeJsonString(content.value("data")), replayed);
        }
    }
}

void ZaloSession::handleGroupEvents(const QJsonArray& events, bool replayed) {
    for (const QJsonValue& v : events) {
        const QJsonObject node = v.toObject();
        QJsonObject payload = jsonObjectOf(node.value("data"));
        if (payload.isEmpty()) continue;

        QString outer = node.value("act_type").toString();
        if (outer.isEmpty()) outer = node.value("act").toString();
        QString inner = payload.value("act").toString();
        if (inner.isEmpty()) inner = payload.value("act_type").toString();
        if (inner.isEmpty()) inner = payload.value("type").toString();
        inner = inner.trimmed().toLower();
        outer = outer.trimmed().toLower();
        const QString act = (!inner.isEmpty() && inner != "group_event") ? inner : outer;
        if (act != "update" && act != "update_avatar") continue;

        QJsonValue gid = payload.value("groupId");
        if (gid.isUndefined()) gid = payload.value("group_id");
        if (gid.isUndefined()) gid = payload.value("grid");
        if (gid.isUndefined()) gid = node.value("groupId");
        if (gid.isUndefined()) gid = node.value("grid");
        if (gid.isUndefined()) continue;
        payload.insert("groupId", gid);

        emit controlReceived("group", act, QJsonValue(payload), replayed);
    }
}

}
