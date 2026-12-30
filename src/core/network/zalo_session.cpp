#include "base/timeouts.h"
#include "zalo_session.h"
#include "base/json_view.h"
#include "core/base/app_settings.h"
#include "error_catalog.h"
#include "base/file_name_policy.h"
#include "realtime_socket.h"
#include "base/url_policy.h"
#include "base/user_agent.h"
#include "zalo_crypto.h"
#include "session_vault.h"
#include "core/base/memory_tuning.h"

#include <QDateTime>
#include <QStandardPaths>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHttpMultiPart>
#include <QImageReader>
#include <QJsonDocument>
#include <QBuffer>
#include <QNetworkAccessManager>
#include <QNetworkCookie>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QCoreApplication>
#include <QPointer>
#include <QScopeGuard>
#include <QSslConfiguration>
#include <QRegularExpression>
#include <QThreadPool>
#include <QUrl>
#include <QUrlQuery>
#include <QtEndian>
#include <QCryptographicHash>
#include <QRegularExpression>

#include <memory>

namespace Zalos::Core::Network {

QString ZaloSession::defaultUserAgent() {
    return UserAgent::current();
}

namespace {

QByteArray encodeQuery(const QList<QPair<QString, QString>>& items) {
    QByteArray out;
    for (const auto& item : items) {
        if (!out.isEmpty()) out.append('&');
        out.append(QUrl::toPercentEncoding(item.first));
        out.append('=');
        out.append(QUrl::toPercentEncoding(item.second));
    }
    return out;
}

QString sanitizeUploadFilename(const QString& name) {
    QString out;
    out.reserve(name.size());
    for (const QChar c : name) {
        const ushort u = c.unicode();
        if (u < 0x20 || u == 0x7f || c == QLatin1Char('"') || c == QLatin1Char('\\')) continue;
        out.append(c);
    }
    return out.isEmpty() ? QStringLiteral("file") : out;
}

}

ZaloSession::ZaloSession(QNetworkAccessManager* nam, SessionCookieJar* jar, QObject* parent)
    : QObject(parent), m_nam(nam), m_jar(jar) {
    // The realtime socket stack runs on its own thread so it keeps working
    // while the activity is stopped (Qt suspends the main event loop then).
    m_wsHost = new QObject();
    m_wsThread = new QThread(this);
    m_wsHost->moveToThread(m_wsThread);
    m_wsThread->start();

    m_pongWatchdog.setSingleShot(true);
    connect(&m_pongWatchdog, &QTimer::timeout, this, [this]() {
        if (QThread::currentThread() != m_wsThread) return;
        const QPointer<RealtimeSocket> ws = m_ws;
        if (!ws) return;
        const bool wasReady = m_realtimeReady;
        m_ws = nullptr;
        m_pingTimer.stop();
        m_realtimeReady = false;
        m_cipherKey.clear();
        m_cipherKeyBytes.clear();
        m_serverQueues.clear();
        m_pullPages.clear();
        m_pullRequested.clear();
        ws->disconnect(this);
        ws->close();
        ws->deleteLater();
        if (wasReady) emit realtimeStateChanged(false);
        if (m_replacedByOtherClient || m_secretKey.isEmpty()) return;
        const QJsonArray all = m_loginInfo.value("zpw_ws").toArray();
        m_wsUrlIndex = all.isEmpty() ? 0 : (m_wsUrlIndex + 1) % all.size();
        scheduleWsReconnect();
    }, Qt::DirectConnection);

    m_pingTimer.setSingleShot(false);
    connect(&m_pingTimer, &QTimer::timeout, this, [this]() {
        sendWs(2, 1, QJsonObject{{"eventId", QDateTime::currentMSecsSinceEpoch()}}, QString());
        // Re-arm the queue pulls: the server only delivers live events to a
        // connection with an active pull chain, which expires when the app is
        // backgrounded (this is what made background notifications dead).
        pullServerQueues();
        m_pongWatchdog.start(Timeouts::kPongWatchdogMs);
    }, Qt::DirectConnection);

    m_wsReconnectTimer.setSingleShot(true);
    connect(&m_wsReconnectTimer, &QTimer::timeout, this, &ZaloSession::connectRealtime, Qt::DirectConnection);

    m_queueCursorSaveTimer.setSingleShot(true);
    m_queueCursorSaveTimer.setInterval(15000);
    connect(&m_queueCursorSaveTimer, &QTimer::timeout, this, &ZaloSession::saveQueueCursors, Qt::DirectConnection);

    for (QTimer* t : {&m_pingTimer, &m_pongWatchdog, &m_wsReconnectTimer, &m_queueCursorSaveTimer})
        t->moveToThread(m_wsThread);
    if (auto* app = QCoreApplication::instance()) {
        connect(app, &QCoreApplication::aboutToQuit, this, &ZaloSession::flushQueueCursors);
    }
}

void ZaloSession::reset() {
    ++m_sessionGen;
    setReplacedByOtherClient(false);
    m_wsReconnectTimer.stop();
    disconnectRealtime();
    wsTeardown();
    m_pendingWsFrames.clear();
    auto waiters = std::move(m_uploadWaiters);
    m_uploadWaiters.clear();
    for (auto it = waiters.cbegin(); it != waiters.cend(); ++it) {
        if (it.value()) it.value()(QJsonObject{});
    }
    m_inAppLinkWaiters.clear();
    m_earlyFileDone.clear();
    m_pullPages.clear();
    m_pullRequested.clear();
    flushQueueCursors();
    m_queueCursors.clear();
    m_queueCursorsLoaded = false;
    m_preferredHost.clear();
    m_secretKey.clear();
    m_secretKeyBytes.clear();
    m_uid.clear();
    m_loginInfo = {};
    m_send2meId.clear();
    m_serverSettings = {};
    m_extraVer = {};
    m_wsReconnectAttempts = 0;
    m_wsAuthRefusals = 0;
}

QNetworkReply* ZaloSession::startPcLoginInfo(int clientVersion, bool manualCookieSave, QByteArray* requestKey) {
    constexpr int pcApiType = 24;
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    const QJsonObject data{{"computer_name", "Web"}, {"imei", m_imei}, {"language", m_language}, {"ts", now}};
    const ZaloCrypto::ParamsEncryptor encryptor(pcApiType, m_imei, now);
    const QMap<QString, QString> params{
        {"zcid", encryptor.zcid()},
        {"zcid_ext", encryptor.zcidExt()},
        {"enc_ver", encryptor.encVersion()},
        {"params", encryptor.encrypt(compactJson(data).toUtf8())},
        {"type", QString::number(pcApiType)},
        {"client_version", QString::number(clientVersion)},
    };
    QList<QPair<QString, QString>> query;
    for (auto it = params.cbegin(); it != params.cend(); ++it) query.append(qMakePair(it.key(), it.value()));
    query.append({QStringLiteral("signkey"), ZaloCrypto::signKey("getlogininfo", params)});
    query.append({QStringLiteral("nretry"), QStringLiteral("0")});
    QNetworkRequest request(makeUrl("https://wpa.chat.zalo.me/api/login/getLoginInfo", query, false));
    applyHeaders(request, false);
    if (manualCookieSave) request.setAttribute(QNetworkRequest::CookieSaveControlAttribute, QNetworkRequest::Manual);
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
    request.setAttribute(QNetworkRequest::CacheLoadControlAttribute, QNetworkRequest::AlwaysNetwork);
    request.setAttribute(QNetworkRequest::CacheSaveControlAttribute, false);

    auto* reply = m_nam->get(request);
    QTimer::singleShot(Timeouts::kRequestMs, reply, [reply] { if (reply->isRunning()) reply->abort(); });
    *requestKey = encryptor.encryptKey().toUtf8();
    return reply;
}

void ZaloSession::fetchPcBackupKey(const QString& owner, std::function<void(Offline::PcBackup::KeyPtr)> done) {
    if (owner.isEmpty() || owner != m_uid || m_imei.isEmpty() || !isReady()) {
        done({});
        return;
    }
    QByteArray requestKey;
    auto* reply = startPcLoginInfo(m_apiVersion, true, &requestKey);
    const auto generation = m_sessionGen;
    connect(reply, &QNetworkReply::finished, this, [this, reply, generation, owner, requestKey, done = std::move(done)] {
        reply->deleteLater();
        if (generation != m_sessionGen || owner != m_uid || reply->error() != QNetworkReply::NoError
            || reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt() != 200) {
            done({});
            return;
        }
        const auto outer = QJsonDocument::fromJson(reply->readAll()).object();
        bool decoded = false;
        auto plain = ZaloCrypto::decodeRespAES(requestKey, outer.value("data").toString(), &decoded);
        done(Offline::PcBackup::takeLoginKey(plain, decoded ? owner : QString()));
    });
}

void ZaloSession::enableGroupCalls(std::function<void(bool)> done) {
    if (m_imei.isEmpty() || !isReady()) {
        done(false);
        return;
    }
    constexpr int pcClientVersion = 665;
    QByteArray requestKey;
    auto* reply = startPcLoginInfo(pcClientVersion, false, &requestKey);
    const auto generation = m_sessionGen;
    connect(reply, &QNetworkReply::finished, this, [this, reply, generation, requestKey, done = std::move(done)] {
        reply->deleteLater();
        bool ok = generation == m_sessionGen && reply->error() == QNetworkReply::NoError
                  && reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt() == 200;
        if (ok) {
            const auto outer = QJsonDocument::fromJson(reply->readAll()).object();
            bool decoded = false;
            const QByteArray plain = ZaloCrypto::decodeRespAES(requestKey, outer.value("data").toString(), &decoded);
            ok = decoded && QJsonDocument::fromJson(plain).object().value("error_code").toInt(-1) == 0;
        }
        done(ok);
    });
}

bool ZaloSession::saveCredentials(const QString& path) const {
    if (!m_jar || m_imei.isEmpty()) return false;
    QJsonArray cookies;
    for (const QNetworkCookie& c : m_jar->cookies()) {
        if (!c.domain().contains("zalo.me")) continue;
        QJsonObject obj{
            {"name", QString::fromUtf8(c.name())},
            {"value", QString::fromUtf8(c.value())},
            {"domain", c.domain()},
            {"path", c.path()},
        };
        if (c.expirationDate().isValid()) obj["expires"] = c.expirationDate().toSecsSinceEpoch();
        cookies.append(obj);
    }
    const QJsonObject root{{"imei", m_imei}, {"userAgent", m_userAgent}, {"cookies", cookies}};
    return SessionVault::writeFile(path, QJsonDocument(root).toJson(QJsonDocument::Compact));
}

bool ZaloSession::readCredentials(const QString& path, SavedCredentials* out) {
    bool ok = false;
    const QJsonObject root = QJsonDocument::fromJson(SessionVault::readFile(path, &ok)).object();
    if (!ok || root.value("imei").toString().isEmpty() || root.value("cookies").toArray().isEmpty()) return false;
    if (out) {
        out->imei = root.value("imei").toString();
        out->userAgent = root.value("userAgent").toString(defaultUserAgent());
        out->cookies = root.value("cookies").toArray();
    }
    return true;
}

bool ZaloSession::loadCredentials(const QString& path, SessionCookieJar* jar, QString* imei, QString* userAgent) {
    SavedCredentials saved;
    if (!jar || !readCredentials(path, &saved)) return false;
    importCookies(jar, saved.cookies);
    if (imei) *imei = saved.imei;
    if (userAgent) *userAgent = saved.userAgent;
    return true;
}

void ZaloSession::importCookies(SessionCookieJar* jar, const QJsonArray& cookies) {
    for (const QJsonValue& v : cookies) {
        const QJsonObject obj = v.toObject();
        QNetworkCookie cookie(obj.value("name").toString().toUtf8(), obj.value("value").toString().toUtf8());
        QString domain = obj.value("domain").toString(".chat.zalo.me");
        if (!domain.startsWith('.')) domain.prepend('.');
        cookie.setDomain(domain);
        cookie.setPath(obj.value("path").toString("/"));
        if (obj.contains("expires")) {
            cookie.setExpirationDate(QDateTime::fromSecsSinceEpoch(obj.value("expires").toVariant().toLongLong()));
        }
        jar->insertCookie(cookie);
    }
}

namespace {
constexpr int kApiProbeTimeoutMs = 8000;
}

void ZaloSession::login(const QString& imei, const QString& userAgent, const QString& language) {
    reset();
    const quint64 gen = ++m_sessionGen;
    m_imei = imei;
    m_userAgent = userAgent.isEmpty() ? defaultUserAgent() : userAgent;
    m_language = language.isEmpty() ? QStringLiteral("vi") : language;
    resolveApiBuild([this, gen]() {
        if (gen == m_sessionGen) requestLoginInfo(gen);
    });
}

std::optional<ZaloSession::ApiBuild> ZaloSession::parseApiBuild(const QString& script, const QString& bundleName) {
    static const QRegularExpression versionRe(QStringLiteral(R"(\bapiVersion:(\d+))"));
    static const QRegularExpression typeRe(
        QStringLiteral(R"(\bapiType:(?:"embed"===__ZaBUNDLENAME__\?(\d+):(\d+)|(\d+)))"));
    const QRegularExpressionMatch versionMatch = versionRe.match(script);
    const QRegularExpressionMatch typeMatch = typeRe.match(script);
    if (!versionMatch.hasMatch() || !typeMatch.hasMatch()) return std::nullopt;
    const QString literal = typeMatch.captured(3);
    const bool embed = bundleName.toLower() == QLatin1String("embed");
    const QString picked = literal.isEmpty() ? (embed ? typeMatch.captured(1) : typeMatch.captured(2)) : literal;
    const ApiBuild build{picked.toInt(), versionMatch.captured(1).toInt()};
    if (build.type <= 0 || build.version <= 0) return std::nullopt;
    return build;
}

QStringList ZaloSession::chatBundleUrls(const QString& html) {
    static const QRegularExpression scriptRe(QStringLiteral(R"(<script[^>]+src=["']([^"']+\.js)["'])"));
    static const QRegularExpression configRe(QStringLiteral(R"(/default-embed-render\.[0-9a-f]+\.js$)"));
    const QUrl base(QStringLiteral("https://chat.zalo.me/"));
    QStringList configFirst;
    QStringList others;
    QRegularExpressionMatchIterator it = scriptRe.globalMatch(html);
    while (it.hasNext()) {
        const QUrl url = base.resolved(QUrl(it.next().captured(1)));
        if (!url.host().startsWith(QLatin1String("zalo-chat-static."))) continue;
        const QString href = url.toString();
        (configRe.match(href).hasMatch() ? configFirst : others).append(href);
    }
    return configFirst + others;
}

void ZaloSession::resolveApiBuild(const std::function<void()>& done) {
    QNetworkRequest req(QUrl(QStringLiteral("https://chat.zalo.me/")));
    req.setTransferTimeout(kApiProbeTimeoutMs);
    req.setRawHeader("User-Agent", m_userAgent.toUtf8());
    req.setRawHeader("Accept", "text/html");
    QNetworkReply* reply = m_nam->get(req);
    const QPointer<ZaloSession> guard(this);
    connect(reply, &QNetworkReply::finished, this, [this, reply, guard, done]() {
        reply->deleteLater();
        if (!guard) return;
        const QString html = reply->error() == QNetworkReply::NoError ? QString::fromUtf8(reply->readAll()) : QString();
        static const QRegularExpression nameRe(QStringLiteral(R"(__ZaBUNDLENAME__\s*=\s*['"](\w+)['"])"));
        const QRegularExpressionMatch nameMatch = nameRe.match(html);
        const QString bundleName = nameMatch.hasMatch() ? nameMatch.captured(1) : QStringLiteral("WEB");
        const QStringList urls = chatBundleUrls(html);
        const QString cachedUrl = Zalos::Core::AppSettings::readString(QStringLiteral("api/bundleUrl"));
        if (!cachedUrl.isEmpty() && urls.contains(cachedUrl)) {
            useStoredApiBuild();
            done();
            return;
        }
        probeApiBundles(urls, 0, bundleName, done);
    });
}

void ZaloSession::probeApiBundles(const QStringList& urls, int index, const QString& bundleName,
                                  const std::function<void()>& done) {
    if (index >= urls.size()) {
        useStoredApiBuild();
        done();
        return;
    }
    QNetworkRequest req(QUrl(urls.at(index)));
    req.setTransferTimeout(kApiProbeTimeoutMs);
    req.setRawHeader("User-Agent", m_userAgent.toUtf8());
    req.setRawHeader("Accept", "*/*");
    QNetworkReply* reply = m_nam->get(req);
    const QPointer<ZaloSession> guard(this);
    connect(reply, &QNetworkReply::finished, this, [this, reply, guard, urls, index, bundleName, done]() {
        reply->deleteLater();
        if (!guard) return;
        if (reply->error() == QNetworkReply::NoError) {
            const std::optional<ApiBuild> build = parseApiBuild(QString::fromUtf8(reply->readAll()), bundleName);
            if (build) {
                m_apiType = build->type;
                m_apiVersion = build->version;
                AppSettings::saveApiBuild(urls.at(index), m_apiType, m_apiVersion);
                done();
                return;
            }
        }
        probeApiBundles(urls, index + 1, bundleName, done);
    });
}

void ZaloSession::useStoredApiBuild() {
    const int type = AppSettings::apiType();
    const int version = AppSettings::apiVersion();
    m_apiType = type > 0 ? type : kDefaultApiType;
    m_apiVersion = version > 0 ? version : kDefaultApiVersion;
}

void ZaloSession::requestLoginInfo(quint64 gen) {
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    const QJsonObject data{{"computer_name", "Web"}, {"imei", m_imei}, {"language", m_language}, {"ts", now}};
    const ZaloCrypto::ParamsEncryptor encryptor(m_apiType, m_imei, now);

    QMap<QString, QString> params{
        {"zcid", encryptor.zcid()},
        {"zcid_ext", encryptor.zcidExt()},
        {"enc_ver", encryptor.encVersion()},
        {"params", encryptor.encrypt(compactJson(data).toUtf8())},
        {"type", QString::number(m_apiType)},
        {"client_version", QString::number(m_apiVersion)},
    };
    const QString sign = ZaloCrypto::signKey("getlogininfo", params);

    QList<QPair<QString, QString>> query;
    for (auto it = params.cbegin(); it != params.cend(); ++it) query.append(qMakePair(it.key(), it.value()));
    query.append(qMakePair(QStringLiteral("signkey"), sign));
    query.append(qMakePair(QStringLiteral("nretry"), QStringLiteral("0")));

    QNetworkRequest req(makeUrl("https://wpa.chat.zalo.me/api/login/getLoginInfo", query));
    applyHeaders(req, false);
    QNetworkReply* reply = m_nam->get(req);
    const QByteArray encryptKey = encryptor.encryptKey().toUtf8();
    connect(reply, &QNetworkReply::finished, this, [this, reply, encryptKey, gen]() {
        reply->deleteLater();
        if (gen != m_sessionGen) return;
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const bool rejected = status == 401 || status == 403;
        const LoginStep httpStep = rejected ? LoginStep::Failed
                                            : classifyLoginHttp(status, reply->error() != QNetworkReply::NoError);
        if (httpStep == LoginStep::Unavailable) {
            emit loginUnavailable(reply->errorString());
            return;
        }
        if (httpStep == LoginStep::Failed) {
            emit loginFailed(reply->errorString());
            return;
        }
        if (!reply->isOpen()) {
            emit loginUnavailable(reply->errorString());
            return;
        }
        const QJsonObject outer = QJsonDocument::fromJson(reply->readAll()).object();
        bool ok = false;
        const QByteArray plain = outer.isEmpty() ? QByteArray()
            : ZaloCrypto::decodeRespAES(encryptKey, outer.value("data").toString(), &ok);
        const QJsonObject inner = QJsonDocument::fromJson(plain).object();
        const QJsonObject info = inner.value("data").toObject();
        const LoginStep bodyStep = classifyLoginBody(outer.isEmpty(), ok, inner.value("error_code").toInt(-1),
                                                     !info.value("zpw_enk").toString().isEmpty());
        if (bodyStep == LoginStep::Unavailable) {
            emit loginUnavailable(QStringLiteral("empty_response"));
            return;
        }
        if (bodyStep == LoginStep::Failed) {
            const QString msg = inner.value("error_message").toString(outer.value("error_message").toString());
            emit loginFailed(msg.isEmpty() ? QStringLiteral("session_invalid") : msg);
            return;
        }
        m_loginInfo = info;
        m_send2meId = info.value("send2me_id").toString();
        m_secretKey = info.value("zpw_enk").toString();
        m_secretKeyBytes = QByteArray::fromBase64(m_secretKey.toLatin1());
        m_uid = info.value("uid").toVariant().toString();
        requestServerInfo();
    });
}

QList<QPair<QString, QString>> ZaloSession::serverInfoQuery(const QString& imei, bool signAll, int supportMaintenance,
                                                            int bucketId, int apiType, int apiVersion) {
    QList<QPair<QString, QString>> query{
        {"imei", imei},
        {"type", QString::number(apiType)},
        {"client_version", QString::number(apiVersion)},
        {"computer_name", "Web"},
    };
    QMap<QString, QString> signParams;
    for (const auto& kv : std::as_const(query)) signParams.insert(kv.first, kv.second);
    if (signAll) {
        query.append(qMakePair(QStringLiteral("sp_mtn"), QString::number(supportMaintenance)));
        query.append(qMakePair(QStringLiteral("bkt"), QString::number(bucketId)));
        query.append(qMakePair(QStringLiteral("floatMenuPos"), QStringLiteral("null")));
        signParams.clear();
        for (const auto& kv : std::as_const(query)) signParams.insert(kv.first, kv.second);
    }
    query.append(qMakePair(QStringLiteral("signkey"), ZaloCrypto::signKey("getserverinfo", signParams)));
    return query;
}

void ZaloSession::requestServerInfo(int retryCount, bool signAll) {
    const auto query = serverInfoQuery(m_imei, signAll, m_drSupportMaintenance, m_drBucketId, m_apiType, m_apiVersion);
    QNetworkRequest req(makeUrl("https://wpa.chat.zalo.me/api/login/getServerInfo", query, false));
    applyHeaders(req, false);
    QNetworkReply* reply = m_nam->get(req);
    const QString keyAtStart = m_secretKey;
    const quint64 gen = m_sessionGen;
    connect(reply, &QNetworkReply::finished, this, [this, reply, retryCount, signAll, keyAtStart, gen]() {
        reply->deleteLater();
        if (gen != m_sessionGen) return;
        QJsonObject settings;
        QJsonObject data;
        if (reply->error() == QNetworkReply::NoError && reply->isOpen()) {
            data = QJsonDocument::fromJson(reply->readAll()).object().value("data").toObject();
            settings = data.value("setttings").toObject();
            if (settings.isEmpty()) settings = data.value("settings").toObject();
        }
        if (settings.isEmpty() && !signAll) {
            requestServerInfo(retryCount, true);
            return;
        }
        if (!settings.isEmpty()) {
            m_serverSettings = settings;
            m_extraVer = data.value("extra_ver").toObject();
            const QJsonObject dr = settings.value("features").toObject().value("dr_config").toObject();
            if (!dr.isEmpty()) {
                m_drSupportMaintenance = dr.value("supportMaintenance").toVariant().toInt();
                m_drBucketId = dr.value("bucketId").toVariant().toInt();
            }
        } else if (retryCount < 2 && !keyAtStart.isEmpty()) {
            QTimer::singleShot(1500, this, [this, retryCount, keyAtStart, gen]() {
                if (gen == m_sessionGen && !m_secretKey.isEmpty() && m_secretKey == keyAtStart) {
                    requestServerInfo(retryCount + 1);
                }
            });
        }
        if (retryCount == 0) emit loggedIn();
    });
}

QStringList ZaloSession::serviceUrls(const QString& service) const {
    const QJsonObject map = m_loginInfo.value("zpw_service_map_v3").toObject();
    QJsonArray urls = map.value(service).toArray();
    if (urls.isEmpty() && service == "friend_board") urls = map.value("friendboard").toArray();
    if (urls.isEmpty() && (service == "alias" || service == "friendboard" || service == "friend_board")) {
        urls = map.value("friend").toArray();
        if (urls.isEmpty()) urls = map.value("profile").toArray();
    }
    if (urls.isEmpty() && service == "boards") {
        urls = map.value("board").toArray();
        if (urls.isEmpty()) urls = QJsonArray{QStringLiteral("https://board-wpa.api.zalo.me")};
    }
    if (urls.isEmpty() && service == QLatin1String("group_poll")) {
        urls = map.value(QStringLiteral("group")).toArray();
    }
    if (urls.isEmpty() && service == QLatin1String("group_cloud_message")) {
        urls = QJsonArray{QStringLiteral("https://tt-group-cm.api.zaloapp.com")};
    }
    if (urls.isEmpty() && service == QLatin1String("settings")) {
        urls = QJsonArray{QStringLiteral("https://wpa.chat.zalo.me")};
    }
    if (urls.isEmpty() && service == QLatin1String("aext")) {
        urls = QJsonArray{QStringLiteral("https://aextra-wpa.chat.zalo.me")};
    }
    if (urls.isEmpty() && service == QLatin1String("voice_call")) {
        urls = QJsonArray{QStringLiteral("https://voicecall-wpa.zaloapp.com")};
    }
    QStringList out;
    for (const QJsonValue& v : urls) {
        const QString url = v.toString();
        if (!url.isEmpty() && !out.contains(url)) out << url;
    }
    return out;
}

void ZaloSession::preconnect() {
    if (!m_nam) return;
    QSet<QString> hosts;
    for (const QString& service : {QStringLiteral("chat"), QStringLiteral("group"), QStringLiteral("file")}) {
        const QUrl url(serviceUrl(service));
        if (url.scheme() == QLatin1String("https") && !url.host().isEmpty()) hosts.insert(url.host());
    }
    if (hosts.isEmpty()) return;
    QSslConfiguration ssl = QSslConfiguration::defaultConfiguration();
    ssl.setAllowedNextProtocols({QSslConfiguration::NextProtocolHttp1_1});
    for (const QString& host : std::as_const(hosts)) m_nam->connectToHostEncrypted(host, 443, ssl);
}

QString ZaloSession::serviceUrl(const QString& service) const {
    const QStringList urls = serviceUrls(service);
    return urls.isEmpty() ? QString() : urls.at(qBound(0, m_preferredHost.value(service), int(urls.size()) - 1));
}

ZaloSession::LoginStep ZaloSession::classifyLoginHttp(int httpStatus, bool transportError) {
    if (httpStatus == 429 || httpStatus >= 500 || transportError) return LoginStep::Unavailable;
    return LoginStep::Proceed;
}

ZaloSession::LoginStep ZaloSession::classifyLoginBody(bool outerEmpty, bool decrypted, int errorCode, bool hasSessionKey) {
    if (outerEmpty) return LoginStep::Unavailable;
    if (!decrypted || errorCode != 0 || !hasSessionKey) return LoginStep::Failed;
    return LoginStep::Proceed;
}

bool ZaloSession::isFailoverError(int networkError, int httpStatus) {
    if (httpStatus == 404 || httpStatus == 502 || httpStatus == 503 || httpStatus == 504) return true;
    switch (networkError) {
    case QNetworkReply::ConnectionRefusedError:
    case QNetworkReply::RemoteHostClosedError:
    case QNetworkReply::HostNotFoundError:
    case QNetworkReply::TimeoutError:
    case QNetworkReply::TemporaryNetworkFailureError:
    case QNetworkReply::NetworkSessionFailedError:
    case QNetworkReply::ProxyConnectionRefusedError:
    case QNetworkReply::UnknownNetworkError:
    case QNetworkReply::SslHandshakeFailedError:
        return true;
    default:
        return false;
    }
}

QUrl ZaloSession::makeUrl(const QString& base, const QList<QPair<QString, QString>>& query, bool withVersion) const {
    QList<QPair<QString, QString>> items;
    if (withVersion) {
        items.append(qMakePair(QStringLiteral("zpw_ver"), QString::number(m_apiVersion)));
        items.append(qMakePair(QStringLiteral("zpw_type"), QString::number(m_apiType)));
    }
    items.append(query);
    QByteArray encoded = base.toUtf8();
    if (!items.isEmpty()) {
        encoded.append(base.contains('?') ? '&' : '?');
        encoded.append(encodeQuery(items));
    }
    return QUrl::fromEncoded(encoded, QUrl::StrictMode);
}

void ZaloSession::applyHeaders(QNetworkRequest& req, bool isPost) const {
    req.setHeader(QNetworkRequest::UserAgentHeader, m_userAgent.isEmpty() ? defaultUserAgent() : m_userAgent);
    if (isPost) {
        req.setHeader(QNetworkRequest::ContentTypeHeader, "application/x-www-form-urlencoded");
    }
    req.setRawHeader("Accept", "application/json, text/plain, */*");
    req.setRawHeader("Accept-Language", "vi-VN,vi;q=0.9,en-US;q=0.8,en;q=0.7");
    req.setRawHeader("Origin", "https://chat.zalo.me");
    req.setRawHeader("Referer", "https://chat.zalo.me/");
    req.setAttribute(QNetworkRequest::Http2AllowedAttribute, false);
}

void ZaloSession::apiGet(const QString& service, const QString& path, const QJsonObject& params, Callback cb,
                         bool alwaysSendParams) {
    sendApi(service, path, false, params, cb,
            alwaysSendParams ? QHash<QString, QString>{{"__params_in_query", "1"}} : QHash<QString, QString>{}, -1);
}

void ZaloSession::apiPost(const QString& service, const QString& path, const QJsonObject& params, Callback cb,
                          const QHash<QString, QString>& extraQuery) {
    if (m_apiPostObserver) m_apiPostObserver(path, params);
    sendApi(service, path, true, params, cb, extraQuery, -1);
}

void ZaloSession::sendApi(const QString& service, const QString& path, bool post, const QJsonObject& params,
                          Callback cb, const QHash<QString, QString>& extraQuery, int hostIndex) {
    const QStringList hosts = serviceUrls(service);
    if (m_secretKey.isEmpty()) {
        cb(false, {}, QStringLiteral("not_logged_in"), -1);
        return;
    }
    if (hosts.isEmpty()) {
        cb(false, {}, QStringLiteral("service_unavailable"), -1);
        return;
    }
    const int first = qBound(0, m_preferredHost.value(service), int(hosts.size()) - 1);
    const int attempt = hostIndex < 0 ? 0 : hostIndex;
    const int index = (first + attempt) % hosts.size();
    const int maxAttempts = qMax(int(hosts.size()), 2);
    const QString base = hosts.at(index);

    const bool rawParams = extraQuery.contains("__raw_params");
    const QString encrypted = ZaloCrypto::encodeAES(
        QByteArrayView(m_secretKeyBytes), rawParams ? extraQuery.value("__raw_params").toUtf8() : compactJson(params).toUtf8());
    const bool paramsInQuery = !post || extraQuery.value("__params_in_query") == "1";
    QList<QPair<QString, QString>> query;
    for (auto it = extraQuery.cbegin(); it != extraQuery.cend(); ++it) {
        if (!it.key().startsWith("__")) query.append(qMakePair(it.key(), it.value()));
    }
    if (paramsInQuery && (post || rawParams || !params.isEmpty() || extraQuery.contains("__params_in_query"))) query.append(qMakePair(QStringLiteral("params"), encrypted));

    QNetworkRequest req(makeUrl(base + path, query));
    applyHeaders(req, post);
    QNetworkReply* reply = post ? m_nam->post(req, paramsInQuery ? QByteArray() : encodeQuery({{"params", encrypted}}))
                                : m_nam->get(req);
    const QString keyAtStart = m_secretKey;
    const quint64 gen = m_sessionGen;
    connect(reply, &QNetworkReply::finished, this,
            [this, reply, cb, service, path, post, params, extraQuery, attempt, index, hosts, maxAttempts, keyAtStart, gen]() {
        if (gen != m_sessionGen || m_secretKey.isEmpty() || m_secretKey != keyAtStart) {
            reply->deleteLater();
            cb(false, {}, QStringLiteral("not_logged_in"), -1);
            return;
        }
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const bool transient = isFailoverError(reply->error(), status) || status == 429;
        const int netError = reply->error();
        const bool connectPhase = netError == QNetworkReply::ConnectionRefusedError
            || netError == QNetworkReply::HostNotFoundError
            || netError == QNetworkReply::ProxyConnectionRefusedError
            || netError == QNetworkReply::TemporaryNetworkFailureError;
        const bool startsCall = service == QLatin1String("voice_call")
            && (path.endsWith(QLatin1String("/requestcall")) || path.endsWith(QLatin1String("/request")));
        const bool mayHaveLanded = (post || startsCall) && status == 0 && netError != QNetworkReply::NoError && !connectPhase;
        if ((reply->error() != QNetworkReply::NoError || status == 404 || status == 429)
            && transient && !mayHaveLanded && attempt + 1 < maxAttempts) {
            reply->deleteLater();
            if (attempt + 1 < int(hosts.size())) {
                sendApi(service, path, post, params, cb, extraQuery, attempt + 1);
            } else {
                QTimer::singleShot(600, this, [this, service, path, post, params, extraQuery, attempt, cb, keyAtStart, gen]() {
                    if (gen != m_sessionGen || m_secretKey.isEmpty() || m_secretKey != keyAtStart) {
                        cb(false, {}, QStringLiteral("not_logged_in"), -1);
                        return;
                    }
                    sendApi(service, path, post, params, cb, extraQuery, attempt + 1);
                });
            }
            return;
        }
        if (reply->error() == QNetworkReply::NoError) m_preferredHost[service] = index;
        handleApiReply(reply, cb);
    });
}

void ZaloSession::handleApiReply(QNetworkReply* reply, Callback cb) {
    reply->deleteLater();
    if (reply->error() != QNetworkReply::NoError || !reply->isOpen()) {
        cb(false, {}, reply->errorString(), -1);
        return;
    }
    const QByteArray rawBytes = reply->readAll();
    struct DecodedApiReply {
        bool outerError{false};
        int outerCode{-1};
        bool encrypted{false};
        bool ok{false};
        bool innerEmpty{true};
        int innerCode{-1};
        QJsonValue data;
        QString errMsg;
    };
    const auto decodeRaw = [](const QString& key, const QByteArray& bytes) {
        DecodedApiReply res;
        const QJsonObject outer = QJsonDocument::fromJson(bytes).object();
        res.outerCode = outer.value("error_code").toInt(-1);
        if (res.outerCode != 0) {
            res.outerError = true;
            res.data = parseMaybeJsonString(outer.value("data"));
            res.errMsg = outer.value("error_message").toString();
            return res;
        }
        const QJsonValue rawData = outer.value("data");
        if (!rawData.isString()) {
            res.ok = true;
            res.data = rawData;
            return res;
        }
        res.encrypted = true;
        const QByteArray plain = ZaloCrypto::decodeAES(key, rawData.toString(), &res.ok);
        const QJsonObject inner = QJsonDocument::fromJson(plain).object();
        res.innerEmpty = inner.isEmpty();
        if (!res.ok || res.innerEmpty) return res;
        res.innerCode = inner.value("error_code").toInt(-1);
        res.errMsg = inner.value("error_message").toString();
        res.data = (res.innerCode == 0) ? parseMaybeJsonString(inner.value("data")) : inner.value("data");
        return res;
    };
    const auto dispatchReply = [](const Callback& fn, const DecodedApiReply& res) {
        if (res.outerError) {
            fn(false, res.data, res.errMsg, res.outerCode);
            return;
        }
        if (!res.encrypted) {
            fn(true, res.data, QString(), 0);
            return;
        }
        if (!res.ok || res.innerEmpty) {
            fn(false, {}, QStringLiteral("decrypt_failed"), -1);
            return;
        }
        if (res.innerCode != 0) {
            fn(false, res.data, res.errMsg, res.innerCode);
            return;
        }
        fn(true, res.data, QString(), 0);
    };
    if (rawBytes.size() > 32768) {
        const auto secretKey = m_secretKey;
        const quint64 gen = m_sessionGen;
        QPointer<ZaloSession> self(this);
        QThreadPool::globalInstance()->start([self, secretKey, gen, rawBytes, cb, decodeRaw, dispatchReply]() {
            const DecodedApiReply res = decodeRaw(secretKey, rawBytes);
            QObject* app = QCoreApplication::instance();
            if (!app) return;
            QMetaObject::invokeMethod(
                app,
                [self, secretKey, gen, cb, res, dispatchReply]() {
                    if (!self) return;
                    if (gen != self->m_sessionGen || self->m_secretKey != secretKey) {
                        cb(false, {}, QStringLiteral("not_logged_in"), -1);
                        return;
                    }
                    dispatchReply(cb, res);
                },
                Qt::QueuedConnection);
        });
        return;
    }
    dispatchReply(cb, decodeRaw(m_secretKey, rawBytes));
}

void ZaloSession::applyUrgency(QJsonObject& params, int urgency) {
    if (urgency == 1 || urgency == 2) params.insert("metaData", QJsonObject{{"urgency", urgency}});
}

int ZaloSession::sharefileSetting(const char* key, int fallback) const {
    const QJsonValue v = m_serverSettings.value("features").toObject().value("sharefile").toObject().value(key);
    return v.isDouble() ? v.toInt() : fallback;
}

void ZaloSession::sendAttachment(const QString& threadId, bool isGroup, const QString& filePath,
                                 const QString& caption, Callback cb, const QString& sendClientId, qint64 ttl,
                                 const QJsonObject& photoExtras, UploadProgress progress) {
    QFile file(filePath);
    if (!file.open(QIODevice::ReadOnly)) {
        cb(false, {}, QStringLiteral("file_unreadable"), -1);
        return;
    }
    const QFileInfo info(filePath);
    const QString ext = info.suffix().toLower();
    const qint64 maxBytes = qint64(sharefileSetting("max_size_share_file_v3", 1024)) * 1024 * 1024;
    if (info.size() <= 0 || info.size() > maxBytes) {
        cb(false, {}, QStringLiteral("file_too_large"), -2);
        return;
    }
    const QJsonArray restricted = m_serverSettings.value("features").toObject().value("sharefile").toObject()
                                      .value("restricted_ext_file").toArray();
    if (restricted.contains(QJsonValue(ext))) {
        cb(false, {}, QStringLiteral("file_type_blocked"), -3);
        return;
    }

    const bool isGif = (ext == "gif");
    const bool isImage = FileNamePolicy::isImageExt(ext) && !isGif;
    const bool isVideo = FileNamePolicy::isVideoExt(ext);
    QSize size;
    if (isImage || isGif) size = QImageReader(filePath).size();
    file.close();
    if (isGif) {
        sendGif(threadId, isGroup, filePath, info.fileName(), size.width(), size.height(), caption, cb, sendClientId, ttl);
        return;
    }
    const UploadKind kind = isImage ? UploadKind::Photo : (isVideo ? UploadKind::Video : UploadKind::File);
    uploadChunks(threadId, isGroup, filePath, info.fileName(), kind,
                 size.width(), size.height(), caption, cb, sendClientId, ttl, photoExtras, std::move(progress));
}

ZaloSession::GifUpload ZaloSession::prepareGifUpload(const QString& filePath) {
    GifUpload out;
    QFile file(filePath);
    if (!file.open(QIODevice::ReadOnly) || file.size() <= 0) return out;
    out.totalSize = file.size();
    out.bytes = file.readAll();
    file.close();
    if (out.bytes.isEmpty()) return out;
    out.checksum = QString::fromLatin1(QCryptographicHash::hash(out.bytes, QCryptographicHash::Md5).toHex());
    QBuffer source(&out.bytes);
    source.open(QIODevice::ReadOnly);
    QImageReader reader(&source);
    reader.setAutoTransform(true);
    const QImage thumbImg = reader.read();
    if (!thumbImg.isNull()) {
        out.frameSize = thumbImg.size();
        QBuffer buf(&out.thumb);
        buf.open(QIODevice::WriteOnly);
        thumbImg.save(&buf, "PNG");
    }
    if (out.thumb.isEmpty()) out.thumb = out.bytes;
    return out;
}

void ZaloSession::sendGif(const QString& threadId, bool isGroup, const QString& filePath, const QString& fileName,
                          int width, int height, const QString& caption, Callback cb,
                          const QString& sendClientId, qint64 ttl) {
    if (serviceUrl("file").isEmpty() || m_secretKey.isEmpty()) {
        cb(false, {}, QStringLiteral("not_logged_in"), -1);
        return;
    }
    const QPointer<ZaloSession> self(this);
    const quint64 gen = m_sessionGen;
    QThreadPool::globalInstance()->start([self, gen, threadId, isGroup, filePath, fileName, width, height, caption, cb,
                                          sendClientId, ttl]() {
        const Zalos::Core::ThreadHeapRelease heapRelease;
        auto prepared = std::make_shared<GifUpload>(prepareGifUpload(filePath));
        QObject* app = QCoreApplication::instance();
        if (!app) return;
        QMetaObject::invokeMethod(app, [self, gen, prepared, threadId, isGroup, fileName, width, height, caption, cb,
                                        sendClientId, ttl]() {
            if (!self || gen != self->m_sessionGen) {
                cb(false, {}, QStringLiteral("not_logged_in"), -1);
                return;
            }
            self->sendPreparedGif(threadId, isGroup, fileName, width, height, caption, cb, sendClientId, ttl, *prepared);
        }, Qt::QueuedConnection);
    });
}

void ZaloSession::sendPreparedGif(const QString& threadId, bool isGroup, const QString& fileName, int width, int height,
                                  const QString& caption, Callback cb, const QString& sendClientId, qint64 ttl,
                                  const GifUpload& prepared) {
    const QString base = serviceUrl("file");
    if (base.isEmpty() || m_secretKey.isEmpty()) {
        cb(false, {}, QStringLiteral("not_logged_in"), -1);
        return;
    }
    if (prepared.bytes.isEmpty()) {
        cb(false, {}, QStringLiteral("file_unreadable"), -1);
        return;
    }
    const qint64 totalSize = prepared.totalSize;
    const QByteArray gifBytes = prepared.bytes;
    const QByteArray thumbBytes = prepared.thumb;

    const qint64 clientId = sendClientId.isEmpty() ? QDateTime::currentMSecsSinceEpoch() : sendClientId.toLongLong();
    const quint64 gen = m_sessionGen;
    const QString thumbEnc = ZaloCrypto::encodeAES(
        QByteArrayView(m_secretKeyBytes), compactJson(QJsonObject{{"clientId", clientId}, {"imei", m_imei}}).toUtf8());
    QNetworkRequest thumbReq(makeUrl(base + QStringLiteral("/api/message/upthumb?"),
                                     {qMakePair(QStringLiteral("params"), thumbEnc)}));
    applyHeaders(thumbReq, false);
    thumbReq.setHeader(QNetworkRequest::ContentTypeHeader, QVariant());
    auto* thumbMulti = new QHttpMultiPart(QHttpMultiPart::FormDataType);
    QHttpPart thumbPart;
    thumbPart.setHeader(QNetworkRequest::ContentTypeHeader, "image/png");
    thumbPart.setHeader(QNetworkRequest::ContentDispositionHeader, QStringLiteral("form-data; name=\"fileContent\"; filename=\"blob\""));
    thumbPart.setBody(thumbBytes);
    thumbMulti->append(thumbPart);
    QNetworkReply* thumbReply = m_nam->post(thumbReq, thumbMulti);
    thumbMulti->setParent(thumbReply);

    const QString checksum = prepared.checksum;
    const int gifW = width > 0 ? width : (prepared.frameSize.width() > 0 ? prepared.frameSize.width() : 320);
    const int gifH = height > 0 ? height : (prepared.frameSize.height() > 0 ? prepared.frameSize.height() : 240);
    connect(thumbReply, &QNetworkReply::finished, this,
            [this, thumbReply, gen, cb, clientId, fileName, totalSize, gifW, gifH, caption, ttl, checksum, isGroup,
             threadId, base, gifBytes]() {
        if (gen != m_sessionGen) {
            thumbReply->deleteLater();
            cb(false, {}, QStringLiteral("not_logged_in"), -1);
            return;
        }
        handleApiReply(thumbReply,
                       [this, gen, cb, clientId, fileName, totalSize, gifW, gifH, caption, ttl, checksum, isGroup,
                        threadId, base, gifBytes](bool ok, const QJsonValue& data, const QString& err, int code) {
            if (gen != m_sessionGen) {
                cb(false, {}, QStringLiteral("not_logged_in"), -1);
                return;
            }
            if (!ok) {
                cb(false, {}, err, code);
                return;
            }
            const QString thumbUrl = data.toObject().value("url").toString();
            QJsonObject params{
                {"clientId", QString::number(clientId)},
                {"fileName", fileName},
                {"totalSize", totalSize},
                {"width", gifW},
                {"height", gifH},
                {"msg", caption},
                {"type", 1},
                {"ttl", ttl},
                {"thumb", thumbUrl},
                {"checksum", checksum},
                {"totalChunk", 1},
                {"chunkId", 1},
            };
            if (isGroup) {
                params["grid"] = threadId;
                params["visibility"] = 0;
            } else {
                params["toid"] = threadId;
            }
            const QString enc = ZaloCrypto::encodeAES(QByteArrayView(m_secretKeyBytes), compactJson(params).toUtf8());
            const QString path = isGroup ? QStringLiteral("/api/group/gif?") : QStringLiteral("/api/message/gif?");
            QNetworkRequest req(makeUrl(base + path,
                                        {qMakePair(QStringLiteral("nretry"), QStringLiteral("0")),
                                         qMakePair(QStringLiteral("params"), enc),
                                         qMakePair(QStringLiteral("type"), QStringLiteral("1"))}));
            applyHeaders(req, false);
            req.setHeader(QNetworkRequest::ContentTypeHeader, QVariant());
            auto* multi = new QHttpMultiPart(QHttpMultiPart::FormDataType);
            QHttpPart part;
            part.setHeader(QNetworkRequest::ContentTypeHeader, "application/octet-stream");
            part.setHeader(QNetworkRequest::ContentDispositionHeader,
                           QStringLiteral("form-data; name=\"chunkContent\"; filename=\"%1\"")
                               .arg(sanitizeUploadFilename(fileName)));
            part.setBody(gifBytes);
            multi->append(part);
            QNetworkReply* reply = m_nam->post(req, multi);
            multi->setParent(reply);
            connect(reply, &QNetworkReply::finished, this, [this, reply, cb, gen]() {
                if (gen != m_sessionGen) {
                    reply->deleteLater();
                    cb(false, {}, QStringLiteral("not_logged_in"), -1);
                    return;
                }
                handleApiReply(reply, cb);
            });
        });
    });
}

void ZaloSession::sendVoice(const QString& threadId, bool isGroup, const QString& filePath, const QString& clientId,
                            Callback cb, qint64 ttl) {
    QFile file(filePath);
    if (!file.open(QIODevice::ReadOnly) || file.size() <= 0) {
        cb(false, {}, QStringLiteral("file_unreadable"), -1);
        return;
    }
    file.close();
    uploadChunks(threadId, isGroup, filePath, QFileInfo(filePath).fileName(), UploadKind::Voice, 0, 0, {}, cb,
                 clientId, ttl);
}

struct ZaloSession::UploadJob {
    QString clientId;
    QString url;
    QString threadType;
    QString fileName;
    QJsonObject params;
    std::unique_ptr<QFile> source;
    QCryptographicHash md5{QCryptographicHash::Md5};
    bool hashed{false};
    bool over{false};
    bool reading{false};
    int chunkSize{0};
    int totalChunk{0};
    int nextChunk{0};
    int inFlight{0};
    int shownPercent{-1};
    qint64 totalSize{0};
    qint64 sentSize{0};
    quint64 gen{0};
    QHash<QNetworkReply*, qint64> sending;
    UploadProgress progress;
    Callback failed;
    std::function<void(const QJsonObject& res, const QString& checksum)> uploaded;

    void report() {
        if (!progress || over) return;
        qint64 sent = sentSize;
        for (const qint64 part : std::as_const(sending)) sent += part;
        const int percent = int(qBound(qint64(0), sent * 100 / totalSize, qint64(99)));
        if (percent <= shownPercent) return;
        shownPercent = percent;
        progress(percent / 100.0);
    }
};

void ZaloSession::uploadChunks(const QString& threadId, bool isGroup, const QString& filePath,
                               const QString& fileName, UploadKind kind, int width, int height, const QString& caption,
                               Callback cb, const QString& sendClientId, qint64 ttl,
                               const QJsonObject& photoExtras, UploadProgress progress) {
    const bool isProduct = kind == UploadKind::ProductPhoto;
    const bool isImage = kind == UploadKind::Photo || isProduct;
    auto job = std::make_shared<UploadJob>();
    job->source = std::make_unique<QFile>(filePath);
    if (!job->source->open(QIODevice::ReadOnly) || job->source->size() <= 0) {
        cb(false, {}, QStringLiteral("file_unreadable"), -1);
        return;
    }
    const qint64 totalSize = job->source->size();
    const int chunkSize = qMax(65536, sharefileSetting("chunk_size_file", 3145728));
    const int totalChunk = int((totalSize + chunkSize - 1) / chunkSize);
    const qint64 clientId = sendClientId.isEmpty() ? QDateTime::currentMSecsSinceEpoch() : sendClientId.toLongLong();
    const QString base = serviceUrl("file");
    if (base.isEmpty()) {
        cb(false, {}, QStringLiteral("not_logged_in"), -1);
        return;
    }
    const QString uploadUrl = isProduct ? base + QStringLiteral("/api/product/upload/photo")
                                        : base + "/api/" + (isGroup ? "group" : "message") + "/"
                                              + (isImage ? "photo_original/upload"
                                                         : kind == UploadKind::Voice ? "voice/upload" : "asyncfile/upload");

    QJsonObject baseParams{
        {"totalChunk", totalChunk},
        {"fileName", fileName},
        {"clientId", clientId},
        {"totalSize", totalSize},
        {"imei", m_imei},
        {"isE2EE", 0},
    };
    if (isProduct) {
        const bool forceNormal = m_serverSettings.value("features").toObject().value("e2ee").toObject()
                                     .value("force_upload_normal").toVariant().toBool();
        baseParams["isE2EE"] = 1;
        baseParams["eeType"] = forceNormal ? QStringLiteral("normal") : QStringLiteral("HD");
        baseParams["featureId"] = 2;
    } else {
        baseParams["jxl"] = 0;
        baseParams[isGroup ? "grid" : "toid"] = threadId;
    }
    if (kind == UploadKind::Voice) baseParams["fileType"] = fileName.endsWith(".amr") ? "amr" : "aac";

    const quint64 gen = m_sessionGen;
    job->clientId = sendClientId;
    job->url = uploadUrl;
    if (!isProduct) job->threadType = isGroup ? QStringLiteral("11") : QStringLiteral("2");
    job->fileName = fileName;
    job->params = baseParams;
    job->hashed = !isImage;
    job->chunkSize = chunkSize;
    job->totalChunk = totalChunk;
    job->totalSize = totalSize;
    job->gen = gen;
    job->progress = std::move(progress);
    job->failed = cb;
    job->uploaded = [this, gen, cb, isProduct, isImage, kind, clientId, sendClientId, caption, width, height, totalSize,
                     ttl, photoExtras, isGroup, threadId, fileName](const QJsonObject& res, const QString& checksum) {
        if (isProduct) {
            if (res.value("normalUrl").toString().isEmpty() && res.value("hdUrl").toString().isEmpty()) {
                cb(false, {}, QStringLiteral("upload_rejected"), -1);
                return;
            }
            cb(true, res, {}, 0);
            return;
        }
        if (isImage) {
            QJsonObject send{
                {"photoId", res.value("photoId")},
                {"clientId", QString::number(clientId)},
                {"desc", caption},
                {"width", width},
                {"height", height},
                {"rawUrl", res.value("normalUrl")},
                {"hdUrl", res.value("hdUrl")},
                {"thumbUrl", res.value("thumbUrl")},
                {"hdSize", QString::number(totalSize)},
                {"zsource", -1},
                {"ttl", ttl},
                {"jcp", "{\"convertible\":\"jxl\"}"},
            };
            for (auto it = photoExtras.constBegin(); it != photoExtras.constEnd(); ++it)
                send.insert(it.key(), it.value());
            if (isGroup) {
                send["grid"] = threadId;
                send["oriUrl"] = res.value("normalUrl");
            } else {
                send["toid"] = threadId;
                send["normalUrl"] = res.value("normalUrl");
            }
            const QString cdnUrl = res.value("normalUrl").toString().isEmpty()
                                       ? res.value("hdUrl").toString()
                                       : res.value("normalUrl").toString();
            apiPost("file", QString("/api/%1/photo_original/send?").arg(isGroup ? "group" : "message"),
                    send, [cb, cdnUrl](bool ok, const QJsonValue& data, const QString& error, int errorCode) {
                        QJsonObject out = data.toObject();
                        if (ok && !cdnUrl.isEmpty()) out["cdnUrl"] = cdnUrl;
                        cb(ok, out, error, errorCode);
                    }, {{"nretry", "0"}});
            return;
        }
        const QString fileId = res.value("fileId").toVariant().toString();
        if (fileId.isEmpty() || fileId == "-1") {
            cb(false, {}, QStringLiteral("upload_rejected"), -1);
            return;
        }
        auto awaitFileDone = [this, cb, gen](const QString& fid, std::function<void(const QJsonObject&)> onDone) {
            if (gen != m_sessionGen) {
                cb(false, {}, QStringLiteral("not_logged_in"), -1);
                return;
            }
            const auto early = m_earlyFileDone.constFind(fid);
            if (early != m_earlyFileDone.constEnd()) {
                const QJsonObject data = early.value();
                m_earlyFileDone.erase(early);
                onDone(data);
                return;
            }
            m_uploadWaiters.insert(fid, std::move(onDone));
            QTimer::singleShot(120000, this, [this, fid, cb, gen]() {
                if (m_uploadWaiters.remove(fid) > 0) {
                    cb(false, {}, gen == m_sessionGen ? QStringLiteral("upload_timeout") : QStringLiteral("not_logged_in"), -1);
                }
            });
        };
        if (kind == UploadKind::Voice) {
            awaitFileDone(fileId, [this, gen, cb, totalSize, ttl, sendClientId, isGroup, threadId](const QJsonObject& fileData) {
                if (gen != m_sessionGen) {
                    cb(false, {}, QStringLiteral("not_logged_in"), -1);
                    return;
                }
                const QString aac = fileData.value("aac").toString();
                const QString amr = fileData.value("amr").toString();
                const QString voiceUrl = !amr.isEmpty() ? amr : !aac.isEmpty() ? aac
                                                             : fileData.value("url").toString();
                if (voiceUrl.isEmpty()) {
                    cb(false, {}, QStringLiteral("upload_rejected"), -1);
                    return;
                }
                const QJsonObject info{{"voiceUrl", voiceUrl},
                                       {"m4aUrl", !aac.isEmpty() ? aac : voiceUrl},
                                       {"fileSize", totalSize}};
                QJsonObject send{
                    {"ttl", ttl},
                    {"zsource", -1},
                    {"msgType", 3},
                    {"clientId", sendClientId.isEmpty() ? QString::number(QDateTime::currentMSecsSinceEpoch())
                                                        : sendClientId},
                    {"msgInfo", compactJson(info)},
                    {"imei", m_imei},
                };
                if (isGroup) {
                    send["grid"] = threadId;
                    send["visibility"] = 0;
                } else {
                    send["toId"] = threadId;
                }
                apiPost("file", QString("/api/%1/forward?").arg(isGroup ? "group" : "message"),
                        send, cb, {{"nretry", "0"}});
            });
            return;
        }
        awaitFileDone(fileId, [this, gen, cb, fileId, checksum, fileName, totalSize, res, ttl, isGroup, threadId](const QJsonObject& fileData) {
            if (gen != m_sessionGen) {
                cb(false, {}, QStringLiteral("not_logged_in"), -1);
                return;
            }
            const QString fileUrl = fileData.value("url").toString();
            QJsonObject send{
                {"fileId", fileId},
                {"checksum", checksum},
                {"checksumSha", ""},
                {"extention", QFileInfo(fileName).suffix()},
                {"totalSize", totalSize},
                {"fileName", fileName},
                {"clientId", res.value("clientFileId")},
                {"fType", 1},
                {"fileCount", 0},
                {"fdata", "{}"},
                {"fileUrl", fileUrl},
                {"zsource", -1},
                {"ttl", ttl},
            };
            send[isGroup ? "grid" : "toid"] = threadId;
            apiPost("file", QString("/api/%1/asyncfile/msg?").arg(isGroup ? "group" : "message"),
                    send, cb, {{"nretry", "0"}});
        });
    };
    m_uploadJobs.append(job);
    pumpUpload(job);
}

void ZaloSession::pumpUpload(const std::shared_ptr<UploadJob>& job) {
    while (!job->over && job->nextChunk < job->totalChunk) {
        const bool last = job->nextChunk + 1 == job->totalChunk;
        if (job->inFlight > 0 && (last || job->reading || m_chunksInFlight >= kMaxParallelChunks)) return;
        readUploadChunk(job, job->nextChunk++);
    }
}

void ZaloSession::readUploadChunk(const std::shared_ptr<UploadJob>& job, int index) {
    ++job->inFlight;
    ++m_chunksInFlight;
    job->reading = true;
    QPointer<ZaloSession> self(this);
    QThreadPool::globalInstance()->start([self, job, index]() {
        QByteArray chunk;
        if (job->source->seek(qint64(index) * job->chunkSize)) chunk = job->source->read(job->chunkSize);
        if (job->hashed && !chunk.isEmpty()) job->md5.addData(chunk);
        QObject* app = QCoreApplication::instance();
        if (!app) return;
        QMetaObject::invokeMethod(
            app,
            [self, job, index, chunk]() {
                if (!self) return;
                job->reading = false;
                if (job->over || job->gen != self->m_sessionGen || chunk.isEmpty()) {
                    self->releaseUploadChunk(job);
                    self->failUpload(job, job->gen != self->m_sessionGen ? QStringLiteral("not_logged_in")
                                                                         : QStringLiteral("file_unreadable"), -1);
                    return;
                }
                self->postUploadChunk(job, index, chunk);
                self->pumpUpload(job);
            },
            Qt::QueuedConnection);
    });
}

void ZaloSession::postUploadChunk(const std::shared_ptr<UploadJob>& job, int index, const QByteArray& chunk) {
    QJsonObject params = job->params;
    params["chunkId"] = index + 1;
    const QString encrypted = ZaloCrypto::encodeAES(QByteArrayView(m_secretKeyBytes), compactJson(params).toUtf8());
    QList<QPair<QString, QString>> query;
    if (!job->threadType.isEmpty()) query.append(qMakePair(QStringLiteral("type"), job->threadType));
    query.append(qMakePair(QStringLiteral("params"), encrypted));
    QNetworkRequest req(makeUrl(job->url, query));
    applyHeaders(req, false);
    req.setHeader(QNetworkRequest::ContentTypeHeader, QVariant());

    auto* multi = new QHttpMultiPart(QHttpMultiPart::FormDataType);
    QHttpPart part;
    part.setHeader(QNetworkRequest::ContentTypeHeader, "application/octet-stream");
    part.setHeader(QNetworkRequest::ContentDispositionHeader,
                   QStringLiteral("form-data; name=\"chunkContent\"; filename=\"%1\"")
                       .arg(sanitizeUploadFilename(job->fileName)));
    part.setBody(chunk);
    multi->append(part);

    QNetworkReply* reply = m_nam->post(req, multi);
    multi->setParent(reply);
    const qint64 size = chunk.size();
    job->sending.insert(reply, 0);
    connect(reply, &QNetworkReply::uploadProgress, this, [job, reply, size](qint64 sent, qint64) {
        const auto it = job->sending.find(reply);
        if (it == job->sending.end()) return;
        it.value() = qBound(it.value(), sent, size);
        job->report();
    });
    connect(reply, &QNetworkReply::finished, this, [this, job, reply, index, size]() {
        if (job->over || job->gen != m_sessionGen) {
            reply->deleteLater();
            job->sending.remove(reply);
            releaseUploadChunk(job);
            failUpload(job, QStringLiteral("not_logged_in"), -1);
            return;
        }
        handleApiReply(reply, [this, job, reply, index, size](bool ok, const QJsonValue& data, const QString& error, int code) {
            job->sending.remove(reply);
            releaseUploadChunk(job);
            if (job->over) return;
            if (job->gen != m_sessionGen) {
                failUpload(job, QStringLiteral("not_logged_in"), -1);
                return;
            }
            if (!ok) {
                failUpload(job, error, code);
                return;
            }
            job->sentSize += size;
            if (index + 1 < job->totalChunk) {
                job->report();
                pumpUpload(job);
                return;
            }
            job->over = true;
            m_uploadJobs.removeOne(job);
            job->source->close();
            if (job->progress) job->progress(1.0);
            job->uploaded(data.toObject(), QString::fromLatin1(job->md5.result().toHex()));
        });
    });
}

void ZaloSession::releaseUploadChunk(const std::shared_ptr<UploadJob>& job) {
    --job->inFlight;
    --m_chunksInFlight;
    const auto waiting = m_uploadJobs;
    for (const std::shared_ptr<UploadJob>& other : waiting) {
        if (other != job) pumpUpload(other);
    }
}

void ZaloSession::failUpload(const std::shared_ptr<UploadJob>& job, const QString& error, int code) {
    if (job->over) return;
    job->over = true;
    m_uploadJobs.removeOne(job);
    const QList<QNetworkReply*> replies = job->sending.keys();
    for (QNetworkReply* reply : replies) reply->abort();
    job->failed(false, {}, error, code);
}

bool ZaloSession::cancelUpload(const QString& clientId) {
    if (clientId.isEmpty()) return false;
    const auto jobs = m_uploadJobs;
    for (const std::shared_ptr<UploadJob>& job : jobs) {
        if (job->clientId != clientId) continue;
        failUpload(job, kUploadCancelled, 0);
        return true;
    }
    return false;
}

namespace {

bool avatarJpeg(const QString& path, QByteArray* jpeg, QSize* size) {
    QImageReader reader(path);
    reader.setAutoTransform(true);
    QImage image = reader.read();
    if (image.isNull()) return false;
    if (qMax(image.width(), image.height()) > 1080) image = image.scaled(1080, 1080, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    QBuffer buffer(jpeg);
    buffer.open(QIODevice::WriteOnly);
    if (!image.convertToFormat(QImage::Format_RGB888).save(&buffer, "JPEG", 90)) return false;
    *size = image.size();
    return true;
}

void avatarJpegAsync(const QString& path, std::function<void(bool, const QByteArray&, const QSize&)> done) {
    QThreadPool::globalInstance()->start([path, done = std::move(done)]() {
        const Zalos::Core::ThreadHeapRelease heapRelease;
        QByteArray jpeg;
        QSize size;
        const bool ok = avatarJpeg(path, &jpeg, &size);
        QObject* app = QCoreApplication::instance();
        if (!app) return;
        QMetaObject::invokeMethod(app, [done, ok, jpeg, size]() { done(ok, jpeg, size); }, Qt::QueuedConnection);
    });
}

}

QString ZaloSession::avatarUploadBase(bool jpegOk, const Callback& cb) {
    if (!jpegOk) {
        cb(false, {}, QStringLiteral("file_unreadable"), -1);
        return {};
    }
    const QString base = serviceUrl("file");
    if (base.isEmpty() || m_secretKey.isEmpty()) {
        cb(false, {}, QStringLiteral("not_logged_in"), -1);
        return {};
    }
    return base;
}

void ZaloSession::uploadProductPhoto(const QString& filePath, Callback cb) {
    if (serviceUrl("file").isEmpty() || m_secretKey.isEmpty()) {
        cb(false, {}, QStringLiteral("not_logged_in"), -1);
        return;
    }
    const QString clientId = QString::number(QDateTime::currentMSecsSinceEpoch());
    uploadChunks(QString(), false, filePath, QFileInfo(filePath).fileName(), UploadKind::ProductPhoto, 0, 0, {},
                 std::move(cb), clientId);
}

void ZaloSession::uploadProfileAvatar(const QString& imagePath, Callback cb) {
    QPointer<ZaloSession> self(this);
    const quint64 gen = m_sessionGen;
    avatarJpegAsync(imagePath, [self, gen, cb](bool ok, const QByteArray& jpeg, const QSize& size) {
        if (!self || gen != self->m_sessionGen) return;
        const QString base = self->avatarUploadBase(ok, cb);
        if (base.isEmpty()) return;
        const QJsonObject dims{{"width", size.width()}, {"height", size.height()}};
        QJsonObject processed = dims;
        processed["size"] = jpeg.size();
        const QJsonObject params{
            {"avatarSize", 120},
            {"clientId", QString::number(QDateTime::currentMSecsSinceEpoch())},
            {"language", "vi"},
            {"metaData", compactJson(QJsonObject{{"origin", dims}, {"processed", processed}})},
        };
        self->postMultipartFile(base + "/api/profile/upavatar", params, jpeg, cb);
    });
}

void ZaloSession::uploadGroupAvatar(const QString& groupId, const QString& imagePath, Callback cb) {
    QPointer<ZaloSession> self(this);
    const quint64 gen = m_sessionGen;
    avatarJpegAsync(imagePath, [self, gen, groupId, cb](bool ok, const QByteArray& jpeg, const QSize& size) {
        if (!self || gen != self->m_sessionGen) return;
        const QString base = self->avatarUploadBase(ok, cb);
        if (base.isEmpty()) return;
        const QJsonObject params{
            {"grid", groupId},
            {"avatarSize", 120},
            {"clientId", QString::number(QDateTime::currentMSecsSinceEpoch())},
            {"originWidth", size.width()},
            {"originHeight", size.height()},
            {"imei", self->m_imei},
        };
        self->postMultipartFile(base + "/api/group/upavatar", params, jpeg, cb);
    });
}

void ZaloSession::postMultipartFile(const QString& url, const QJsonObject& params, const QByteArray& content,
                                   Callback cb) {
    const QString encrypted = ZaloCrypto::encodeAES(QByteArrayView(m_secretKeyBytes), compactJson(params).toUtf8());
    QNetworkRequest req(makeUrl(url, {qMakePair(QStringLiteral("params"), encrypted)}));
    applyHeaders(req, false);
    req.setHeader(QNetworkRequest::ContentTypeHeader, QVariant());
    auto* multi = new QHttpMultiPart(QHttpMultiPart::FormDataType);
    QHttpPart part;
    part.setHeader(QNetworkRequest::ContentTypeHeader, "image/jpeg");
    part.setHeader(QNetworkRequest::ContentDispositionHeader, QStringLiteral("form-data; name=\"fileContent\"; filename=\"blob\""));
    part.setBody(content);
    multi->append(part);
    const quint64 gen = m_sessionGen;
    QNetworkReply* reply = m_nam->post(req, multi);
    multi->setParent(reply);
    connect(reply, &QNetworkReply::finished, this, [this, reply, gen, cb]() {
        if (gen != m_sessionGen) {
            reply->deleteLater();
            return;
        }
        handleApiReply(reply, cb);
    });
}

}
