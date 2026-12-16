#include "mainwindow.hpp"
#include "serial_worker.hpp"

#include <QApplication>
#include <QCommandLineParser>
#include <QTimer>

static bool parseFramingShorthand(const QString &fmt, omni_term_port_cfg_t &cfg)
{
    const QString s = fmt.trimmed().toUpper();
    if (s.size() < 3) return false;
    if (s[0] == QLatin1Char('8'))      cfg.data_bits = 8U;
    else if (s[0] == QLatin1Char('9')) cfg.data_bits = 9U;
    else return false;

    if (s[1] == QLatin1Char('N'))      cfg.parity = OMNI_UART_PARITY_NONE;
    else if (s[1] == QLatin1Char('E')) cfg.parity = OMNI_UART_PARITY_EVEN;
    else if (s[1] == QLatin1Char('O')) cfg.parity = OMNI_UART_PARITY_ODD;
    else return false;

    if (s[2] == QLatin1Char('1'))      cfg.stop_bits = 1U;
    else if (s[2] == QLatin1Char('2')) cfg.stop_bits = 2U;
    else return false;

    return true;
}

int main(int argc, char *argv[])
{
    QApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("omni_serial_terminal"));
    app.setApplicationVersion(QStringLiteral("2.0.0"));
    app.setOrganizationName(QStringLiteral("OmniPy"));

    qRegisterMetaType<omni_term_port_cfg_t>("omni_term_port_cfg_t");

    QCommandLineParser parser;
    parser.setApplicationDescription(
        QStringLiteral("OmniPy RT Gen3 HyperTerminal — VT100/ANSI Serial & RS485 Terminal "
                       "(STM32F4 USART1/USART2 & Direct PC/FTDI RS485)"));
    parser.addHelpOption();
    parser.addVersionOption();

#if defined(_WIN32) || defined(WIN32)
    QCommandLineOption optConnect(
        QStringLiteral("connect"),
        QStringLiteral("Auto-connect URI or port (e.g. zudp://192.168.0.8:15555 or COM3)"),
        QStringLiteral("uri"));
#elif defined(__linux__) || defined(LINUX) || defined(__unix__) || defined(__APPLE__)
    QCommandLineOption optConnect(
        QStringLiteral("connect"),
        QStringLiteral("Auto-connect URI or port (e.g. zudp://192.168.0.8:15555 or /dev/ttyUSB3)"),
        QStringLiteral("uri"));
#else
#error "Unsupported platform: define WIN32 or LINUX"
#endif
    QCommandLineOption optPort(
        QStringLiteral("port"),
        QStringLiteral("Serial port: rs485 (STM32 USART2 J2), uart1 (STM32 USART1 K3), or local (PC/FTDI serial)"),
        QStringLiteral("name"));
    QCommandLineOption optRts(
        QStringLiteral("rts"),
        QStringLiteral("PC local RS485 RTS direction: none | low (FTDI FT4232H RTS=0 TX) | high (RTS=1 TX)"),
        QStringLiteral("mode"));
    QCommandLineOption optBaud(
        QStringLiteral("baud"),
        QStringLiteral("Baud rate (e.g. 9600, 19200, 115200, 921600, 6300000)"),
        QStringLiteral("rate"));
    QCommandLineOption optFmt(
        QStringLiteral("fmt"),
        QStringLiteral("Framing shorthand (e.g. 8N1, 8E1, 8O1, 8N2, 9N1)"),
        QStringLiteral("8N1"));
    QCommandLineOption optBits(
        QStringLiteral("bits"),
        QStringLiteral("Data bits: 8 or 9"),
        QStringLiteral("8|9"));
    QCommandLineOption optParity(
        QStringLiteral("parity"),
        QStringLiteral("Parity: none (N), even (E), or odd (O)"),
        QStringLiteral("none|even|odd"));
    QCommandLineOption optStop(
        QStringLiteral("stop"),
        QStringLiteral("Stop bits: 1 or 2"),
        QStringLiteral("1|2"));
    QCommandLineOption optSetup(
        QStringLiteral("setup"),
        QStringLiteral("Show the HyperTerminal Connection Setup dialog on startup"));
    QCommandLineOption optNoSetup(
        QStringLiteral("no-setup"),
        QStringLiteral("Skip the startup Connection Setup dialog"));
    QCommandLineOption optSmoke(
        QStringLiteral("smoke-test"),
        QStringLiteral("Initialize UI cleanly and exit (for headless CI verification)"));

    parser.addOption(optConnect);
    parser.addOption(optPort);
    parser.addOption(optRts);
    parser.addOption(optBaud);
    parser.addOption(optFmt);
    parser.addOption(optBits);
    parser.addOption(optParity);
    parser.addOption(optStop);
    parser.addOption(optSetup);
    parser.addOption(optNoSetup);
    parser.addOption(optSmoke);
    parser.process(app);

    omni_term_port_cfg_t cfg = omni_term_default_cfg(OMNI_TERM_PORT_RS485_UART2);
    const bool hasPort = parser.isSet(optPort);
    if (hasPort) {
        const QString p = parser.value(optPort).trimmed().toLower();
        if (p == QStringLiteral("local") || p == QStringLiteral("ftdi") || p == QStringLiteral("pc")) {
            cfg = omni_term_default_cfg(OMNI_TERM_PORT_LOCAL_SERIAL);
        } else if (p == QStringLiteral("uart1") || p == QStringLiteral("usart1") || p == QStringLiteral("1")) {
            cfg = omni_term_default_cfg(OMNI_TERM_PORT_TTL_UART1);
        } else {
            cfg = omni_term_default_cfg(OMNI_TERM_PORT_RS485_UART2);
        }
    }

    const bool hasRts = parser.isSet(optRts);
    if (hasRts) {
        const QString r = parser.value(optRts).trimmed().toLower();
        if (r == QStringLiteral("low") || r == QStringLiteral("ftdi")) {
            cfg.rts_mode = OMNI_RS485_RTS_ACTIVE_LOW;
        } else if (r == QStringLiteral("high")) {
            cfg.rts_mode = OMNI_RS485_RTS_ACTIVE_HIGH;
        } else {
            cfg.rts_mode = OMNI_RS485_RTS_NONE;
        }
    }

    const bool hasBaud = parser.isSet(optBaud);
    if (hasBaud) {
        cfg.baud_rate = parser.value(optBaud).toUInt();
    }

    bool hasFraming = false;
    if (parser.isSet(optFmt)) {
        hasFraming = parseFramingShorthand(parser.value(optFmt), cfg);
    }
    if (parser.isSet(optBits)) {
        const uint32_t b = parser.value(optBits).toUInt();
        if (b == 8U || b == 9U) {
            cfg.data_bits = static_cast<uint8_t>(b);
            hasFraming = true;
        }
    }
    if (parser.isSet(optParity)) {
        const QString ps = parser.value(optParity).trimmed().toLower();
        if (ps == QStringLiteral("e") || ps == QStringLiteral("even")) {
            cfg.parity = OMNI_UART_PARITY_EVEN;
            hasFraming = true;
        } else if (ps == QStringLiteral("o") || ps == QStringLiteral("odd")) {
            cfg.parity = OMNI_UART_PARITY_ODD;
            hasFraming = true;
        } else if (ps == QStringLiteral("n") || ps == QStringLiteral("none")) {
            cfg.parity = OMNI_UART_PARITY_NONE;
            hasFraming = true;
        }
    }
    if (parser.isSet(optStop)) {
        const uint32_t sb = parser.value(optStop).toUInt();
        if (sb == 1U || sb == 2U) {
            cfg.stop_bits = static_cast<uint8_t>(sb);
            hasFraming = true;
        }
    }

    const bool isSmoke     = parser.isSet(optSmoke);
    const bool autoConnect = parser.isSet(optConnect);
    bool showStartupDlg = !isSmoke && !autoConnect && !parser.isSet(optNoSetup);
    if (parser.isSet(optSetup) && !isSmoke) {
        showStartupDlg = true;
    }

    MainWindow win;
    win.setInitialOptions(parser.value(optConnect), cfg,
                          hasPort, hasBaud, hasFraming,
                          autoConnect, showStartupDlg, hasRts);
    win.show();

    if (isSmoke) {
        QTimer::singleShot(autoConnect ? 1000 : 250, &app, &QApplication::quit);
    }

    return app.exec();
}
