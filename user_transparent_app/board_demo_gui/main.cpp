#include "mainwindow.hpp"
#include "dance_worker.hpp"

#include <QApplication>
#include <QCommandLineParser>
#include <QTimer>

static int parseDancePattern(const QString &name)
{
    const QString k = name.trimmed().toLower();
    if (k == QStringLiteral("knight")) return DANCE_KNIGHT_RIDER;
    if (k == QStringLiteral("binary")) return DANCE_BINARY_COUNTER;
    if (k == QStringLiteral("wave"))   return DANCE_CENTER_WAVE;
    if (k == QStringLiteral("strobe")) return DANCE_PARTY_STROBE;
    if (k == QStringLiteral("sos"))    return DANCE_SOS_BEACON;
    return DANCE_GRAND_SYMPHONY;
}

int main(int argc, char *argv[])
{
    QApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("board_demo_gui"));
    app.setApplicationVersion(QStringLiteral("1.0.0"));
    app.setOrganizationName(QStringLiteral("OmniPy"));

    qRegisterMetaType<BoardIoState>("BoardIoState");

    QCommandLineParser parser;
    parser.setApplicationDescription(
        QStringLiteral("OmniPy Board Dance & I/O Showcase GUI — LEDs (L2..L7), Relay K1 & Buzzer"));
    parser.addHelpOption();
    parser.addVersionOption();

    QCommandLineOption optConnect(QStringLiteral("connect"),
                                  QStringLiteral("Auto-connect URI (e.g. zudp://192.168.0.8:15555)"),
                                  QStringLiteral("uri"));
    QCommandLineOption optDance(QStringLiteral("dance"),
                                QStringLiteral("Start dance pattern on connect: grand | knight | binary | wave | strobe | sos"),
                                QStringLiteral("pattern"));
    QCommandLineOption optSteps(QStringLiteral("steps"),
                                QStringLiteral("Stop dance after N steps (0 = continuous)"),
                                QStringLiteral("n"), QStringLiteral("0"));
    QCommandLineOption optExitDone(QStringLiteral("exit-on-done"),
                                   QStringLiteral("Exit cleanly after --steps completes"));
    QCommandLineOption optShot(QStringLiteral("screenshot"),
                               QStringLiteral("Save GUI window PNG screenshot during dance"),
                               QStringLiteral("file.png"));
    QCommandLineOption optDark(QStringLiteral("dark"),
                               QStringLiteral("Start in Dark Theme (Light Theme is default)"));
    QCommandLineOption optSmoke(QStringLiteral("smoke-test"),
                                QStringLiteral("Initialize GUI widgets and exit cleanly"));

    parser.addOption(optConnect);
    parser.addOption(optDance);
    parser.addOption(optSteps);
    parser.addOption(optExitDone);
    parser.addOption(optShot);
    parser.addOption(optDark);
    parser.addOption(optSmoke);
    parser.process(app);

    const bool isSmoke = parser.isSet(optSmoke);
    MainWindow win(!isSmoke);
    if (parser.isSet(optDark)) {
        win.setThemeOverride(true);
    }
    if (parser.isSet(optShot)) {
        win.setScreenshotPath(parser.value(optShot));
    }
    if (parser.isSet(optDance)) {
        win.setAutoDance(parseDancePattern(parser.value(optDance)),
                         parser.value(optSteps).toInt(),
                         parser.isSet(optExitDone));
    }

    win.show();

    if (parser.isSet(optConnect)) {
        win.connectUri(parser.value(optConnect));
    }

    if (isSmoke) {
        QTimer::singleShot(300, &app, &QApplication::quit);
    }

    const int rc = app.exec();
    return (rc == 0) ? win.lastExitCode() : rc;
}
