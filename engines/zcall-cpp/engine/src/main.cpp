// SPDX-License-Identifier: BSD-3-Clause
#include "call_ui.h"
#include "call_window.h"
#include "engine_core.h"
#include "ipc_link.h"
#include "log.h"
#include "stub_media.h"
#include "ui_client.h"
#include "zrtc_media.h"

#include <QCoreApplication>
#include <QDir>
#include <QEventLoop>
#include <QMetaObject>
#include <QSocketNotifier>
#include <QStringList>
#include <QTimer>

#include <csignal>
#include <cstdio>
#include <fcntl.h>
#include <memory>
#ifdef __linux__
#include <sys/prctl.h>
#endif
#include <unistd.h>

using namespace zcall;

namespace {

int g_sigFd[2]{-1, -1};

void handleExitSignal(int) {
    if (g_sigFd[1] < 0) return;
    const char b = 1;
    const ssize_t ignored = ::write(g_sigFd[1], &b, 1);
    (void)ignored;
}

// The event loop of the running engine; zcall_engine_quit() pokes it from
// any thread when the engine is embedded in a host process (Android).
QEventLoop* g_engineLoop = nullptr;

}

namespace zcall {

// Runs the engine until its IPC link closes or quit is requested. When
// embedded (Android) there is no QCoreApplication of our own — the host has
// one — and the loop pumps on the calling thread.
int runEngine(const QStringList& rawArgs, bool inProcess) {
    const QStringList args = rawArgs;
    auto has = [&args](const QString& name) { return args.contains(QStringLiteral("--") + name); };
    auto opt = [&args](const QString& name, const QString& fallback) {
        const int i = args.indexOf(QStringLiteral("--") + name);
        return i >= 0 && i + 1 < args.size() ? args.at(i + 1) : fallback;
    };

    auto secret = [&opt, inProcess](const char* env, const QString& name) {
        QString value = qEnvironmentVariable(env);
        if (!inProcess) qunsetenv(env);
        return value.isEmpty() ? opt(name, QString()) : value;
    };
    const QString token = secret("ZCALL_TOKEN", QStringLiteral("token"));
    const QString uiToken = secret("ZCALL_UI_TOKEN", QStringLiteral("ui-token"));
    if (token.isEmpty()) {
        std::fputs("need ZCALL_TOKEN or --token <TK>\n", stderr);
        return 2;
    }
    const QString keyFile = opt(QStringLiteral("key-file"), QString());
    if (keyFile.isEmpty()) {
        std::fputs("need --key-file <PATH> (base64 transport key written by zalos)\n", stderr);
        return 2;
    }
    const quint16 recvPort = quint16(opt(QStringLiteral("recv"), QStringLiteral("29631")).toUInt());
    const quint16 sendPort = quint16(opt(QStringLiteral("send"), QStringLiteral("29632")).toUInt());
    const QString mediaMode = opt(QStringLiteral("media"), QStringLiteral("zrtc"));
    const bool sendUdp = has(QStringLiteral("send-udp"));
    const bool verbose = has(QStringLiteral("verbose")) || !qEnvironmentVariable("ZCALL_VERBOSE").isEmpty();
    const bool group = has(QStringLiteral("group"));

    QString keyError;
    const auto key = loadKey(keyFile, &keyError);
    if (!key) {
        std::fprintf(stderr, "%s\n", qPrintable(keyError));
        return 1;
    }

    const QString logDir = opt(QStringLiteral("log-dir"), QString());
    if (!logDir.isEmpty()) {
        Log::openFile(logDir);
    } else {
        Log::setSink(nullptr);
    }
    zlog(QStringLiteral("start: media=%1 sendUdp=%2 group=%3 ports %4/%5 inProcess=%6")
             .arg(mediaMode)
             .arg(sendUdp ? QStringLiteral("true") : QStringLiteral("false"))
             .arg(group ? QStringLiteral("true") : QStringLiteral("false"))
             .arg(recvPort)
             .arg(sendPort)
             .arg(inProcess ? QStringLiteral("true") : QStringLiteral("false")));

    std::unique_ptr<CallUi> ui;
    if (has(QStringLiteral("no-window"))) {
        ui = std::make_unique<HeadlessUi>();
    } else {
        const quint16 uiPort = quint16(opt(QStringLiteral("ui-port"), QStringLiteral("0")).toUInt());
        if (uiPort && !uiToken.isEmpty()) ui = std::make_unique<ElectronCallUi>(uiPort, uiToken);
        else ui = std::make_unique<CallWindow>();
    }

    std::unique_ptr<MediaBackend> media;
    if (mediaMode == QLatin1String("stub")) media = std::make_unique<StubMedia>();
    else media = std::make_unique<ZrtcMedia>(sendUdp);

    IpcLink* ipcPtr = nullptr;
    EngineCore core([&ipcPtr](const QJsonObject& frame) {
        if (ipcPtr) ipcPtr->emitFrame(frame);
    }, media.get(), ui.get(), group);

    IpcLink::Ports ports;
    ports.recv = recvPort;
    ports.send = sendPort;
    ports.token = token;
    ports.key = *key;
    ports.verbose = verbose;
    IpcLink ipc(ports);
    ipcPtr = &ipc;
    ipc.setOnFrame([&core](const QJsonObject& f) { core.onZaloFrame(f); });
    ipc.setOnReady([&core] { core.start(); });

    QEventLoop loop;
    g_engineLoop = &loop;
    ipc.setOnClosed([&core, &loop](const QString&) {
        core.hangup(QStringLiteral("engine-exit"));
        QTimer::singleShot(300, &loop, [&] { loop.quit(); });
    });
    ipc.connectAll();

    QSocketNotifier* sigNotifier = nullptr;
    if (!inProcess) {
#ifdef __linux__
        const bool pipeOk = ::pipe2(g_sigFd, O_NONBLOCK | O_CLOEXEC) == 0;
#else
        const bool pipeOk = ::pipe(g_sigFd) == 0;
        if (pipeOk) {
            ::fcntl(g_sigFd[0], F_SETFL, O_NONBLOCK);
            ::fcntl(g_sigFd[1], F_SETFL, O_NONBLOCK);
        }
#endif
        if (pipeOk) {
            std::signal(SIGINT, handleExitSignal);
            std::signal(SIGTERM, handleExitSignal);
            sigNotifier = new QSocketNotifier(g_sigFd[0], QSocketNotifier::Read, &loop);
            QObject::connect(sigNotifier, &QSocketNotifier::activated, &loop, [&core, &loop, sigNotifier]() {
                sigNotifier->setEnabled(false);
                char buf[32];
                while (::read(g_sigFd[0], buf, sizeof(buf)) > 0) {}
                core.hangup(QStringLiteral("engine-exit"));
                QTimer::singleShot(250, &loop, [&] { loop.quit(); });
            });
        }
    }

    const int code = loop.exec();
    g_engineLoop = nullptr;
    ipcPtr = nullptr;
    if (g_sigFd[0] >= 0) ::close(g_sigFd[0]);
    if (g_sigFd[1] >= 0) ::close(g_sigFd[1]);
    g_sigFd[0] = g_sigFd[1] = -1;
    return code;
}

} // namespace zcall

#ifndef ZCALL_INPROCESS
int main(int argc, char** argv) {
#ifdef __linux__
    ::prctl(PR_SET_PDEATHSIG, SIGTERM);
#endif
    QCoreApplication app(argc, argv);
    return zcall::runEngine(app.arguments().mid(1), false);
}
#else
// Android: the engine is embedded in the host process (a standalone exec'd
// Qt-for-Android binary cannot initialize — QtCore's JNI integration needs a
// JVM). The host dlopens libzalos-call.so and runs the entry on a thread.
extern "C" __attribute__((visibility("default")))
int zcall_engine_main(int argc, char** argv) {
    QStringList args;
    args.reserve(argc);
    for (int i = 1; i < argc; ++i) args << QString::fromLocal8Bit(argv[i]);
    return zcall::runEngine(args, true);
}

extern "C" __attribute__((visibility("default")))
void zcall_engine_quit() {
    if (!g_engineLoop) return;
    QMetaObject::invokeMethod(g_engineLoop, "quit", Qt::QueuedConnection);
}
#endif
