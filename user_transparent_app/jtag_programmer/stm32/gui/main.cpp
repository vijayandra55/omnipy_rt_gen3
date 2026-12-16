#include "mainwindow.hpp"
#include "programmer_worker.hpp"

#include <QApplication>
#include <QCommandLineParser>
#include <QTimer>

int main(int argc, char *argv[])
{
    QApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("stm32_programmer_gui"));
    app.setApplicationVersion(QStringLiteral("1.0.0"));
    app.setOrganizationName(QStringLiteral("OmniPy"));

    qRegisterMetaType<stm32_prog_options_t>("stm32_prog_options_t");
    qRegisterMetaType<stm32_target_info_t>("stm32_target_info_t");
    qRegisterMetaType<stm32_progress_t>("stm32_progress_t");
    qRegisterMetaType<stm32_op_result_t>("stm32_op_result_t");

    QCommandLineParser parser;
    parser.setApplicationDescription(QStringLiteral("OmniPy STM32 JTAG / SWD End-User Programmer GUI"));
    parser.addHelpOption();
    parser.addVersionOption();

#if defined(_WIN32) || defined(WIN32)
    QCommandLineOption optConnect(QStringLiteral("connect"),
                                  QStringLiteral("Auto-connect URI (e.g. serial://COM3, zudp://192.168.0.7:15555, jlayer://127.0.0.1:15554)"),
                                  QStringLiteral("uri"));
#elif defined(__linux__) || defined(LINUX) || defined(__unix__) || defined(__APPLE__)
    QCommandLineOption optConnect(QStringLiteral("connect"),
                                  QStringLiteral("Auto-connect URI (e.g. serial:///dev/ttyACM0, zudp://192.168.0.7:15555, jlayer://127.0.0.1:15554)"),
                                  QStringLiteral("uri"));
#else
#error "Unsupported platform: define WIN32 or LINUX"
#endif

    QCommandLineOption optBackend(QStringLiteral("backend"),
                                  QStringLiteral("Backend mode: auto | fw | sjtag | swd-gpio | jlayer"),
                                  QStringLiteral("mode"),
                                  QStringLiteral("auto"));
    QCommandLineOption optLoad(QStringLiteral("load"),
                               QStringLiteral("Preload a .hex/.bin/.elf/.srec firmware file"),
                               QStringLiteral("file"));
    QCommandLineOption optFreq(QStringLiteral("freq"),
                               QStringLiteral("SWD/JTAG clock frequency (e.g. 500k, 1M, 2M)"),
                               QStringLiteral("hz"));
    QCommandLineOption optProgram(QStringLiteral("program"),
                                  QStringLiteral("Automatically start programming after connecting & probing"));
    QCommandLineOption optExitDone(QStringLiteral("exit-on-done"),
                                   QStringLiteral("Exit automatically after --program finishes (exit 0 on PASS)"));
    QCommandLineOption optLogFile(QStringLiteral("log-file"),
                                  QStringLiteral("Save GUI activity log to file on completion"),
                                  QStringLiteral("path"));
    QCommandLineOption optSmoke(QStringLiteral("smoke-test"),
                                QStringLiteral("Initialize UI, verify CLI preload/connect options, and exit cleanly"));

    parser.addOption(optConnect);
    parser.addOption(optBackend);
    parser.addOption(optLoad);
    parser.addOption(optFreq);
    parser.addOption(optProgram);
    parser.addOption(optExitDone);
    parser.addOption(optLogFile);
    parser.addOption(optSmoke);
    parser.process(app);

    bool isSmoke = parser.isSet(optSmoke);
    MainWindow win(!isSmoke);
    win.show();

    if (parser.isSet(optFreq)) {
        win.setClockFreq(parser.value(optFreq));
    }
    if (parser.isSet(optLogFile)) {
        win.setLogFilePath(parser.value(optLogFile));
    }
    if (parser.isSet(optProgram)) {
        win.setAutoProgram(true, parser.isSet(optExitDone));
    }

    if (parser.isSet(optLoad)) {
        if (!win.loadFirmwareFile(parser.value(optLoad))) {
            if (isSmoke || parser.isSet(optExitDone)) {
                return 2;
            }
        }
    }

    if (parser.isSet(optConnect)) {
        stm32_backend_t backend = STM32_BACKEND_AUTO;
        QByteArray b8 = parser.value(optBackend).toUtf8();
        (void)stm32_parse_backend(b8.constData(), &backend);
        win.connectUri(parser.value(optConnect), static_cast<int>(backend));
    }

    if (isSmoke) {
        QTimer::singleShot(parser.isSet(optConnect) ? 1000 : 250, &app, &QApplication::quit);
    }

    int rc = app.exec();
    return (rc == 0) ? win.lastExitCode() : rc;
}
