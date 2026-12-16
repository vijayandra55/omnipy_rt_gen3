#include "mainwindow.hpp"
#include "worker.hpp"

#include <QApplication>
#include <QCommandLineParser>
#include <QTimer>

int main(int argc, char *argv[])
{
    QApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("omni_jtag_programmer_gui"));
    app.setApplicationVersion(QStringLiteral("1.0.0"));
    app.setOrganizationName(QStringLiteral("OmniPy"));

    qRegisterMetaType<omni_vault_info_t>("omni_vault_info_t");
    qRegisterMetaType<omni_vault_entry_t>("omni_vault_entry_t");
    qRegisterMetaType<QVector<omni_vault_entry_t>>("QVector<omni_vault_entry_t>");
    qRegisterMetaType<omni_wire_jtag_prog_t>("omni_wire_jtag_prog_t");
    qRegisterMetaType<VaultUploadRequest>("VaultUploadRequest");
    qRegisterMetaType<TargetProgramRequest>("TargetProgramRequest");

    QCommandLineParser parser;
    parser.setApplicationDescription(QStringLiteral("OmniPy JTAG / SWD Mass Programmer & W25Q128 SPI Flash Vault GUI"));
    parser.addHelpOption();
    parser.addVersionOption();

#if defined(_WIN32) || defined(WIN32)
    QCommandLineOption optConnect(QStringLiteral("connect"),
                                  QStringLiteral("Auto-connect URI (e.g. serial://COM3 or zudp://127.0.0.1:15555)"),
                                  QStringLiteral("uri"));
#elif defined(__linux__) || defined(LINUX) || defined(__unix__) || defined(__APPLE__)
    QCommandLineOption optConnect(QStringLiteral("connect"),
                                  QStringLiteral("Auto-connect URI (e.g. serial:///dev/ttyACM0 or zudp://127.0.0.1:15555)"),
                                  QStringLiteral("uri"));
#else
#error "Unsupported platform: define WIN32 or LINUX"
#endif
    QCommandLineOption optLoad(QStringLiteral("load"),
                               QStringLiteral("Preload a .hex/.bin/.elf/.srec firmware file"),
                               QStringLiteral("file"));
    QCommandLineOption optSmoke(QStringLiteral("smoke-test"),
                                QStringLiteral("Initialize UI, run preload checks, and exit cleanly (for CI/offscreen testing)"));
    parser.addOption(optConnect);
    parser.addOption(optLoad);
    parser.addOption(optSmoke);
    parser.process(app);

    MainWindow win;
    win.show();

    if (parser.isSet(optLoad)) {
        if (!win.loadFirmwareFile(parser.value(optLoad))) {
            if (parser.isSet(optSmoke)) {
                return 2;
            }
        }
    }

    if (parser.isSet(optConnect)) {
        win.connectUri(parser.value(optConnect));
    }

    if (parser.isSet(optSmoke)) {
        QTimer::singleShot(parser.isSet(optConnect) ? 1200 : 250, &app, &QApplication::quit);
    }

    return app.exec();
}
