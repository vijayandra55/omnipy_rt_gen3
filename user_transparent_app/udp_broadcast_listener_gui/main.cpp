#include "mainwindow.hpp"
#include "board_io_worker.hpp"
#include "listener_worker.hpp"

#include <QApplication>
#include <QCommandLineParser>
#include <QTimer>

int main(int argc, char *argv[])
{
    QApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("udp_broadcast_listener_gui"));
    app.setApplicationVersion(QStringLiteral("1.0.0"));
    app.setOrganizationName(QStringLiteral("OmniPy"));

    qRegisterMetaType<BroadcastPacketEvent>("BroadcastPacketEvent");
    qRegisterMetaType<BoardIoStatus>("BoardIoStatus");

    QCommandLineParser parser;
    parser.setApplicationDescription(
        QStringLiteral("OmniPy UDP Broadcast Listener GUI — Receives broadcast packets, populates a deduplicated combo list, and glows LEDs/Relay K1 on the selected board"));
    parser.addHelpOption();
    parser.addVersionOption();

    QCommandLineOption optBind(QStringLiteral("bind"),
                               QStringLiteral("IPv4 bind address (default: 0.0.0.0)"),
                               QStringLiteral("ip"),
                               QStringLiteral("0.0.0.0"));
    QCommandLineOption optPort(QStringLiteral("port"),
                               QStringLiteral("UDP broadcast port to listen on (default: 15556)"),
                               QStringLiteral("port"),
                               QString::number(OMNI_UDP_DEFAULT_BROADCAST_PORT));
    QCommandLineOption optCtrlPort(QStringLiteral("ctrl-port"),
                                   QStringLiteral("Z-Protocol control port for board LED/Relay identify (default: 15555)"),
                                   QStringLiteral("port"),
                                   QString::number(OMNI_Z_DEFAULT_PORT));
    QCommandLineOption optNoAutoGlow(QStringLiteral("no-auto-glow"),
                                     QStringLiteral("Do not automatically glow LEDs/Relay K1 when selecting a board"));
    QCommandLineOption optNoAutoStart(QStringLiteral("no-auto-start"),
                                      QStringLiteral("Do not automatically start listening on startup"));
    QCommandLineOption optDark(QStringLiteral("dark"),
                               QStringLiteral("Start in Dark Theme (Light Theme is default)"));
    QCommandLineOption optShot(QStringLiteral("screenshot"),
                               QStringLiteral("Save GUI window PNG screenshot after first packet arrives"),
                               QStringLiteral("file.png"));
    QCommandLineOption optSmoke(QStringLiteral("smoke-test"),
                                QStringLiteral("Initialize GUI, verify listener & combo box, and exit cleanly"));

    parser.addOption(optBind);
    parser.addOption(optPort);
    parser.addOption(optCtrlPort);
    parser.addOption(optNoAutoGlow);
    parser.addOption(optNoAutoStart);
    parser.addOption(optDark);
    parser.addOption(optShot);
    parser.addOption(optSmoke);
    parser.process(app);

    const bool isSmoke = parser.isSet(optSmoke);
    MainWindow win(!isSmoke);

    if (parser.isSet(optBind) || parser.isSet(optPort)) {
        bool ok = false;
        const int parsedPort = parser.value(optPort).toInt(&ok);
        const quint16 port = (ok && parsedPort >= 1 && parsedPort <= 65535)
                                 ? static_cast<quint16>(parsedPort)
                                 : OMNI_UDP_DEFAULT_BROADCAST_PORT;
        win.configureListener(parser.value(optBind), port, true);
    }

    if (parser.isSet(optCtrlPort) || parser.isSet(optNoAutoGlow)) {
        bool ok = false;
        const int parsedCtrl = parser.value(optCtrlPort).toInt(&ok);
        const quint16 ctrlPort = (ok && parsedCtrl >= 1 && parsedCtrl <= 65535)
                                     ? static_cast<quint16>(parsedCtrl)
                                     : static_cast<quint16>(OMNI_Z_DEFAULT_PORT);
        win.configureBoardControl(ctrlPort, !parser.isSet(optNoAutoGlow));
    }

    if (parser.isSet(optDark)) {
        win.setThemeOverride(true);
    }
    if (parser.isSet(optShot)) {
        win.setScreenshotPath(parser.value(optShot));
    }

    win.show();

    if (!parser.isSet(optNoAutoStart)) {
        win.startListeningNow();
    }

    if (isSmoke) {
        QTimer::singleShot(350, &app, &QApplication::quit);
    }

    const int rc = app.exec();
    return (rc == 0) ? win.lastExitCode() : rc;
}
