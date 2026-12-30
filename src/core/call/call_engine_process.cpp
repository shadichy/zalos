// SPDX-License-Identifier: MIT
#include "call_engine_process.h"

#include <QDir>
#include <QLibrary>
#include <QJsonDocument>
#include <QProcess>
#include <QRandomGenerator>
#include <QStandardPaths>
#include <QThread>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTimer>
#include <QUuid>
#ifdef ZALOS_PLATFORM_ANDROID
#include "platform/android/android_platform.h"
#endif

#include <utility>

namespace Zalos::Core::Call {

namespace {

QString randomToken() {
    return "zcall-" + QUuid::createUuid().toString(QUuid::Id128);
}

}

CallEngineProcess::CallEngineProcess(QObject* parent) : QObject(parent) {}

CallEngineProcess::~CallEngineProcess() {
    m_queuedStart = nullptr;
    stop();
    drainRetiring();
}

void CallEngineProcess::drainRetiring() {
    const QList<QProcess*> retiring = m_retiringEngines;
    for (QProcess* p : retiring) {
        if (p->state() != QProcess::NotRunning && !p->waitForFinished(1500)) {
            p->kill();
            p->waitForFinished(500);
        }
        p->disconnect();
    }
}

bool CallEngineProcess::ensureKeyFile() {
    if (m_keyFile && m_key.size() == 16) return true;
    QByteArray key(16, '\0');
    QRandomGenerator::system()->generate(reinterpret_cast<quint32*>(key.data()),
                                         reinterpret_cast<quint32*>(key.data() + key.size()));
    const QString dir = QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation);
    m_keyFile = std::make_unique<QTemporaryFile>((dir.isEmpty() ? QDir::tempPath() : dir)
                                                 + "/zalos-callv2-XXXXXX.key");
    if (CallWire::writeKeyFile(m_keyFile.get(), key)) {
        m_key = key;
        m_keyFilePath = m_keyFile->fileName();
        return true;
    }
    m_keyFile.reset();
    m_key.clear();
    m_keyFilePath.clear();
    return false;
}

bool CallEngineProcess::start(const Callbacks& callbacks) {
    m_token = randomToken();
    m_uiToken = randomToken();
    m_engineReady = false;
    m_recvBuffer.clear();
    m_chunks.clear();

    m_recvServer = new QTcpServer(this);
    m_sendServer = new QTcpServer(this);
    m_uiServer = new QTcpServer(this);
    if (!m_recvServer->listen(QHostAddress::LocalHost) || !m_sendServer->listen(QHostAddress::LocalHost)
        || !m_uiServer->listen(QHostAddress::LocalHost)) {
        stop();
        return false;
    }

    const quint64 gen = ++m_engineGen;
    const QPointer<CallEngineProcess> self(this);
    auto acceptOn = [this, self, gen, callbacks](QTcpServer* server, int role) {
        connect(server, &QTcpServer::newConnection, this, [this, self, gen, server, role, callbacks]() {
            if (!self || gen != m_engineGen) return;
            while (QTcpSocket* sock = server->nextPendingConnection()) {
                auto pending = std::make_shared<QByteArray>();
                connect(sock, &QTcpSocket::readyRead, this, [this, self, gen, sock, pending, role, callbacks]() {
                    if (!self || gen != m_engineGen) return;
                    QByteArray uiChunk;
                    if (!sock->property("authed").toBool()) {
                        pending->append(sock->readAll());
                        if (pending->size() > 4096) {
                            sock->abort();
                            return;
                        }
                        const int nl = pending->indexOf('\n');
                        if (nl < 0) return;
                        const QByteArray tok = pending->left(nl);
                        const QByteArray rest = pending->mid(nl + 1);
                        const QByteArray expected = (role == 2 ? m_uiToken : m_token).toLatin1();
                        const QPointer<QTcpSocket>& bound = role == 0 ? m_recvSocket : role == 1 ? m_sendSocket : m_uiSocket;
                        if (!CallWire::tokenMatches(tok, expected)
                            || (bound && bound != sock && bound->state() == QAbstractSocket::ConnectedState)) {
                            sock->abort();
                            return;
                        }
                        sock->setProperty("authed", true);
                        if (role == 0) {
                            m_recvSocket = sock;
                            m_recvBuffer = rest;
                        } else if (role == 1) {
                            m_sendSocket = sock;
                            flushPending();
                        } else {
                            m_uiSocket = sock;
                            uiChunk = rest;
                            if (callbacks.onUiAuthed) callbacks.onUiAuthed();
                        }
                    } else if (role == 0) {
                        m_recvBuffer += sock->readAll();
                    } else if (role == 2) {
                        const qint64 incoming = sock->bytesAvailable();
                        uiChunk.resize(incoming);
                        uiChunk.resize(sock->read(uiChunk.data(), incoming));
                    } else {
                        sock->readAll();
                    }
                    if (role == 0) {
                        for (const QJsonObject& f : CallWire::decodeFrames(m_recvBuffer, m_key, &m_chunks)) {
                            if (!self || gen != m_engineGen) return;
                            if (callbacks.onEngineFrame) callbacks.onEngineFrame(f);
                        }
                    } else if (role == 2 && !uiChunk.isEmpty()) {
                        if (callbacks.onUiBytes) callbacks.onUiBytes(uiChunk);
                    }
                });
                connect(sock, &QTcpSocket::disconnected, sock, [sock]() {
                    sock->deleteLater();
                });
            }
        });
    };
    acceptOn(m_recvServer, 0);
    acceptOn(m_sendServer, 1);
    acceptOn(m_uiServer, 2);

#ifdef ZALOS_PLATFORM_ANDROID
    // The engine is embedded (see engines/zcall-cpp/engine/src/main.cpp): a
    // standalone exec'd Qt-for-Android binary cannot initialize because
    // QtCore's JNI integration requires a JVM. dlopen the engine and run its
    // entry on a dedicated thread; IPC stays on the localhost sockets.
    if (!m_engineLib) {
        m_engineLib = new QLibrary(Platform::Android::nativeLibraryDir() + QStringLiteral("/libzalos-call.so"), this);
    }
    if (!m_engineLib->load()) {
        qWarning() << "CallEngineProcess: cannot load engine lib" << m_engineLib->errorString();
        stop();
        if (callbacks.onStartFailed) callbacks.onStartFailed();
        return false;
    }
    using EngineEntry = int (*)(int, char**);
    const auto entry = reinterpret_cast<EngineEntry>(m_engineLib->resolve("zcall_engine_main"));
    m_engineQuitFn = reinterpret_cast<void (*)()>(m_engineLib->resolve("zcall_engine_quit"));
    if (!entry || !m_engineQuitFn) {
        qWarning() << "CallEngineProcess: engine entry symbols missing";
        stop();
        if (callbacks.onStartFailed) callbacks.onStartFailed();
        return false;
    }
    qputenv("ZCALL_LIB_DIR", Platform::Android::nativeLibraryDir().toLocal8Bit());
    qputenv("ZCALL_RECORD_DIR", CallWire::recordingFolder().toLocal8Bit());
    QStringList args = CallWire::engineArguments(m_recvServer->serverPort(), m_sendServer->serverPort(),
                                                m_uiServer->serverPort(), m_keyFilePath);
    args << QStringLiteral("--token") << m_token << QStringLiteral("--ui-token") << m_uiToken;
    auto* thread = QThread::create([entry, args]() {
        std::vector<std::string> storage;
        storage.push_back("zalos-call");
        for (const QString& a : args) storage.push_back(a.toStdString());
        std::vector<char*> argv;
        argv.reserve(storage.size());
        for (auto& arg : storage) argv.push_back(arg.data());
        entry(int(argv.size()), argv.data());
    });
    m_engineThread = thread;
    connect(thread, &QThread::finished, this, [this, self, gen, thread, callbacks]() {
        if (!self || gen != m_engineGen || thread != m_engineThread) return;
        m_engineThread = nullptr;
        if (callbacks.onProcessFinished) callbacks.onProcessFinished();
    });
    thread->start();
    return true;
#else
    m_process = new QProcess(this);
    m_process->setProcessChannelMode(QProcess::ForwardedErrorChannel);
    QProcess* proc = m_process;
    connect(m_process, &QProcess::finished, this, [this, self, gen, proc, callbacks]() {
        if (!self || gen != m_engineGen || proc != m_process) return;
        if (callbacks.onProcessFinished) callbacks.onProcessFinished();
    });
    connect(m_process, &QProcess::errorOccurred, this, [this, self, gen, proc, callbacks](QProcess::ProcessError error) {
        if (error != QProcess::FailedToStart || !self || gen != m_engineGen || proc != m_process) return;
        if (callbacks.onStartFailed) callbacks.onStartFailed();
    });
    m_process->setProcessEnvironment(CallWire::engineEnvironment(QProcessEnvironment::systemEnvironment(), m_token, m_uiToken));
    m_process->start(m_enginePath, CallWire::engineArguments(m_recvServer->serverPort(), m_sendServer->serverPort(),
                                                             m_uiServer->serverPort(), m_keyFilePath));
    return true;
#endif
}

void CallEngineProcess::retireEngine(QProcess* p) {
    if (p->state() == QProcess::NotRunning) {
        p->deleteLater();
        return;
    }
    m_retiringEngines.append(p);
    connect(p, &QProcess::stateChanged, p, [this, p](QProcess::ProcessState state) {
        if (state != QProcess::NotRunning) return;
        m_retiringEngines.removeAll(p);
        p->deleteLater();
        runQueuedStart();
    });
    p->terminate();
    auto* killTimer = new QTimer(p);
    killTimer->setSingleShot(true);
    killTimer->setInterval(1500);
    connect(killTimer, &QTimer::timeout, p, [p]() {
        if (p->state() != QProcess::NotRunning) p->kill();
    });
    killTimer->start();
}

void CallEngineProcess::runQueuedStart() {
    if (!m_retiringEngines.isEmpty() || !m_queuedStart) return;
    const std::function<void()> startFn = std::exchange(m_queuedStart, nullptr);
    startFn();
}

bool CallEngineProcess::deferUntilRetired(std::function<void()> startFn) {
    if (m_retiringEngines.isEmpty()) return false;
    m_queuedStart = std::move(startFn);
    return true;
}

void CallEngineProcess::stop() {
    ++m_engineGen;
#ifdef ZALOS_PLATFORM_ANDROID
    if (m_engineThread) {
        QThread* t = m_engineThread;
        m_engineThread = nullptr;
        t->disconnect(this);
        if (m_engineQuitFn) m_engineQuitFn();
        connect(t, &QThread::finished, t, [t]() { t->deleteLater(); });
    }
#else
    if (m_process) {
        QProcess* p = m_process;
        m_process = nullptr;
        p->disconnect(this);
        retireEngine(p);
    }
#endif
    for (QPointer<QTcpSocket>* sock : {&m_recvSocket, &m_sendSocket, &m_uiSocket}) {
        if (*sock) {
            (*sock)->disconnect(this);
            (*sock)->abort();
            (*sock)->deleteLater();
            *sock = nullptr;
        }
    }
    for (QTcpServer** s : {&m_recvServer, &m_sendServer, &m_uiServer}) {
        if (*s) {
            (*s)->close();
            (*s)->deleteLater();
            *s = nullptr;
        }
    }
    m_engineReady = false;
    m_pending.clear();
    m_recvBuffer.clear();
    m_recvBuffer.squeeze();
    m_chunks.clear();
}

void CallEngineProcess::sendToEngine(const QJsonObject& frame) {
    if (!m_sendSocket || !m_engineReady) {
        m_pending.append(frame);
        return;
    }
    m_sendSocket->write(CallWire::encodeFrame(frame, m_key));
}

void CallEngineProcess::prependPending(const QJsonObject& frame) {
    m_pending.prepend(frame);
}

void CallEngineProcess::flushPending() {
    if (!m_sendSocket || !m_engineReady) return;
    const QList<QJsonObject> pending = m_pending;
    m_pending.clear();
    for (const QJsonObject& f : pending) m_sendSocket->write(CallWire::encodeFrame(f, m_key));
}

void CallEngineProcess::flushSend() {
    if (m_sendSocket) m_sendSocket->flush();
}

bool CallEngineProcess::isUiOpen() const {
    return m_uiSocket && m_uiSocket->state() == QAbstractSocket::ConnectedState;
}

bool CallEngineProcess::isSendOpen() const {
    return m_sendSocket && m_sendSocket->state() == QAbstractSocket::ConnectedState;
}

qint64 CallEngineProcess::uiBytesToWrite() const {
    return isUiOpen() ? m_uiSocket->bytesToWrite() : -1;
}

void CallEngineProcess::sendUi(const QJsonObject& action) {
    if (!isUiOpen()) return;
    m_uiSocket->write(QJsonDocument(action).toJson(QJsonDocument::Compact) + '\n');
    m_uiSocket->flush();
}

void CallEngineProcess::writeRawUi(const QByteArray& head, const QByteArray& data) {
    if (!m_uiSocket) return;
    m_uiSocket->write(head);
    m_uiSocket->write(data);
}

}
