// SPDX-License-Identifier: MIT
#pragma once

#include "call_wire.h"

#include <QByteArray>
#include <QJsonObject>
#include <QList>
#include <QObject>
#include <QPointer>
#include <QString>
#include <QTemporaryFile>

#include <functional>
#include <memory>

class QProcess;
class QThread;
class QLibrary;
class QTcpServer;
class QTcpSocket;

namespace Zalos::Core::Call {

class CallEngineProcess : public QObject {
    Q_OBJECT

public:
    struct Callbacks {
        std::function<void(const QJsonObject& frame)> onEngineFrame;
        std::function<void(const QByteArray& bytes)> onUiBytes;
        std::function<void()> onUiAuthed;
        std::function<void()> onProcessFinished;
        std::function<void()> onStartFailed;
    };

    explicit CallEngineProcess(QObject* parent = nullptr);
    ~CallEngineProcess() override;

    void setEnginePath(const QString& path) { m_enginePath = path; }

    bool ensureKeyFile();
    bool start(const Callbacks& callbacks);
    void stop();
    void drainRetiring();

    bool isRunning() const {
#ifdef ZALOS_PLATFORM_ANDROID
        return m_engineThread != nullptr;
#else
        return m_process != nullptr;
#endif
    }
    bool hasRetiring() const { return !m_retiringEngines.isEmpty(); }
    bool isEngineReady() const { return m_engineReady; }
    void setEngineReady(bool ready) { m_engineReady = ready; }
    quint64 gen() const { return m_engineGen; }
    int pendingCount() const { return int(m_pending.size()); }

    bool deferUntilRetired(std::function<void()> startFn);
    void clearQueuedStart() { m_queuedStart = nullptr; }

    void sendToEngine(const QJsonObject& frame);
    void prependPending(const QJsonObject& frame);
    void flushPending();
    void flushSend();

    bool isUiOpen() const;
    bool isSendOpen() const;
    qint64 uiBytesToWrite() const;
    void sendUi(const QJsonObject& action);
    void writeRawUi(const QByteArray& head, const QByteArray& data);

private:
    void retireEngine(QProcess* p);
    void runQueuedStart();

    QString m_enginePath;
    QString m_keyFilePath;
    QByteArray m_key;
    std::unique_ptr<QTemporaryFile> m_keyFile;
    QString m_token;
    QString m_uiToken;

    QProcess* m_process{nullptr};
#ifdef ZALOS_PLATFORM_ANDROID
    // The engine is embedded (dlopen + worker thread) so it can run inside
    // the APK without exec'ing a second Qt-for-Android process.
    QThread* m_engineThread{nullptr};
    QLibrary* m_engineLib{nullptr};
    void (*m_engineQuitFn)(){nullptr};
#endif
    QTcpServer* m_recvServer{nullptr};
    QTcpServer* m_sendServer{nullptr};
    QTcpServer* m_uiServer{nullptr};
    QPointer<QTcpSocket> m_recvSocket;
    QPointer<QTcpSocket> m_sendSocket;
    QPointer<QTcpSocket> m_uiSocket;
    QByteArray m_recvBuffer;
    CallWire::FrameChunks m_chunks;
    bool m_engineReady{false};
    QList<QJsonObject> m_pending;
    quint64 m_engineGen{0};
    QList<QProcess*> m_retiringEngines;
    std::function<void()> m_queuedStart;
};

}
