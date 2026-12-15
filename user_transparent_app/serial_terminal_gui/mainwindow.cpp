#include "mainwindow.hpp"

#include <QAction>
#include <QActionGroup>
#include <QCheckBox>
#include <QComboBox>
#include <QDateTime>
#include <QDialog>
#include <QDialogButtonBox>
#include <QEvent>
#include <QFile>
#include <QFileDialog>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QKeyEvent>
#include <QKeySequence>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSettings>
#include <QSpinBox>
#include <QSplitter>
#include <QStatusBar>
#include <QTimer>
#include <QVBoxLayout>
#include <QWidget>

namespace {
const QStringList &standardBaudRates()
{
    static const QStringList kBauds = {
        QStringLiteral("1200"),    QStringLiteral("2400"),    QStringLiteral("4800"),
        QStringLiteral("9600"),    QStringLiteral("19200"),   QStringLiteral("38400"),
        QStringLiteral("57600"),   QStringLiteral("115200"),  QStringLiteral("230400"),
        QStringLiteral("460800"),  QStringLiteral("921600"),  QStringLiteral("1000000"),
        QStringLiteral("2000000"), QStringLiteral("3000000"), QStringLiteral("6000000"),
        QStringLiteral("6300000")
    };
    return kBauds;
}
} // namespace

MainWindow::MainWindow(QWidget *parent)
    : QMainWindow(parent)
    , m_worker(new SerialWorker(this))
    , m_repeatTimer(new QTimer(this))
{
    setWindowTitle(QStringLiteral("OmniPy RT Gen3 — STM32F4 HyperTerminal (TTL UART1 + RS485 USART2)"));
    resize(1220, 760);

    omni_custom_ctx_init(&m_customCtx, OMNI_DECODER_USER_CUSTOM);
    buildUi();
    buildMenus();
    loadSettings();
    loadDefaultMacros();

    connect(m_worker, &SerialWorker::connectedChanged, this, &MainWindow::onConnectedChanged);
    connect(m_worker, &SerialWorker::configApplied,    this, &MainWindow::onConfigApplied);
    connect(m_worker, &SerialWorker::rxReceived,       this, &MainWindow::onRxReceived);
    connect(m_worker, &SerialWorker::txSent,           this, &MainWindow::onTxSent);
    connect(m_worker, &SerialWorker::statusMessage,    this, &MainWindow::onStatusMessage);
    connect(m_worker, &SerialWorker::errorOccurred,    this, &MainWindow::onErrorOccurred);
    connect(m_worker, &SerialWorker::loopbackFinished, this, &MainWindow::onLoopbackFinished);

    connect(m_repeatTimer, &QTimer::timeout, this, &MainWindow::onRepeatTimeout);

    syncMenuChecks();
    updateControlStates();
    updateByteCounters();

    m_terminal->appendSystemMessage(
        QStringLiteral("Ready. Uses STM32F429 board hardware ports: USART1 TTL UART (K3: PA9/PA10) and USART2 Half-Duplex RS485 (J2: PD5/PD6 SP3481).\n"
                       "Use Port -> STM32F4 Port Settings (Ctrl+P) or the top bar to change baud rate, data bits, parity, and stop bits.\n"
                       "Tip: Edit custom_app_hooks.c to add your own protocol decoder or custom application commands."));
}

MainWindow::~MainWindow()
{
    saveSettings();
    m_repeatTimer->stop();
    m_worker->stopAndDisconnect();
}

void MainWindow::buildMenus()
{
    /* ---- File Menu ---- */
    QMenu *fileMenu = menuBar()->addMenu(QStringLiteral("&File"));
    QAction *actNewConn = fileMenu->addAction(QStringLiteral("&New Connection / Port Setup..."));
    actNewConn->setShortcut(QKeySequence(QStringLiteral("Ctrl+N")));
    connect(actNewConn, &QAction::triggered, this, [this]() { onOpenPortSetupDialog(true); });

    m_actConnect = fileMenu->addAction(QStringLiteral("&Connect"));
    connect(m_actConnect, &QAction::triggered, this, &MainWindow::onConnectClicked);

    fileMenu->addSeparator();
    m_actSendFile = fileMenu->addAction(QStringLiteral("Send &File..."));
    connect(m_actSendFile, &QAction::triggered, this, &MainWindow::onSendFileClicked);

    QAction *actSaveLog = fileMenu->addAction(QStringLiteral("&Save Terminal Log / Raw Capture..."));
    actSaveLog->setShortcut(QKeySequence::Save);
    connect(actSaveLog, &QAction::triggered, this, &MainWindow::onSaveLogClicked);

    fileMenu->addSeparator();
    QAction *actSaveMacros = fileMenu->addAction(QStringLiteral("Export Macros JSON..."));
    connect(actSaveMacros, &QAction::triggered, this, &MainWindow::onMacroSaveJsonClicked);
    QAction *actLoadMacros = fileMenu->addAction(QStringLiteral("Import Macros JSON..."));
    connect(actLoadMacros, &QAction::triggered, this, &MainWindow::onMacroLoadJsonClicked);

    fileMenu->addSeparator();
    QAction *actExit = fileMenu->addAction(QStringLiteral("E&xit"));
    actExit->setShortcut(QKeySequence::Quit);
    connect(actExit, &QAction::triggered, this, &QWidget::close);

    /* ---- Port (STM32F4) Menu ---- */
    QMenu *portMenu = menuBar()->addMenu(QStringLiteral("&Port (STM32F4)"));
    QAction *actPortCfg = portMenu->addAction(QStringLiteral("&Serial / RS485 Port Settings..."));
    actPortCfg->setShortcut(QKeySequence(QStringLiteral("Ctrl+P")));
    connect(actPortCfg, &QAction::triggered, this, [this]() { onOpenPortSetupDialog(false); });

    portMenu->addSeparator();
    auto *portGroup = new QActionGroup(this);
    m_actPortUart1 = portMenu->addAction(QStringLiteral("STM32F4 TTL UART1 (K3: PA9/PA10)"));
    m_actPortUart1->setCheckable(true);
    portGroup->addAction(m_actPortUart1);
    connect(m_actPortUart1, &QAction::triggered, this, [this]() {
        m_portCombo->setCurrentIndex(0);
    });

    m_actPortRs485 = portMenu->addAction(QStringLiteral("STM32F4 RS485 USART2 (J2: SP3481)"));
    m_actPortRs485->setCheckable(true);
    portGroup->addAction(m_actPortRs485);
    connect(m_actPortRs485, &QAction::triggered, this, [this]() {
        m_portCombo->setCurrentIndex(1);
    });

    /* Quick Baud Rate Submenu */
    QMenu *baudSub = portMenu->addMenu(QStringLiteral("&Baud Rate"));
    m_baudMenuGroup = new QActionGroup(this);
    for (const QString &b : standardBaudRates()) {
        QAction *ba = baudSub->addAction(QStringLiteral("%1 bps").arg(b));
        ba->setCheckable(true);
        ba->setData(b);
        m_baudMenuGroup->addAction(ba);
        connect(ba, &QAction::triggered, this, [this, b]() {
            m_baudCombo->setCurrentText(b);
            if (m_connected) onApplyPortConfigClicked();
            syncMenuChecks();
        });
    }

    /* Quick Parity Submenu */
    QMenu *parSub = portMenu->addMenu(QStringLiteral("P&arity"));
    auto *parGroup = new QActionGroup(this);
    m_actParityNone = parSub->addAction(QStringLiteral("&None (N)"));
    m_actParityEven = parSub->addAction(QStringLiteral("&Even (E)"));
    m_actParityOdd  = parSub->addAction(QStringLiteral("&Odd (O)"));
    m_actParityNone->setCheckable(true);
    m_actParityEven->setCheckable(true);
    m_actParityOdd->setCheckable(true);
    parGroup->addAction(m_actParityNone);
    parGroup->addAction(m_actParityEven);
    parGroup->addAction(m_actParityOdd);
    connect(m_actParityNone, &QAction::triggered, this, [this]() {
        m_parityCombo->setCurrentIndex(0);
        if (m_connected) onApplyPortConfigClicked();
        syncMenuChecks();
    });
    connect(m_actParityEven, &QAction::triggered, this, [this]() {
        m_parityCombo->setCurrentIndex(1);
        if (m_connected) onApplyPortConfigClicked();
        syncMenuChecks();
    });
    connect(m_actParityOdd, &QAction::triggered, this, [this]() {
        m_parityCombo->setCurrentIndex(2);
        if (m_connected) onApplyPortConfigClicked();
        syncMenuChecks();
    });

    portMenu->addSeparator();
    m_actFlush = portMenu->addAction(QStringLiteral("&Flush STM32F4 RX/TX Buffers"));
    connect(m_actFlush, &QAction::triggered, this, &MainWindow::onFlushClicked);

    m_actLoopback = portMenu->addAction(QStringLiteral("Run STM32F4 USART1 &Loopback Test (K3)"));
    connect(m_actLoopback, &QAction::triggered, this, &MainWindow::onLoopbackClicked);

    portMenu->addSeparator();
    m_actStartupDlg = portMenu->addAction(QStringLiteral("Show Port Setup Dialog on &Startup"));
    m_actStartupDlg->setCheckable(true);
    m_actStartupDlg->setChecked(m_showSetupOnStartup);
    connect(m_actStartupDlg, &QAction::toggled, this, [this](bool en) {
        m_showSetupOnStartup = en;
        saveSettings();
    });

    /* ---- Terminal Menu ---- */
    QMenu *termMenu = menuBar()->addMenu(QStringLiteral("&Terminal"));
    QAction *actViewAscii = termMenu->addAction(QStringLiteral("View as &ASCII"));
    connect(actViewAscii, &QAction::triggered, this, [this]() { m_displayModeCombo->setCurrentIndex(0); });
    QAction *actViewHex = termMenu->addAction(QStringLiteral("View as &HEX"));
    connect(actViewHex, &QAction::triggered, this, [this]() { m_displayModeCombo->setCurrentIndex(1); });
    QAction *actViewHexAsc = termMenu->addAction(QStringLiteral("View as HEX + A&SCII"));
    connect(actViewHexAsc, &QAction::triggered, this, [this]() { m_displayModeCombo->setCurrentIndex(2); });

    termMenu->addSeparator();
    QAction *actClear = termMenu->addAction(QStringLiteral("&Clear Terminal"));
    actClear->setShortcut(QKeySequence(QStringLiteral("Ctrl+L")));
    connect(actClear, &QAction::triggered, this, [this]() {
        m_terminal->clearTerminal();
        m_rawRxCapture.clear();
    });

    QAction *actResetCnt = termMenu->addAction(QStringLiteral("&Reset TX/RX Byte Counters"));
    connect(actResetCnt, &QAction::triggered, this, &MainWindow::onResetCountersClicked);

    /* ---- Help Menu ---- */
    QMenu *helpMenu = menuBar()->addMenu(QStringLiteral("&Help"));
    QAction *actPinout = helpMenu->addAction(QStringLiteral("STM32F4 &Hardware Pinout (K3 UART1 & J2 RS485)..."));
    connect(actPinout, &QAction::triggered, this, &MainWindow::onShowPinoutHelp);
    QAction *actCustomHelp = helpMenu->addAction(QStringLiteral("How to Build Your &Custom App..."));
    connect(actCustomHelp, &QAction::triggered, this, &MainWindow::onShowCustomAppHelp);
}

void MainWindow::buildUi()
{
    auto *central = new QWidget(this);
    auto *root = new QVBoxLayout(central);
    root->setSpacing(6);
    root->setContentsMargins(8, 8, 8, 8);

    /* ---- 1. Connection & Serial Port Configuration Bar ---- */
    auto *connBox = new QGroupBox(QStringLiteral("STM32F4 Board Serial & RS485 Configuration (Z-Protocol -> USART1 / USART2)"), central);
    auto *connVBox = new QVBoxLayout(connBox);
    connVBox->setSpacing(6);

    auto *row1 = new QHBoxLayout();
    row1->addWidget(new QLabel(QStringLiteral("Board URI:"), connBox));
    m_uriEdit = new QLineEdit(QStringLiteral("zudp://192.168.0.213:15555"), connBox);
    m_uriEdit->setToolTip(QStringLiteral("OmniPy STM32F4 IP/URI: zudp://192.168.0.7:15555, ztcp://192.168.0.7:15555, /dev/ttyACM0, COM3"));
    m_uriEdit->setMinimumWidth(210);
    row1->addWidget(m_uriEdit, 2);

    row1->addWidget(new QLabel(QStringLiteral("STM32F4 Port:"), connBox));
    m_portCombo = new QComboBox(connBox);
    m_portCombo->addItem(QStringLiteral("TTL UART1 (K3: PA9/PA10)"), static_cast<int>(OMNI_TERM_PORT_TTL_UART1));
    m_portCombo->addItem(QStringLiteral("RS485 USART2 (J2: SP3481)"), static_cast<int>(OMNI_TERM_PORT_RS485_UART2));
    row1->addWidget(m_portCombo);

    row1->addWidget(new QLabel(QStringLiteral("Baud:"), connBox));
    m_baudCombo = new QComboBox(connBox);
    m_baudCombo->setEditable(true);
    m_baudCombo->addItems(standardBaudRates());
    m_baudCombo->setCurrentText(QStringLiteral("115200"));
    m_baudCombo->setMinimumWidth(95);
    row1->addWidget(m_baudCombo);

    row1->addWidget(new QLabel(QStringLiteral("Bits:"), connBox));
    m_bitsCombo = new QComboBox(connBox);
    m_bitsCombo->addItem(QStringLiteral("8"), 8);
    m_bitsCombo->addItem(QStringLiteral("9"), 9);
    row1->addWidget(m_bitsCombo);

    row1->addWidget(new QLabel(QStringLiteral("Parity:"), connBox));
    m_parityCombo = new QComboBox(connBox);
    m_parityCombo->addItem(QStringLiteral("None"), static_cast<int>(OMNI_UART_PARITY_NONE));
    m_parityCombo->addItem(QStringLiteral("Even"), static_cast<int>(OMNI_UART_PARITY_EVEN));
    m_parityCombo->addItem(QStringLiteral("Odd"),  static_cast<int>(OMNI_UART_PARITY_ODD));
    row1->addWidget(m_parityCombo);

    row1->addWidget(new QLabel(QStringLiteral("Stop:"), connBox));
    m_stopCombo = new QComboBox(connBox);
    m_stopCombo->addItem(QStringLiteral("1"), 1);
    m_stopCombo->addItem(QStringLiteral("2"), 2);
    row1->addWidget(m_stopCombo);

    m_applyBtn = new QPushButton(QStringLiteral("Apply"), connBox);
    m_applyBtn->setToolTip(QStringLiteral("Apply STM32F4 port/baud/framing immediately while connected"));
    row1->addWidget(m_applyBtn);

    m_connectBtn = new QPushButton(QStringLiteral("Connect"), connBox);
    m_connectBtn->setMinimumWidth(105);
    row1->addWidget(m_connectBtn);
    connVBox->addLayout(row1);

    /* ---- 2. Terminal Display & Tool Row ---- */
    auto *row2 = new QHBoxLayout();
    row2->addWidget(new QLabel(QStringLiteral("View:"), connBox));
    m_displayModeCombo = new QComboBox(connBox);
    m_displayModeCombo->addItem(QStringLiteral("ASCII"),       static_cast<int>(TerminalDisplayMode::Ascii));
    m_displayModeCombo->addItem(QStringLiteral("HEX"),         static_cast<int>(TerminalDisplayMode::Hex));
    m_displayModeCombo->addItem(QStringLiteral("HEX + ASCII"), static_cast<int>(TerminalDisplayMode::HexAscii));
    row2->addWidget(m_displayModeCombo);

    m_directTypeCheck = new QCheckBox(QStringLiteral("Live Keystrokes"), connBox);
    m_directTypeCheck->setToolTip(QStringLiteral("HyperTerminal mode: click terminal pane and type directly to send every keystroke immediately"));
    row2->addWidget(m_directTypeCheck);

    m_localEchoCheck = new QCheckBox(QStringLiteral("Local Echo"), connBox);
    m_localEchoCheck->setChecked(true);
    row2->addWidget(m_localEchoCheck);

    m_timestampCheck = new QCheckBox(QStringLiteral("Timestamps"), connBox);
    m_timestampCheck->setChecked(true);
    row2->addWidget(m_timestampCheck);

    m_autoScrollCheck = new QCheckBox(QStringLiteral("Auto-Scroll"), connBox);
    m_autoScrollCheck->setChecked(true);
    row2->addWidget(m_autoScrollCheck);

    m_pauseRxCheck = new QCheckBox(QStringLiteral("Pause RX"), connBox);
    row2->addWidget(m_pauseRxCheck);

    row2->addStretch(1);

    m_clearBtn = new QPushButton(QStringLiteral("Clear"), connBox);
    row2->addWidget(m_clearBtn);

    m_flushBtn = new QPushButton(QStringLiteral("Flush HW"), connBox);
    row2->addWidget(m_flushBtn);

    m_sendFileBtn = new QPushButton(QStringLiteral("Send File..."), connBox);
    row2->addWidget(m_sendFileBtn);

    m_saveLogBtn = new QPushButton(QStringLiteral("Save Log..."), connBox);
    row2->addWidget(m_saveLogBtn);

    m_loopbackBtn = new QPushButton(QStringLiteral("UART1 Loopback"), connBox);
    m_loopbackBtn->setToolTip(QStringLiteral("Self-test STM32F4 USART1 (short K3.2 RX <-> K3.3 TX)"));
    row2->addWidget(m_loopbackBtn);

    connVBox->addLayout(row2);
    root->addWidget(connBox);

    /* ---- 3. Main Split: Terminal + TX Bar (Left) | Custom Macros & Protocol Hooks (Right) ---- */
    auto *splitter = new QSplitter(Qt::Horizontal, central);

    auto *leftPane = new QWidget(splitter);
    auto *leftLayout = new QVBoxLayout(leftPane);
    leftLayout->setContentsMargins(0, 0, 0, 0);
    leftLayout->setSpacing(6);

    m_terminal = new TerminalView(leftPane);
    leftLayout->addWidget(m_terminal, 1);

    /* Command input & framing bar */
    auto *txBox = new QGroupBox(QStringLiteral("Transmit Frame / Command (Up/Down for History)"), leftPane);
    auto *txVBox = new QVBoxLayout(txBox);
    txVBox->setSpacing(5);

    auto *txRow1 = new QHBoxLayout();
    m_txFormatCombo = new QComboBox(txBox);
    m_txFormatCombo->addItem(QStringLiteral("ASCII"), 0);
    m_txFormatCombo->addItem(QStringLiteral("HEX"),   1);
    txRow1->addWidget(m_txFormatCombo);

    m_txEdit = new QLineEdit(txBox);
    m_txEdit->setPlaceholderText(QStringLiteral("Type ASCII command (e.g. AT) or HEX bytes (e.g. 01 03 00 00 00 04) and press Enter..."));
    m_txEdit->installEventFilter(this);
    txRow1->addWidget(m_txEdit, 1);

    m_sendBtn = new QPushButton(QStringLiteral("Send"), txBox);
    m_sendBtn->setMinimumWidth(85);
    txRow1->addWidget(m_sendBtn);
    txVBox->addLayout(txRow1);

    auto *txRow2 = new QHBoxLayout();
    txRow2->addWidget(new QLabel(QStringLiteral("Line Ending:"), txBox));
    m_eolCombo = new QComboBox(txBox);
    m_eolCombo->addItem(QStringLiteral("None"),       static_cast<int>(OMNI_TERM_EOL_NONE));
    m_eolCombo->addItem(QStringLiteral("CR (\\r)"),   static_cast<int>(OMNI_TERM_EOL_CR));
    m_eolCombo->addItem(QStringLiteral("LF (\\n)"),   static_cast<int>(OMNI_TERM_EOL_LF));
    m_eolCombo->addItem(QStringLiteral("CR+LF"),      static_cast<int>(OMNI_TERM_EOL_CRLF));
    m_eolCombo->setCurrentIndex(3);
    txRow2->addWidget(m_eolCombo);

    txRow2->addWidget(new QLabel(QStringLiteral("Append CRC:"), txBox));
    m_crcCombo = new QComboBox(txBox);
    m_crcCombo->addItem(QStringLiteral("None"),         static_cast<int>(OMNI_TERM_CRC_NONE));
    m_crcCombo->addItem(QStringLiteral("Modbus CRC16"), static_cast<int>(OMNI_TERM_CRC_MODBUS_LE));
    m_crcCombo->addItem(QStringLiteral("OSDP CRC16"),   static_cast<int>(OMNI_TERM_CRC_OSDP_LE));
    m_crcCombo->addItem(QStringLiteral("XOR8"),         static_cast<int>(OMNI_TERM_CRC_XOR8));
    txRow2->addWidget(m_crcCombo);

    m_transactCheck = new QCheckBox(QStringLiteral("RS485/Req-Reply"), txBox);
    m_transactCheck->setToolTip(QStringLiteral("Flush RX, transmit frame, and wait for half-duplex reply within timeout"));
    txRow2->addWidget(m_transactCheck);

    m_transactMsSpin = new QSpinBox(txBox);
    m_transactMsSpin->setRange(20, 5000);
    m_transactMsSpin->setValue(350);
    m_transactMsSpin->setSuffix(QStringLiteral(" ms"));
    txRow2->addWidget(m_transactMsSpin);

    txRow2->addStretch(1);

    m_repeatCheck = new QCheckBox(QStringLiteral("Auto-Repeat:"), txBox);
    txRow2->addWidget(m_repeatCheck);

    m_repeatMsSpin = new QSpinBox(txBox);
    m_repeatMsSpin->setRange(50, 60000);
    m_repeatMsSpin->setSingleStep(100);
    m_repeatMsSpin->setValue(1000);
    m_repeatMsSpin->setSuffix(QStringLiteral(" ms"));
    txRow2->addWidget(m_repeatMsSpin);

    txVBox->addLayout(txRow2);
    leftLayout->addWidget(txBox);
    splitter->addWidget(leftPane);

    /* ---- Right Sidebar: Custom Macro Bank + Custom App Protocol Decoder ---- */
    auto *rightPane = new QWidget(splitter);
    rightPane->setMinimumWidth(330);
    auto *rightLayout = new QVBoxLayout(rightPane);
    rightLayout->setContentsMargins(0, 0, 0, 0);
    rightLayout->setSpacing(6);

    auto *macroBox = new QGroupBox(QStringLiteral("Custom Command Macros (Double-Click to Send)"), rightPane);
    auto *macroLayout = new QVBoxLayout(macroBox);
    macroLayout->setSpacing(5);

    m_macroList = new QListWidget(macroBox);
    m_macroList->setAlternatingRowColors(true);
    macroLayout->addWidget(m_macroList, 1);

    auto *mBtnRow1 = new QHBoxLayout();
    m_macroSendBtn = new QPushButton(QStringLiteral("Send Selected"), macroBox);
    m_macroAddBtn  = new QPushButton(QStringLiteral("Add..."), macroBox);
    m_macroEditBtn = new QPushButton(QStringLiteral("Edit..."), macroBox);
    m_macroDelBtn  = new QPushButton(QStringLiteral("Delete"), macroBox);
    mBtnRow1->addWidget(m_macroSendBtn);
    mBtnRow1->addWidget(m_macroAddBtn);
    mBtnRow1->addWidget(m_macroEditBtn);
    mBtnRow1->addWidget(m_macroDelBtn);
    macroLayout->addLayout(mBtnRow1);

    auto *mBtnRow2 = new QHBoxLayout();
    m_macroSaveBtn = new QPushButton(QStringLiteral("Save Macros JSON..."), macroBox);
    m_macroLoadBtn = new QPushButton(QStringLiteral("Load Macros JSON..."), macroBox);
    mBtnRow2->addWidget(m_macroSaveBtn);
    mBtnRow2->addWidget(m_macroLoadBtn);
    macroLayout->addLayout(mBtnRow2);

    rightLayout->addWidget(macroBox, 1);

    auto *customBox = new QGroupBox(QStringLiteral("Custom App Protocol Hook (custom_app_hooks.c)"), rightPane);
    auto *customLayout = new QVBoxLayout(customBox);
    customLayout->setSpacing(5);

    auto *decRow = new QHBoxLayout();
    decRow->addWidget(new QLabel(QStringLiteral("Decoder:"), customBox));
    m_decoderCombo = new QComboBox(customBox);
    m_decoderCombo->addItem(QStringLiteral("None (Raw Only)"),         static_cast<int>(OMNI_DECODER_NONE));
    m_decoderCombo->addItem(QStringLiteral("ASCII / AT / NMEA Lines"), static_cast<int>(OMNI_DECODER_LINE_ASCII));
    m_decoderCombo->addItem(QStringLiteral("Modbus RTU Frames"),       static_cast<int>(OMNI_DECODER_MODBUS_RTU));
    m_decoderCombo->addItem(QStringLiteral("Custom User Hook"),        static_cast<int>(OMNI_DECODER_USER_CUSTOM));
    m_decoderCombo->setCurrentIndex(3);
    decRow->addWidget(m_decoderCombo, 1);

    auto *clearDecBtn = new QPushButton(QStringLiteral("Clear"), customBox);
    decRow->addWidget(clearDecBtn);
    customLayout->addLayout(decRow);

    m_decodedBox = new QPlainTextEdit(customBox);
    m_decodedBox->setReadOnly(true);
    m_decodedBox->setMaximumBlockCount(1000);
    m_decodedBox->setStyleSheet(QStringLiteral(
        "QPlainTextEdit { background-color: #10161f; color: #a5d6ff; "
        "font-family: monospace; font-size: 9pt; border: 1px solid #30363d; border-radius: 4px; }"));
    m_decodedBox->setPlaceholderText(QStringLiteral(
        "Decoded frames from custom_app_hooks.c appear here.\n"
        "Modify decode_user_custom() to build your own custom protocol app!"));
    customLayout->addWidget(m_decodedBox, 1);

    rightLayout->addWidget(customBox, 1);
    splitter->addWidget(rightPane);
    splitter->setStretchFactor(0, 3);
    splitter->setStretchFactor(1, 1);

    root->addWidget(splitter, 1);
    setCentralWidget(central);

    /* ---- 4. Status Bar ---- */
    m_lblConnStatus = new QLabel(QStringLiteral("Disconnected"), this);
    m_lblPortStatus = new QLabel(QStringLiteral("STM32F4 TTL UART1 @ 115200 8N1"), this);
    m_lblCounters   = new QLabel(QStringLiteral("TX: 0 B | RX: 0 B"), this);
    m_resetCntBtn   = new QPushButton(QStringLiteral("Reset"), this);
    m_resetCntBtn->setMaximumHeight(20);

    statusBar()->addWidget(m_lblConnStatus, 1);
    statusBar()->addPermanentWidget(m_lblPortStatus);
    statusBar()->addPermanentWidget(m_lblCounters);
    statusBar()->addPermanentWidget(m_resetCntBtn);

    /* ---- Signals ---- */
    connect(m_connectBtn, &QPushButton::clicked, this, &MainWindow::onConnectClicked);
    connect(m_applyBtn,   &QPushButton::clicked, this, &MainWindow::onApplyPortConfigClicked);
    connect(m_portCombo,  QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, &MainWindow::onPortChanged);
    connect(m_baudCombo,  &QComboBox::currentTextChanged, this, [this](const QString &) { syncMenuChecks(); });
    connect(m_parityCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this](int) { syncMenuChecks(); });

    connect(m_displayModeCombo, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, &MainWindow::onDisplayModeChanged);
    connect(m_directTypeCheck, &QCheckBox::toggled, this, [this](bool en) {
        m_terminal->setDirectTypingEnabled(en);
        if (en) {
            m_terminal->setFocus();
            m_terminal->appendSystemMessage(
                QStringLiteral("Live Keystrokes ENABLED — click inside terminal and type directly."));
        }
    });
    connect(m_timestampCheck,  &QCheckBox::toggled, m_terminal, &TerminalView::setShowTimestamps);
    connect(m_autoScrollCheck, &QCheckBox::toggled, m_terminal, &TerminalView::setAutoScroll);
    connect(m_pauseRxCheck,    &QCheckBox::toggled, m_worker,   &SerialWorker::setRxPaused);
    connect(m_eolCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this](int) {
        m_terminal->setDirectTypingEol(static_cast<omni_term_eol_t>(m_eolCombo->currentData().toInt()));
    });

    connect(m_clearBtn,    &QPushButton::clicked, this, [this]() {
        m_terminal->clearTerminal();
        m_rawRxCapture.clear();
    });
    connect(m_flushBtn,    &QPushButton::clicked, this, &MainWindow::onFlushClicked);
    connect(m_sendFileBtn, &QPushButton::clicked, this, &MainWindow::onSendFileClicked);
    connect(m_saveLogBtn,  &QPushButton::clicked, this, &MainWindow::onSaveLogClicked);
    connect(m_loopbackBtn, &QPushButton::clicked, this, &MainWindow::onLoopbackClicked);

    connect(m_terminal, &TerminalView::rawBytesTyped, this, &MainWindow::onDirectBytesTyped);
    connect(m_sendBtn,  &QPushButton::clicked,        this, &MainWindow::onSendClicked);
    connect(m_txEdit,   &QLineEdit::returnPressed,    this, &MainWindow::onSendClicked);

    connect(m_repeatCheck, &QCheckBox::toggled, this, &MainWindow::onRepeatToggled);
    connect(m_repeatMsSpin, QOverload<int>::of(&QSpinBox::valueChanged), this, [this](int ms) {
        if (m_repeatTimer->isActive()) {
            m_repeatTimer->setInterval(ms);
        }
    });

    connect(m_macroList,    &QListWidget::itemDoubleClicked, this, [this](QListWidgetItem *) { onMacroDoubleClicked(); });
    connect(m_macroSendBtn, &QPushButton::clicked, this, &MainWindow::onMacroSendSelected);
    connect(m_macroAddBtn,  &QPushButton::clicked, this, &MainWindow::onMacroAddClicked);
    connect(m_macroEditBtn, &QPushButton::clicked, this, &MainWindow::onMacroEditClicked);
    connect(m_macroDelBtn,  &QPushButton::clicked, this, &MainWindow::onMacroRemoveClicked);
    connect(m_macroSaveBtn, &QPushButton::clicked, this, &MainWindow::onMacroSaveJsonClicked);
    connect(m_macroLoadBtn, &QPushButton::clicked, this, &MainWindow::onMacroLoadJsonClicked);

    connect(m_decoderCombo, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, &MainWindow::onDecoderModeChanged);
    connect(clearDecBtn, &QPushButton::clicked, this, [this]() {
        m_decodedBox->clear();
        omni_custom_ctx_reset(&m_customCtx);
    });
    connect(m_resetCntBtn, &QPushButton::clicked, this, &MainWindow::onResetCountersClicked);
}

void MainWindow::loadSettings()
{
    QSettings s;
    const QString uri = s.value(QStringLiteral("connection/uri"), QStringLiteral("zudp://192.168.0.213:15555")).toString();
    m_uriEdit->setText(uri);

    omni_term_port_cfg_t cfg;
    cfg.port      = static_cast<omni_term_port_t>(s.value(QStringLiteral("port/id"), static_cast<int>(OMNI_TERM_PORT_TTL_UART1)).toInt());
    cfg.baud_rate = s.value(QStringLiteral("port/baud"), (cfg.port == OMNI_TERM_PORT_RS485_UART2) ? 9600U : 115200U).toUInt();
    cfg.data_bits = static_cast<uint8_t>(s.value(QStringLiteral("port/bits"), 8U).toUInt());
    cfg.parity    = static_cast<omni_uart_parity_t>(s.value(QStringLiteral("port/parity"), static_cast<int>(OMNI_UART_PARITY_NONE)).toInt());
    cfg.stop_bits = static_cast<uint8_t>(s.value(QStringLiteral("port/stop"), 1U).toUInt());
    applyConfigToControls(cfg);

    m_showSetupOnStartup = s.value(QStringLiteral("ui/showSetupOnStartup"), true).toBool();
    if (m_actStartupDlg) {
        m_actStartupDlg->blockSignals(true);
        m_actStartupDlg->setChecked(m_showSetupOnStartup);
        m_actStartupDlg->blockSignals(false);
    }
}

void MainWindow::saveSettings() const
{
    QSettings s;
    const omni_term_port_cfg_t cfg = currentPortConfig();
    s.setValue(QStringLiteral("connection/uri"), m_uriEdit->text().trimmed());
    s.setValue(QStringLiteral("port/id"),        static_cast<int>(cfg.port));
    s.setValue(QStringLiteral("port/baud"),      cfg.baud_rate);
    s.setValue(QStringLiteral("port/bits"),      static_cast<unsigned>(cfg.data_bits));
    s.setValue(QStringLiteral("port/parity"),    static_cast<int>(cfg.parity));
    s.setValue(QStringLiteral("port/stop"),      static_cast<unsigned>(cfg.stop_bits));
    s.setValue(QStringLiteral("ui/showSetupOnStartup"), m_showSetupOnStartup);
}

void MainWindow::applyConfigToControls(const omni_term_port_cfg_t &cfg)
{
    m_portCombo->blockSignals(true);
    for (int i = 0; i < m_portCombo->count(); ++i) {
        if (m_portCombo->itemData(i).toInt() == static_cast<int>(cfg.port)) {
            m_portCombo->setCurrentIndex(i);
            break;
        }
    }
    m_portCombo->blockSignals(false);

    if (cfg.baud_rate >= 300U) {
        m_baudCombo->setCurrentText(QString::number(cfg.baud_rate));
    }

    for (int i = 0; i < m_bitsCombo->count(); ++i) {
        if (m_bitsCombo->itemData(i).toUInt() == cfg.data_bits) {
            m_bitsCombo->setCurrentIndex(i);
            break;
        }
    }
    for (int i = 0; i < m_parityCombo->count(); ++i) {
        if (m_parityCombo->itemData(i).toInt() == static_cast<int>(cfg.parity)) {
            m_parityCombo->setCurrentIndex(i);
            break;
        }
    }
    for (int i = 0; i < m_stopCombo->count(); ++i) {
        if (m_stopCombo->itemData(i).toUInt() == cfg.stop_bits) {
            m_stopCombo->setCurrentIndex(i);
            break;
        }
    }

    m_transactCheck->setChecked(cfg.port == OMNI_TERM_PORT_RS485_UART2);

    char fmt[32] = { 0 };
    omni_term_format_framing(&cfg, fmt, sizeof(fmt));
    m_lblPortStatus->setText(QStringLiteral("%1 @ %2")
                                 .arg(QString::fromUtf8(omni_term_port_name(cfg.port)))
                                 .arg(QString::fromUtf8(fmt)));
    syncMenuChecks();
}

void MainWindow::syncMenuChecks()
{
    if (!m_actPortUart1 || !m_actPortRs485) return;
    const omni_term_port_cfg_t cfg = currentPortConfig();
    m_actPortUart1->setChecked(cfg.port == OMNI_TERM_PORT_TTL_UART1);
    m_actPortRs485->setChecked(cfg.port == OMNI_TERM_PORT_RS485_UART2);

    if (m_actParityNone) m_actParityNone->setChecked(cfg.parity == OMNI_UART_PARITY_NONE);
    if (m_actParityEven) m_actParityEven->setChecked(cfg.parity == OMNI_UART_PARITY_EVEN);
    if (m_actParityOdd)  m_actParityOdd->setChecked(cfg.parity == OMNI_UART_PARITY_ODD);

    if (m_baudMenuGroup) {
        const QString curBaud = QString::number(cfg.baud_rate);
        for (QAction *a : m_baudMenuGroup->actions()) {
            a->setChecked(a->data().toString() == curBaud);
        }
    }
}

void MainWindow::setInitialOptions(const QString &uri,
                                   const omni_term_port_cfg_t &cfg,
                                   bool hasExplicitPort,
                                   bool hasExplicitBaud,
                                   bool hasExplicitFraming,
                                   bool autoConnect,
                                   bool showStartupDialog)
{
    if (!uri.isEmpty()) {
        m_uriEdit->setText(uri);
    }

    omni_term_port_cfg_t merged = currentPortConfig();
    if (hasExplicitPort) {
        merged.port = cfg.port;
        if (!hasExplicitBaud) {
            merged.baud_rate = (cfg.port == OMNI_TERM_PORT_RS485_UART2) ? 9600U : 115200U;
        }
    }
    if (hasExplicitBaud && cfg.baud_rate >= 300U) {
        merged.baud_rate = cfg.baud_rate;
    }
    if (hasExplicitFraming) {
        merged.data_bits = cfg.data_bits;
        merged.parity    = cfg.parity;
        merged.stop_bits = cfg.stop_bits;
    }
    applyConfigToControls(merged);

    if (autoConnect) {
        onConnectClicked();
    } else if (showStartupDialog && m_showSetupOnStartup) {
        QTimer::singleShot(120, this, [this]() { onOpenPortSetupDialog(true); });
    }
}

void MainWindow::onOpenPortSetupDialog(bool connectOnAccept)
{
    QDialog dlg(this);
    dlg.setWindowTitle(QStringLiteral("STM32F4 Serial / RS485 Port Setup"));
    dlg.setMinimumWidth(460);

    auto *vBox = new QVBoxLayout(&dlg);
    auto *info = new QLabel(
        QStringLiteral("Configure the OmniPy STM32F429 board's hardware serial port:\n"
                       "  • TTL UART1 — Connector K3 (PA9 TX / PA10 RX, up to 6.3 Mbps)\n"
                       "  • RS485 USART2 — Connector J2 (PD5/PD6 SP3481CN, auto DE/~RE)"),
        &dlg);
    info->setWordWrap(true);
    vBox->addWidget(info);

    const omni_term_port_cfg_t cur = currentPortConfig();

    auto *form = new QFormLayout();
    auto *edUri = new QLineEdit(m_uriEdit->text().trimmed(), &dlg);
    edUri->setPlaceholderText(QStringLiteral("zudp://192.168.0.7:15555 or ztcp://... or /dev/ttyACM0"));
    form->addRow(QStringLiteral("OmniPy Board URI / IP:"), edUri);

    auto *cbPort = new QComboBox(&dlg);
    cbPort->addItem(QStringLiteral("STM32F4 TTL UART1 (K3: PA9/PA10)"),  static_cast<int>(OMNI_TERM_PORT_TTL_UART1));
    cbPort->addItem(QStringLiteral("STM32F4 RS485 USART2 (J2: SP3481)"), static_cast<int>(OMNI_TERM_PORT_RS485_UART2));
    cbPort->setCurrentIndex((cur.port == OMNI_TERM_PORT_RS485_UART2) ? 1 : 0);
    form->addRow(QStringLiteral("STM32F4 Serial Port:"), cbPort);

    auto *cbBaud = new QComboBox(&dlg);
    cbBaud->setEditable(true);
    cbBaud->addItems(standardBaudRates());
    cbBaud->setCurrentText(QString::number(cur.baud_rate));
    form->addRow(QStringLiteral("Baud Rate (bps):"), cbBaud);

    auto *cbBits = new QComboBox(&dlg);
    cbBits->addItem(QStringLiteral("8 data bits"), 8);
    cbBits->addItem(QStringLiteral("9 data bits"), 9);
    cbBits->setCurrentIndex((cur.data_bits == 9U) ? 1 : 0);
    form->addRow(QStringLiteral("Data Bits:"), cbBits);

    auto *cbParity = new QComboBox(&dlg);
    cbParity->addItem(QStringLiteral("None (N)"), static_cast<int>(OMNI_UART_PARITY_NONE));
    cbParity->addItem(QStringLiteral("Even (E)"), static_cast<int>(OMNI_UART_PARITY_EVEN));
    cbParity->addItem(QStringLiteral("Odd (O)"),  static_cast<int>(OMNI_UART_PARITY_ODD));
    cbParity->setCurrentIndex(static_cast<int>(cur.parity));
    form->addRow(QStringLiteral("Parity:"), cbParity);

    auto *cbStop = new QComboBox(&dlg);
    cbStop->addItem(QStringLiteral("1 stop bit"),  1);
    cbStop->addItem(QStringLiteral("2 stop bits"), 2);
    cbStop->setCurrentIndex((cur.stop_bits == 2U) ? 1 : 0);
    form->addRow(QStringLiteral("Stop Bits:"), cbStop);

    auto *chkStartup = new QCheckBox(QStringLiteral("Show this Port Setup dialog on startup"), &dlg);
    chkStartup->setChecked(m_showSetupOnStartup);
    form->addRow(QString(), chkStartup);

    /* Switch default baud nicely when user flips port inside dialog */
    connect(cbPort, QOverload<int>::of(&QComboBox::currentIndexChanged), &dlg, [cbPort, cbBaud](int) {
        const auto p = static_cast<omni_term_port_t>(cbPort->currentData().toInt());
        if (p == OMNI_TERM_PORT_RS485_UART2 && cbBaud->currentText() == QStringLiteral("115200")) {
            cbBaud->setCurrentText(QStringLiteral("9600"));
        } else if (p == OMNI_TERM_PORT_TTL_UART1 && cbBaud->currentText() == QStringLiteral("9600")) {
            cbBaud->setCurrentText(QStringLiteral("115200"));
        }
    });

    vBox->addLayout(form);

    auto *btns = new QDialogButtonBox(&dlg);
    auto *okBtn = btns->addButton(connectOnAccept ? QStringLiteral("Connect") : QStringLiteral("Apply Settings"),
                                  QDialogButtonBox::AcceptRole);
    Q_UNUSED(okBtn);
    btns->addButton(QDialogButtonBox::Cancel);
    vBox->addWidget(btns);

    connect(btns, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    connect(btns, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);

    if (dlg.exec() != QDialog::Accepted) return;

    m_showSetupOnStartup = chkStartup->isChecked();
    if (m_actStartupDlg) {
        m_actStartupDlg->blockSignals(true);
        m_actStartupDlg->setChecked(m_showSetupOnStartup);
        m_actStartupDlg->blockSignals(false);
    }

    const QString newUri = edUri->text().trimmed();
    if (!newUri.isEmpty()) {
        m_uriEdit->setText(newUri);
    }

    omni_term_port_cfg_t newCfg;
    newCfg.port      = static_cast<omni_term_port_t>(cbPort->currentData().toInt());
    bool baudOk = false;
    uint32_t b = cbBaud->currentText().trimmed().toUInt(&baudOk);
    newCfg.baud_rate = (baudOk && b >= 300U) ? b : ((newCfg.port == OMNI_TERM_PORT_RS485_UART2) ? 9600U : 115200U);
    newCfg.data_bits = static_cast<uint8_t>(cbBits->currentData().toUInt());
    newCfg.parity    = static_cast<omni_uart_parity_t>(cbParity->currentData().toInt());
    newCfg.stop_bits = static_cast<uint8_t>(cbStop->currentData().toUInt());

    applyConfigToControls(newCfg);
    saveSettings();

    if (m_connected) {
        onApplyPortConfigClicked();
    } else if (connectOnAccept && !m_uriEdit->text().trimmed().isEmpty()) {
        onConnectClicked();
    }
}

void MainWindow::onShowPinoutHelp()
{
    QMessageBox::information(
        this,
        QStringLiteral("OmniPy STM32F429 Serial & RS485 Pinout"),
        QStringLiteral(
            "This HyperTerminal drives the physical UART & RS485 peripherals on your OmniPy STM32F429 board "
            "transparently over Wi-Fi Z-Protocol (or USB-CDC):\n\n"
            "1. STM32F4 USART1 — TTL UART (Connector K3, up to 6.3 Mbps):\n"
            "   • K3 Pin 3 : PA9  (USART1_TX — Connect to external device RX)\n"
            "   • K3 Pin 2 : PA10 (USART1_RX — Connect to external device TX)\n"
            "   • K3 Pin 6 : GND\n"
            "   • Loopback Test: Short K3 Pin 2 <-> K3 Pin 3 and click 'UART1 Loopback'\n\n"
            "2. STM32F4 USART2 — Half-Duplex RS485 (Connector J2, SP3481CN):\n"
            "   • J2 Pin 1 : +12V power output\n"
            "   • J2 Pin 2 : A / F+ (RS485 differential +)\n"
            "   • J2 Pin 3 : B / F- (RS485 differential -)\n"
            "   • J2 Pin 4 : GND\n"
            "   • Direction DE (PD4) & ~RE (PD3) are auto-switched by STM32F4 firmware.\n\n"
            "Note: STM32F4 USART3 (PD8/PD9) carries ESP32 Wi-Fi Z-Protocol traffic and stays reserved."));
}

void MainWindow::onShowCustomAppHelp()
{
    QMessageBox::information(
        this,
        QStringLiteral("Building Your Own Custom UART / RS485 App"),
        QStringLiteral(
            "This open-source app is structured as a starter template so you can rapidly build your own custom application:\n\n"
            "1. serial_port_driver.h / .c\n"
            "   Clean C wrapper over user_transparent_lib (omni_usart1_* and omni_rs485_usart2_*) plus Modbus/OSDP/XOR CRC and hex helpers.\n\n"
            "2. custom_app_hooks.h / .c\n"
            "   • Edit omni_custom_default_presets() to add your device's one-click macro commands.\n"
            "   • Edit decode_user_custom() to parse your sensor / PLC / proprietary packets and print decoded values in the right-hand panel.\n\n"
            "3. No-code customization:\n"
            "   Use the right-hand Macro panel (Add / Edit / Save JSON / Load JSON) and Port -> Serial / RS485 Port Settings (Ctrl+P)."));
}

void MainWindow::loadDefaultMacros()
{
    m_macros.clear();
    size_t count = 0U;
    const omni_custom_preset_t *presets = omni_custom_default_presets(&count);
    for (size_t i = 0; i < count; ++i) {
        MacroCommand m;
        m.label   = QString::fromUtf8(presets[i].label);
        m.payload = QString::fromUtf8(presets[i].payload);
        m.isHex   = presets[i].is_hex;
        m.eol     = presets[i].eol;
        m.crcMode = presets[i].crc_mode;
        m.tooltip = QString::fromUtf8(presets[i].tooltip);
        m_macros.append(m);
    }
    refreshMacroList();
}

void MainWindow::refreshMacroList()
{
    m_macroList->clear();
    for (const auto &m : m_macros) {
        const QString tag = m.isHex ? QStringLiteral("[HEX]") : QStringLiteral("[ASC]");
        auto *item = new QListWidgetItem(QStringLiteral("%1 %2  ->  %3").arg(tag, m.label, m.payload));
        item->setToolTip(m.tooltip.isEmpty() ? m.payload : m.tooltip);
        m_macroList->addItem(item);
    }
}

omni_term_port_cfg_t MainWindow::currentPortConfig() const
{
    omni_term_port_cfg_t cfg;
    cfg.port      = static_cast<omni_term_port_t>(m_portCombo->currentData().toInt());
    bool ok = false;
    uint32_t baud = m_baudCombo->currentText().trimmed().toUInt(&ok);
    cfg.baud_rate = (ok && baud >= 300U) ? baud
                    : ((cfg.port == OMNI_TERM_PORT_RS485_UART2) ? 9600U : 115200U);
    cfg.data_bits = static_cast<uint8_t>(m_bitsCombo->currentData().toUInt());
    cfg.stop_bits = static_cast<uint8_t>(m_stopCombo->currentData().toUInt());
    cfg.parity    = static_cast<omni_uart_parity_t>(m_parityCombo->currentData().toInt());
    return cfg;
}

void MainWindow::updateControlStates()
{
    m_uriEdit->setEnabled(!m_connected);
    m_connectBtn->setText(m_connected ? QStringLiteral("Disconnect") : QStringLiteral("Connect"));
    if (m_actConnect)  m_actConnect->setText(m_connected ? QStringLiteral("&Disconnect") : QStringLiteral("&Connect"));
    if (m_actFlush)    m_actFlush->setEnabled(m_connected);
    if (m_actLoopback) m_actLoopback->setEnabled(m_connected);
    if (m_actSendFile) m_actSendFile->setEnabled(m_connected);

    m_applyBtn->setEnabled(m_connected);
    m_sendBtn->setEnabled(m_connected);
    m_flushBtn->setEnabled(m_connected);
    m_sendFileBtn->setEnabled(m_connected);
    m_loopbackBtn->setEnabled(m_connected);
    m_macroSendBtn->setEnabled(m_connected);
    if (!m_connected && m_repeatCheck->isChecked()) {
        m_repeatCheck->setChecked(false);
    }
}

void MainWindow::updateByteCounters()
{
    m_lblCounters->setText(QStringLiteral("TX: %1 B  |  RX: %2 B").arg(m_txTotal).arg(m_rxTotal));
}

bool MainWindow::eventFilter(QObject *watched, QEvent *event)
{
    if (watched == m_txEdit && event->type() == QEvent::KeyPress) {
        auto *ke = static_cast<QKeyEvent *>(event);
        if (ke->key() == Qt::Key_Up && !m_cmdHistory.isEmpty()) {
            if (m_historyIndex < 0) m_historyIndex = m_cmdHistory.size() - 1;
            else if (m_historyIndex > 0) m_historyIndex--;
            m_txEdit->setText(m_cmdHistory[m_historyIndex]);
            return true;
        }
        if (ke->key() == Qt::Key_Down && !m_cmdHistory.isEmpty()) {
            if (m_historyIndex >= 0 && m_historyIndex + 1 < m_cmdHistory.size()) {
                m_historyIndex++;
                m_txEdit->setText(m_cmdHistory[m_historyIndex]);
            } else {
                m_historyIndex = -1;
                m_txEdit->clear();
            }
            return true;
        }
    }
    return QMainWindow::eventFilter(watched, event);
}

void MainWindow::onConnectClicked()
{
    if (m_connected || m_worker->isRunning()) {
        m_repeatTimer->stop();
        m_repeatCheck->setChecked(false);
        m_connectBtn->setEnabled(false);
        m_worker->stopAndDisconnect();
        m_connectBtn->setEnabled(true);
        return;
    }

    const QString uri = m_uriEdit->text().trimmed();
    if (uri.isEmpty()) {
        QMessageBox::warning(this, QStringLiteral("Missing Target"),
                             QStringLiteral("Enter an OmniPy STM32F4 IP address, Z-Protocol URI, or serial port."));
        return;
    }

    saveSettings();
    m_connectBtn->setEnabled(false);
    m_worker->connectAndStart(uri, currentPortConfig());
}

void MainWindow::onPortChanged(int /*index*/)
{
    const auto port = static_cast<omni_term_port_t>(m_portCombo->currentData().toInt());
    if (port == OMNI_TERM_PORT_RS485_UART2) {
        if (m_baudCombo->currentText() == QStringLiteral("115200")) {
            m_baudCombo->setCurrentText(QStringLiteral("9600"));
        }
        m_transactCheck->setChecked(true);
    } else {
        if (m_baudCombo->currentText() == QStringLiteral("9600")) {
            m_baudCombo->setCurrentText(QStringLiteral("115200"));
        }
        m_transactCheck->setChecked(false);
    }

    syncMenuChecks();
    if (m_connected) {
        onApplyPortConfigClicked();
    }
}

void MainWindow::onApplyPortConfigClicked()
{
    saveSettings();
    syncMenuChecks();
    if (!m_connected) return;
    m_worker->requestApplyConfig(currentPortConfig());
}

bool MainWindow::buildPayloadBytes(const QString &text, bool isHex,
                                   omni_term_eol_t eol, omni_term_crc_t crc,
                                   QByteArray &outBytes, QString &errOut) const
{
    QByteArray raw;
    if (isHex) {
        uint8_t buf[4096];
        const QByteArray utf8 = text.toUtf8();
        int n = omni_term_parse_hex(utf8.constData(), buf, sizeof(buf) - 4U);
        if (n < 0) {
            errOut = QStringLiteral("Invalid HEX string: '%1'").arg(text);
            return false;
        }
        raw = QByteArray(reinterpret_cast<const char *>(buf), n);
    } else {
        raw = text.toUtf8();
    }

    QByteArray framed(raw.size() + 8, '\0');
    if (!raw.isEmpty()) {
        std::memcpy(framed.data(), raw.constData(), static_cast<size_t>(raw.size()));
    }
    const size_t finalLen = omni_term_finalize_frame(
        reinterpret_cast<uint8_t *>(framed.data()),
        static_cast<size_t>(raw.size()),
        static_cast<size_t>(framed.size()),
        eol, crc);
    if (finalLen == 0U && (raw.size() > 0 || eol != OMNI_TERM_EOL_NONE || crc != OMNI_TERM_CRC_NONE)) {
        errOut = QStringLiteral("Failed to finalize transmit frame.");
        return false;
    }
    framed.resize(static_cast<int>(finalLen));
    outBytes = framed;
    return true;
}

void MainWindow::transmitPayload(const QByteArray &bytes, bool transactOverride)
{
    if (!m_connected) {
        m_terminal->appendSystemMessage(QStringLiteral("Not connected to OmniPy STM32F4 board."), true);
        return;
    }
    if (bytes.isEmpty()) return;

    const bool useTransact = transactOverride || m_transactCheck->isChecked();
    const uint32_t timeoutMs = static_cast<uint32_t>(m_transactMsSpin->value());
    m_worker->enqueueSend(bytes, useTransact, timeoutMs);
}

void MainWindow::onSendClicked()
{
    const QString text = m_txEdit->text();
    const bool isHex = (m_txFormatCombo->currentData().toInt() == 1);
    const auto eol = static_cast<omni_term_eol_t>(m_eolCombo->currentData().toInt());
    const auto crc = static_cast<omni_term_crc_t>(m_crcCombo->currentData().toInt());

    QByteArray payload;
    QString err;
    if (!buildPayloadBytes(text, isHex, eol, crc, payload, err)) {
        m_terminal->appendSystemMessage(err, true);
        return;
    }
    if (payload.isEmpty()) return;

    if (!text.isEmpty() && (m_cmdHistory.isEmpty() || m_cmdHistory.last() != text)) {
        m_cmdHistory.append(text);
        if (m_cmdHistory.size() > 100) m_cmdHistory.removeFirst();
    }
    m_historyIndex = -1;

    transmitPayload(payload);
}

void MainWindow::onDirectBytesTyped(const QByteArray &bytes)
{
    if (!m_connected || bytes.isEmpty()) return;
    m_worker->enqueueSend(bytes, false, 0U);
}

void MainWindow::onSendFileClicked()
{
    if (!m_connected) return;
    const QString path = QFileDialog::getOpenFileName(
        this, QStringLiteral("Send File over STM32F4 UART / RS485"), QString(),
        QStringLiteral("All Files (*);;Text / Script (*.txt *.csv *.at);;Binary (*.bin *.hex)"));
    if (path.isEmpty()) return;

    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) {
        QMessageBox::warning(this, QStringLiteral("Read Failed"),
                             QStringLiteral("Could not open %1").arg(path));
        return;
    }
    const QByteArray data = f.readAll();
    if (data.isEmpty()) return;

    m_terminal->appendSystemMessage(
        QStringLiteral("Transmitting file '%1' (%2 bytes)...").arg(path).arg(data.size()));
    m_worker->enqueueSend(data, false, 0U);
}

void MainWindow::onSaveLogClicked()
{
    const QString defName = QStringLiteral("serial_log_%1.txt")
                                .arg(QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd_HHmmss")));
    const QString path = QFileDialog::getSaveFileName(
        this, QStringLiteral("Save Terminal Log or Raw RX Capture"), defName,
        QStringLiteral("Terminal Text Log (*.txt);;Raw RX Binary (*.bin);;All Files (*)"));
    if (path.isEmpty()) return;

    QFile f(path);
    if (!f.open(QIODevice::WriteOnly)) {
        QMessageBox::warning(this, QStringLiteral("Save Failed"),
                             QStringLiteral("Could not write %1").arg(path));
        return;
    }

    if (path.endsWith(QStringLiteral(".bin"), Qt::CaseInsensitive)) {
        f.write(m_rawRxCapture);
        m_terminal->appendSystemMessage(
            QStringLiteral("Saved %1 raw RX bytes to %2").arg(m_rawRxCapture.size()).arg(path));
    } else {
        f.write(m_terminal->toPlainText().toUtf8());
        m_terminal->appendSystemMessage(QStringLiteral("Saved terminal log to %1").arg(path));
    }
}

void MainWindow::onFlushClicked()
{
    if (!m_connected) return;
    m_worker->requestFlush();
}

void MainWindow::onLoopbackClicked()
{
    if (!m_connected) return;
    m_loopbackBtn->setEnabled(false);
    m_worker->requestLoopbackTest();
}

void MainWindow::onDisplayModeChanged(int /*index*/)
{
    m_terminal->setDisplayMode(static_cast<TerminalDisplayMode>(m_displayModeCombo->currentData().toInt()));
}

void MainWindow::onDecoderModeChanged(int /*index*/)
{
    const auto mode = static_cast<omni_custom_decoder_id_t>(m_decoderCombo->currentData().toInt());
    omni_custom_ctx_init(&m_customCtx, mode);
}

void MainWindow::onRepeatToggled(bool checked)
{
    if (checked) {
        if (!m_connected) {
            m_repeatCheck->setChecked(false);
            return;
        }
        m_repeatTimer->start(m_repeatMsSpin->value());
        onRepeatTimeout();
    } else {
        m_repeatTimer->stop();
    }
}

void MainWindow::onRepeatTimeout()
{
    if (!m_connected) {
        m_repeatTimer->stop();
        m_repeatCheck->setChecked(false);
        return;
    }
    onSendClicked();
}

void MainWindow::onResetCountersClicked()
{
    m_txTotal = 0;
    m_rxTotal = 0;
    updateByteCounters();
}

void MainWindow::onMacroDoubleClicked()
{
    onMacroSendSelected();
}

void MainWindow::onMacroSendSelected()
{
    const int row = m_macroList->currentRow();
    if (row < 0 || row >= m_macros.size()) return;
    const MacroCommand &m = m_macros[row];

    QByteArray payload;
    QString err;
    if (!buildPayloadBytes(m.payload, m.isHex, m.eol, m.crcMode, payload, err)) {
        m_terminal->appendSystemMessage(err, true);
        return;
    }
    transmitPayload(payload);
}

bool MainWindow::editMacroDialog(MacroCommand &macro, const QString &title)
{
    QDialog dlg(this);
    dlg.setWindowTitle(title);
    dlg.setMinimumWidth(420);

    auto *form = new QFormLayout(&dlg);
    auto *edLabel   = new QLineEdit(macro.label, &dlg);
    auto *edPayload = new QLineEdit(macro.payload, &dlg);
    auto *cbFormat  = new QComboBox(&dlg);
    cbFormat->addItem(QStringLiteral("ASCII"), 0);
    cbFormat->addItem(QStringLiteral("HEX"),   1);
    cbFormat->setCurrentIndex(macro.isHex ? 1 : 0);

    auto *cbEol = new QComboBox(&dlg);
    cbEol->addItem(QStringLiteral("None"),  static_cast<int>(OMNI_TERM_EOL_NONE));
    cbEol->addItem(QStringLiteral("CR"),    static_cast<int>(OMNI_TERM_EOL_CR));
    cbEol->addItem(QStringLiteral("LF"),    static_cast<int>(OMNI_TERM_EOL_LF));
    cbEol->addItem(QStringLiteral("CR+LF"), static_cast<int>(OMNI_TERM_EOL_CRLF));
    cbEol->setCurrentIndex(static_cast<int>(macro.eol));

    auto *cbCrc = new QComboBox(&dlg);
    cbCrc->addItem(QStringLiteral("None"),         static_cast<int>(OMNI_TERM_CRC_NONE));
    cbCrc->addItem(QStringLiteral("Modbus CRC16"), static_cast<int>(OMNI_TERM_CRC_MODBUS_LE));
    cbCrc->addItem(QStringLiteral("OSDP CRC16"),   static_cast<int>(OMNI_TERM_CRC_OSDP_LE));
    cbCrc->addItem(QStringLiteral("XOR8"),         static_cast<int>(OMNI_TERM_CRC_XOR8));
    cbCrc->setCurrentIndex(static_cast<int>(macro.crcMode));

    auto *edTip = new QLineEdit(macro.tooltip, &dlg);

    form->addRow(QStringLiteral("Button Name:"), edLabel);
    form->addRow(QStringLiteral("Format:"),      cbFormat);
    form->addRow(QStringLiteral("Payload:"),     edPayload);
    form->addRow(QStringLiteral("Line Ending:"), cbEol);
    form->addRow(QStringLiteral("Append CRC:"),  cbCrc);
    form->addRow(QStringLiteral("Description:"), edTip);

    auto *btns = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dlg);
    form->addRow(btns);
    connect(btns, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    connect(btns, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);

    if (dlg.exec() != QDialog::Accepted) return false;
    if (edLabel->text().trimmed().isEmpty()) return false;

    macro.label   = edLabel->text().trimmed();
    macro.payload = edPayload->text();
    macro.isHex   = (cbFormat->currentIndex() == 1);
    macro.eol     = static_cast<omni_term_eol_t>(cbEol->currentData().toInt());
    macro.crcMode = static_cast<omni_term_crc_t>(cbCrc->currentData().toInt());
    macro.tooltip = edTip->text().trimmed();
    return true;
}

void MainWindow::onMacroAddClicked()
{
    MacroCommand m;
    m.label   = QStringLiteral("Custom Cmd");
    m.payload = QStringLiteral("PING");
    m.isHex   = false;
    m.eol     = OMNI_TERM_EOL_CRLF;
    m.crcMode = OMNI_TERM_CRC_NONE;
    if (editMacroDialog(m, QStringLiteral("Add Custom Macro Command"))) {
        m_macros.append(m);
        refreshMacroList();
    }
}

void MainWindow::onMacroEditClicked()
{
    const int row = m_macroList->currentRow();
    if (row < 0 || row >= m_macros.size()) return;
    if (editMacroDialog(m_macros[row], QStringLiteral("Edit Macro Command"))) {
        refreshMacroList();
        m_macroList->setCurrentRow(row);
    }
}

void MainWindow::onMacroRemoveClicked()
{
    const int row = m_macroList->currentRow();
    if (row < 0 || row >= m_macros.size()) return;
    m_macros.removeAt(row);
    refreshMacroList();
}

void MainWindow::onMacroSaveJsonClicked()
{
    const QString path = QFileDialog::getSaveFileName(
        this, QStringLiteral("Save Custom Macro Bank"), QStringLiteral("omnipy_macros.json"),
        QStringLiteral("JSON File (*.json);;All Files (*)"));
    if (path.isEmpty()) return;

    QJsonArray arr;
    for (const auto &m : m_macros) {
        QJsonObject obj;
        obj[QStringLiteral("label")]   = m.label;
        obj[QStringLiteral("payload")] = m.payload;
        obj[QStringLiteral("isHex")]   = m.isHex;
        obj[QStringLiteral("eol")]     = static_cast<int>(m.eol);
        obj[QStringLiteral("crcMode")] = static_cast<int>(m.crcMode);
        obj[QStringLiteral("tooltip")] = m.tooltip;
        arr.append(obj);
    }

    QFile f(path);
    if (!f.open(QIODevice::WriteOnly)) {
        QMessageBox::warning(this, QStringLiteral("Save Error"), QStringLiteral("Cannot write %1").arg(path));
        return;
    }
    f.write(QJsonDocument(arr).toJson(QJsonDocument::Indented));
    m_terminal->appendSystemMessage(QStringLiteral("Saved %1 custom macros to %2").arg(m_macros.size()).arg(path));
}

void MainWindow::onMacroLoadJsonClicked()
{
    const QString path = QFileDialog::getOpenFileName(
        this, QStringLiteral("Load Custom Macro Bank"), QString(),
        QStringLiteral("JSON File (*.json);;All Files (*)"));
    if (path.isEmpty()) return;

    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) {
        QMessageBox::warning(this, QStringLiteral("Open Error"), QStringLiteral("Cannot read %1").arg(path));
        return;
    }

    const QJsonDocument doc = QJsonDocument::fromJson(f.readAll());
    if (!doc.isArray()) {
        QMessageBox::warning(this, QStringLiteral("Invalid JSON"), QStringLiteral("Expected a JSON array of macros."));
        return;
    }

    QVector<MacroCommand> loaded;
    for (const auto &v : doc.array()) {
        if (!v.isObject()) continue;
        const QJsonObject obj = v.toObject();
        MacroCommand m;
        m.label   = obj.value(QStringLiteral("label")).toString();
        m.payload = obj.value(QStringLiteral("payload")).toString();
        m.isHex   = obj.value(QStringLiteral("isHex")).toBool(false);
        m.eol     = static_cast<omni_term_eol_t>(obj.value(QStringLiteral("eol")).toInt(0));
        m.crcMode = static_cast<omni_term_crc_t>(obj.value(QStringLiteral("crcMode")).toInt(0));
        m.tooltip = obj.value(QStringLiteral("tooltip")).toString();
        if (!m.label.isEmpty()) loaded.append(m);
    }

    if (!loaded.isEmpty()) {
        m_macros = loaded;
        refreshMacroList();
        m_terminal->appendSystemMessage(QStringLiteral("Loaded %1 custom macros from %2").arg(m_macros.size()).arg(path));
    }
}

void MainWindow::onConnectedChanged(bool connected, const QString &boardVersion, const QString &portSummary)
{
    m_connected = connected;
    m_connectBtn->setEnabled(true);
    if (connected) {
        m_lblConnStatus->setText(QStringLiteral("Connected: %1").arg(boardVersion));
        m_lblPortStatus->setText(portSummary);
    } else {
        m_lblConnStatus->setText(QStringLiteral("Disconnected"));
    }
    updateControlStates();
}

void MainWindow::onConfigApplied(const omni_term_port_cfg_t & /*cfg*/, const QString &portSummary)
{
    m_lblPortStatus->setText(portSummary);
    syncMenuChecks();
}

void MainWindow::onRxReceived(const QByteArray &data)
{
    if (data.isEmpty()) return;
    m_rxTotal += static_cast<uint64_t>(data.size());
    updateByteCounters();

    if (m_rawRxCapture.size() < 4 * 1024 * 1024) {
        m_rawRxCapture.append(data);
    }

    m_terminal->appendData(data, false);

    /* Feed live RX bytes into user's custom protocol hook */
    char decoded[1024] = { 0 };
    const auto port = static_cast<omni_term_port_t>(m_portCombo->currentData().toInt());
    if (omni_custom_on_rx(&m_customCtx, port,
                          reinterpret_cast<const uint8_t *>(data.constData()),
                          static_cast<size_t>(data.size()),
                          decoded, sizeof(decoded))) {
        m_decodedBox->appendPlainText(QString::fromUtf8(decoded).trimmed());
    }
}

void MainWindow::onTxSent(const QByteArray &data)
{
    if (data.isEmpty()) return;
    m_txTotal += static_cast<uint64_t>(data.size());
    updateByteCounters();

    if (m_localEchoCheck->isChecked()) {
        m_terminal->appendData(data, true);
    }
}

void MainWindow::onStatusMessage(const QString &msg)
{
    m_terminal->appendSystemMessage(msg, false);
}

void MainWindow::onErrorOccurred(const QString &err)
{
    m_connectBtn->setEnabled(true);
    m_terminal->appendSystemMessage(err, true);
}

void MainWindow::onLoopbackFinished(bool ok, const QString &detail)
{
    m_loopbackBtn->setEnabled(m_connected);
    m_terminal->appendSystemMessage(detail, !ok);
}
