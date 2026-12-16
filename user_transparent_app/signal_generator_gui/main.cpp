#include "mainwindow.hpp"
#include "siggen_worker.hpp"

#include <QApplication>
#include <QCommandLineParser>
#include <QTimer>

int main(int argc, char *argv[])
{
    QApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("signal_generator_gui"));
    app.setApplicationVersion(QStringLiteral("1.0.0"));
    app.setOrganizationName(QStringLiteral("OmniPy"));

    qRegisterMetaType<ChannelGenConfig>("ChannelGenConfig");
    qRegisterMetaType<ChannelStats>("ChannelStats");
    qRegisterMetaType<ScopeCaptureFrame>("ScopeCaptureFrame");
    qRegisterMetaType<LoopbackTestReport>("LoopbackTestReport");

    QCommandLineParser parser;
    parser.setApplicationDescription(
        QStringLiteral("OmniPy STM32F429 Dual-Channel Signal Generator & Live ADC Oscilloscope GUI"));
    parser.addHelpOption();
    parser.addVersionOption();

    QCommandLineOption optConnect(QStringLiteral("connect"),
                                  QStringLiteral("Auto-connect to board URI (e.g. zudp://192.168.0.8:15555)"),
                                  QStringLiteral("uri"));
    QCommandLineOption optPreset(QStringLiteral("preset"),
                                 QStringLiteral("Apply dual-channel preset on connect: sine-square | quad | lissajous | ecg | dc"),
                                 QStringLiteral("name"));
    QCommandLineOption optLoopback(QStringLiteral("verify-loopback"),
                                   QStringLiteral("Run automated DAC0->ADC0 & DAC1->ADC1 loopback self-test on connect"));
    QCommandLineOption optExitDone(QStringLiteral("exit-on-done"),
                                   QStringLiteral("Exit cleanly after --verify-loopback completes (exit 0 on PASS)"));
    QCommandLineOption optShot(QStringLiteral("screenshot"),
                               QStringLiteral("Save GUI window PNG screenshot after live waveform capture"),
                               QStringLiteral("file.png"));
    QCommandLineOption optDark(QStringLiteral("dark"),
                               QStringLiteral("Launch with Dark Theme (Light Theme is default)"));
    QCommandLineOption optSmoke(QStringLiteral("smoke-test"),
                                QStringLiteral("Initialize GUI, verify widgets, and exit cleanly"));

    parser.addOption(optConnect);
    parser.addOption(optPreset);
    parser.addOption(optLoopback);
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
    if (parser.isSet(optPreset)) {
        win.setInitialPreset(parser.value(optPreset));
    }
    if (parser.isSet(optLoopback)) {
        win.setAutoLoopbackTest(true, parser.isSet(optExitDone));
    }
    if (parser.isSet(optShot)) {
        win.setScreenshotPath(parser.value(optShot));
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
