#include "mainwindow.hpp"
#include "thermal_worker.hpp"

#include <QApplication>
#include <QCommandLineParser>
#include <QTimer>

int main(int argc, char *argv[])
{
    QApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("flir_thermal_gui"));
    app.setApplicationVersion(QStringLiteral("1.0.0"));
    app.setOrganizationName(QStringLiteral("OmniPy"));

    qRegisterMetaType<ThermalFramePacket>("ThermalFramePacket");

    QCommandLineParser parser;
    parser.setApplicationDescription(
        QStringLiteral("OmniPy RT Gen3 Open-Source FLIR Lepton Live Thermal Camera (STM32 I2C1 + SPI3)"));
    parser.addHelpOption();
    parser.addVersionOption();

#if defined(_WIN32) || defined(WIN32)
    QCommandLineOption optConnect(
        QStringLiteral("connect"),
        QStringLiteral("Auto-connect target URI or IP (e.g. zudp://192.168.0.213:15555 or COM3)"),
        QStringLiteral("uri"));
#elif defined(__linux__) || defined(LINUX) || defined(__unix__) || defined(__APPLE__)
    QCommandLineOption optConnect(
        QStringLiteral("connect"),
        QStringLiteral("Auto-connect target URI or IP (e.g. zudp://192.168.0.213:15555 or /dev/ttyACM0)"),
        QStringLiteral("uri"));
#else
#error "Unsupported platform: define WIN32 or LINUX"
#endif
    QCommandLineOption optSpiOnly(
        QStringLiteral("spi-only"),
        QStringLiteral("Use strict raw STM32 SPI3 VoSPI + I2C1 mode (no firmware frame fallback)"));
    QCommandLineOption optPalette(
        QStringLiteral("palette"),
        QStringLiteral("Initial color palette: calibrated | dynamic | ironbow | grayscale"),
        QStringLiteral("name"),
        QStringLiteral("calibrated"));
    QCommandLineOption optSmoke(
        QStringLiteral("smoke-test"),
        QStringLiteral("Initialize UI cleanly and exit (for headless CI verification)"));

    parser.addOption(optConnect);
    parser.addOption(optSpiOnly);
    parser.addOption(optPalette);
    parser.addOption(optSmoke);
    parser.process(app);

    const flir_capture_mode_t mode = parser.isSet(optSpiOnly)
                                         ? FLIR_CAPTURE_SPI3_ONLY
                                         : FLIR_CAPTURE_AUTO;
    const thermal_palette_t palette = thermal_parse_palette(parser.value(optPalette).toUtf8().constData());

    MainWindow win;
    win.setInitialOptions(parser.value(optConnect), mode, palette, parser.isSet(optConnect));
    win.show();

    if (parser.isSet(optSmoke)) {
        QTimer::singleShot(parser.isSet(optConnect) ? 1000 : 250, &app, &QApplication::quit);
    }

    return app.exec();
}
