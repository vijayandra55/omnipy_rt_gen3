#include "mainwindow.hpp"

#include <QAbstractItemView>
#include <QAction>
#include <QApplication>
#include <QCheckBox>
#include <QClipboard>
#include <QComboBox>
#include <QFile>
#include <QFileDialog>
#include <QGridLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QScrollBar>
#include <QSettings>
#include <QSpinBox>
#include <QSplitter>
#include <QStatusBar>
#include <QStyle>
#include <QTabWidget>
#include <QTableWidget>
#include <QTableWidgetItem>
#include <QTextStream>
#include <QTimer>
#include <QVBoxLayout>

static QString htmlEscape(const QString &s)
{
    QString out = s;
    out.replace(QLatin1Char('&'), QStringLiteral("&amp;"));
    out.replace(QLatin1Char('<'), QStringLiteral("&lt;"));
    out.replace(QLatin1Char('>'), QStringLiteral("&gt;"));
    return out;
}

static QString csvEscape(const QString &s)
{
    QString out = s;
    out.replace(QLatin1Char('"'), QStringLiteral("\"\""));
    return QLatin1Char('"') + out + QLatin1Char('"');
}

static const char *kSdkExampleCode =
    "#include \"omni_udp_listener_sdk.h\"\n"
    "#include <stdio.h>\n"
    "\n"
    "int main(void) {\n"
    "    char err[256] = {0};\n"
    "    /* 1. Listen for OmniPy UDP broadcasts on 0.0.0.0:15556 */\n"
    "    omni_udp_listener_t *rx = omni_udp_listener_open(\"0.0.0.0\", 15556, true, err, sizeof(err));\n"
    "    if (!rx) {\n"
    "        fprintf(stderr, \"Bind failed: %s\\n\", err);\n"
    "        return 1;\n"
    "    }\n"
    "\n"
    "    omni_udp_packet_t pkt;\n"
    "    omni_udp_decoded_t dec;\n"
    "    if (omni_udp_listener_recv(rx, &pkt, 5000) == OMNI_UDP_OK) {\n"
    "        omni_udp_decode_packet(pkt.data, pkt.len, &dec);\n"
    "        printf(\"Discovered %s [%s] %s\\n\", pkt.src_ip, omni_udp_format_name(dec.format), dec.label);\n"
    "\n"
    "        /* 2. Glow LEDs (L2..L7) & Relay K1 on the selected board over Z-UDP :15555 */\n"
    "        omni_device_t *board = omni_connect_udp(pkt.src_ip, OMNI_Z_DEFAULT_PORT);\n"
    "        if (board) {\n"
    "            for (uint8_t i = 0; i < 6; ++i) omni_led_set(board, i, 1, NULL);\n"
    "            omni_relay_k1_on(board);\n"
    "            omni_sleep_ms(1500);\n"
    "            omni_relay_k1_off(board);\n"
    "            for (uint8_t i = 0; i < 6; ++i) omni_led_set(board, i, 0, NULL);\n"
    "            omni_disconnect(board);\n"
    "        }\n"
    "    }\n"
    "    omni_udp_listener_close(rx);\n"
    "    return 0;\n"
    "}\n";

MainWindow::MainWindow(bool persistSettings, QWidget *parent)
    : QMainWindow(parent)
    , m_persistSettings(persistSettings)
{
    setupMenuBar();
    setupUi();

    m_worker = new ListenerWorker();
    m_worker->moveToThread(&m_workerThread);
    connect(&m_workerThread, &QThread::finished, m_worker, &QObject::deleteLater);

    connect(m_worker, &ListenerWorker::listeningChanged, this, &MainWindow::onListeningChanged);
    connect(m_worker, &ListenerWorker::packetReceived,   this, &MainWindow::onPacketReceived);
    connect(m_worker, &ListenerWorker::logMessage,       this, &MainWindow::onLogMessage);

    m_workerThread.start();

    m_boardIoWorker = new BoardIoWorker();
    m_boardIoWorker->moveToThread(&m_boardIoThread);
    connect(&m_boardIoThread, &QThread::finished, m_boardIoWorker, &QObject::deleteLater);

    connect(m_boardIoWorker, &BoardIoWorker::boardStatusUpdated, this, &MainWindow::onBoardStatusUpdated);
    connect(m_boardIoWorker, &BoardIoWorker::logMessage,         this, &MainWindow::onLogMessage);

    m_boardIoThread.start();

    m_expireTimer = new QTimer(this);
    m_expireTimer->setInterval(1000);
    connect(m_expireTimer, &QTimer::timeout, this, &MainWindow::onExpireTick);
    m_expireTimer->start();

    populateBindInterfaces();
    if (m_persistSettings) {
        loadSettings();
    }

    onTestFormatChanged(m_testFmtCombo->currentIndex());
    rebuildDeviceViews();
    applyStyles();
    updateUiEnabledState();

    onLogMessage(LISTENER_LOG_INFO,
                 QStringLiteral("OmniPy UDP Broadcast Listener ready (default port %1). "
                                "Selecting a discovered board glows its LEDs / Relay K1 over Z-Protocol (:%2).")
                     .arg(OMNI_UDP_DEFAULT_BROADCAST_PORT)
                     .arg(configuredCtrlPort()));
}

MainWindow::~MainWindow()
{
    if (m_persistSettings) {
        saveSettings();
    }
    if (m_boardIoWorker) {
        QMetaObject::invokeMethod(m_boardIoWorker, "shutdownAndTurnOff", Qt::BlockingQueuedConnection);
    }
    m_boardIoThread.quit();
    m_boardIoThread.wait(3000);

    if (m_worker) {
        QMetaObject::invokeMethod(m_worker, "stopListening", Qt::BlockingQueuedConnection);
    }
    m_workerThread.quit();
    m_workerThread.wait(3000);
}

void MainWindow::setupMenuBar()
{
    QMenu *fileMenu = menuBar()->addMenu(QStringLiteral("&File"));
    m_actStartStop = fileMenu->addAction(QStringLiteral("Start Listening"), this, &MainWindow::onStartStopClicked);
    fileMenu->addAction(QStringLiteral("Glow Selected Board (LED / Relay)"), this, &MainWindow::onGlowNowClicked);
    fileMenu->addAction(QStringLiteral("Turn Selected Board Outputs OFF"), this, &MainWindow::onBoardAllOffClicked);
    fileMenu->addSeparator();
    fileMenu->addAction(QStringLiteral("Clear Discovered List"), this, &MainWindow::onClearListClicked);
    fileMenu->addAction(QStringLiteral("Export Discovered Devices..."), this, &MainWindow::onExportDevicesClicked);
    fileMenu->addSeparator();
    fileMenu->addAction(QStringLiteral("E&xit"), this, &QWidget::close);

    QMenu *viewMenu = menuBar()->addMenu(QStringLiteral("&View"));
    m_actDarkTheme = viewMenu->addAction(QStringLiteral("Dark Theme"));
    m_actDarkTheme->setCheckable(true);
    m_actDarkTheme->setChecked(false);
    connect(m_actDarkTheme, &QAction::toggled, this, [this](bool dark) {
        if (m_darkTheme != dark) {
            m_darkTheme = dark;
            applyStyles();
        }
    });

    m_actAutoGlow = viewMenu->addAction(QStringLiteral("Auto-Glow LED/Relay on Board Select"));
    m_actAutoGlow->setCheckable(true);
    m_actAutoGlow->setChecked(true);
    connect(m_actAutoGlow, &QAction::toggled, this, [this](bool enabled) {
        if (m_autoGlowChk && m_autoGlowChk->isChecked() != enabled) {
            m_autoGlowChk->setChecked(enabled);
        }
    });

    m_actAutoExpire = viewMenu->addAction(QStringLiteral("Auto-Expire Stale Devices"));
    m_actAutoExpire->setCheckable(true);
    m_actAutoExpire->setChecked(false);
    connect(m_actAutoExpire, &QAction::toggled, this, [this](bool enabled) {
        if (m_autoExpireChk && m_autoExpireChk->isChecked() != enabled) {
            m_autoExpireChk->setChecked(enabled);
        }
    });
}

void MainWindow::setupUi()
{
    setWindowTitle(QStringLiteral("OmniPy UDP Broadcast Listener — Device Discovery & Board LED/Relay Identify"));
    resize(1200, 840);

    auto *central = new QWidget(this);
    auto *rootLay = new QVBoxLayout(central);
    rootLay->setContentsMargins(10, 8, 10, 8);
    rootLay->setSpacing(8);

    /* =====================================================================
     * 1. UDP Broadcast Listener Control Bar
     * ===================================================================== */
    auto *listenBox = new QGroupBox(QStringLiteral("UDP Broadcast Listener Configuration (Self-Contained C11 SDK)"));
    auto *listenRow = new QHBoxLayout(listenBox);
    listenRow->setContentsMargins(10, 6, 10, 6);
    listenRow->setSpacing(8);

    m_bindIpCombo = new QComboBox();
    m_bindIpCombo->setEditable(true);
    m_bindIpCombo->setMinimumWidth(250);
    m_bindIpCombo->setToolTip(QStringLiteral(
        "Bind IPv4 address. Keep 0.0.0.0 (All Interfaces) to receive 255.255.255.255 limited broadcasts on Linux."));

    m_refreshIfBtn = new QPushButton(QStringLiteral("Refresh"));
    m_refreshIfBtn->setToolTip(QStringLiteral("Re-scan local network interfaces"));

    m_portSpin = new QSpinBox();
    m_portSpin->setRange(1, 65535);
    m_portSpin->setValue(static_cast<int>(OMNI_UDP_DEFAULT_BROADCAST_PORT));
    m_portSpin->setMinimumWidth(85);
    m_portSpin->setToolTip(QStringLiteral("UDP port to listen on (default: 15556 = OmniPy broadcast beacon port)"));

    m_reusePortChk = new QCheckBox(QStringLiteral("SO_REUSEPORT"));
    m_reusePortChk->setChecked(true);
    m_reusePortChk->setToolTip(QStringLiteral("Allow sharing the UDP broadcast port with other local listeners"));

    m_listenBtn = new QPushButton(QStringLiteral("Start Listening"));
    m_listenBtn->setObjectName(QStringLiteral("primaryBtn"));
    m_listenBtn->setMinimumWidth(125);

    m_statusBadge = new QLabel(QStringLiteral("STOPPED"));
    m_statusBadge->setObjectName(QStringLiteral("badgeMuted"));
    m_statusBadge->setMinimumWidth(165);
    m_statusBadge->setAlignment(Qt::AlignCenter);

    m_themeBtn = new QPushButton(QStringLiteral("Dark Theme"));

    listenRow->addWidget(new QLabel(QStringLiteral("Bind IP:")));
    listenRow->addWidget(m_bindIpCombo, 1);
    listenRow->addWidget(m_refreshIfBtn);
    listenRow->addWidget(new QLabel(QStringLiteral("UDP Port:")));
    listenRow->addWidget(m_portSpin);
    listenRow->addWidget(m_reusePortChk);
    listenRow->addWidget(m_listenBtn);
    listenRow->addWidget(m_statusBadge);
    listenRow->addWidget(m_themeBtn);

    rootLay->addWidget(listenBox);

    /* =====================================================================
     * 2. Discovered Broadcast Senders — Combo Box List (Primary Feature)
     * ===================================================================== */
    auto *comboBoxGroup = new QGroupBox(QStringLiteral("Discovered Broadcast Senders — Live Combo List (Deduplicated by Source IP)"));
    auto *comboVBox = new QVBoxLayout(comboBoxGroup);
    comboVBox->setContentsMargins(10, 6, 10, 8);
    comboVBox->setSpacing(6);

    auto *comboTopRow = new QHBoxLayout();
    comboTopRow->setSpacing(8);

    m_deviceCombo = new QComboBox();
    m_deviceCombo->setObjectName(QStringLiteral("deviceCombo"));
    m_deviceCombo->setMinimumHeight(32);
    m_deviceCombo->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    m_deviceCombo->setToolTip(QStringLiteral(
        "Each unique sender IP that transmits a UDP broadcast packet appears here and updates live in place."));

    m_deviceCountBadge = new QLabel(QStringLiteral("0 devices"));
    m_deviceCountBadge->setObjectName(QStringLiteral("badgeRunning"));
    m_deviceCountBadge->setMinimumWidth(86);
    m_deviceCountBadge->setAlignment(Qt::AlignCenter);

    m_pktCountBadge = new QLabel(QStringLiteral("0 pkts"));
    m_pktCountBadge->setObjectName(QStringLiteral("badgeMuted"));
    m_pktCountBadge->setMinimumWidth(82);
    m_pktCountBadge->setAlignment(Qt::AlignCenter);

    m_copyIpBtn = new QPushButton(QStringLiteral("Copy IP"));
    m_copyIpBtn->setToolTip(QStringLiteral("Copy selected sender's IP address to clipboard"));

    m_copyUriBtn = new QPushButton(QStringLiteral("Copy Z-UDP URI"));
    m_copyUriBtn->setToolTip(QStringLiteral("Copy zudp://<selected_ip>:15555 for OmniPy GUI apps"));

    m_removeBtn = new QPushButton(QStringLiteral("Remove"));
    m_removeBtn->setToolTip(QStringLiteral("Remove currently selected sender from combo list"));

    m_clearListBtn = new QPushButton(QStringLiteral("Clear List"));
    m_clearListBtn->setObjectName(QStringLiteral("dangerBtn"));
    m_clearListBtn->setToolTip(QStringLiteral("Clear all discovered devices from combo list and table"));

    comboTopRow->addWidget(new QLabel(QStringLiteral("Selected Device:")));
    comboTopRow->addWidget(m_deviceCombo, 1);
    comboTopRow->addWidget(m_deviceCountBadge);
    comboTopRow->addWidget(m_pktCountBadge);
    comboTopRow->addWidget(m_copyIpBtn);
    comboTopRow->addWidget(m_copyUriBtn);
    comboTopRow->addWidget(m_removeBtn);
    comboTopRow->addWidget(m_clearListBtn);

    auto *comboFilterRow = new QHBoxLayout();
    comboFilterRow->setSpacing(10);

    m_filterCombo = new QComboBox();
    m_filterCombo->addItem(QStringLiteral("All Formats"),       0);
    m_filterCombo->addItem(QStringLiteral("Z-Protocol Only"),   static_cast<int>(OMNI_UDP_FMT_ZPROTO));
    m_filterCombo->addItem(QStringLiteral("JSON Only"),         static_cast<int>(OMNI_UDP_FMT_JSON));
    m_filterCombo->addItem(QStringLiteral("Plain Text Only"),   static_cast<int>(OMNI_UDP_FMT_TEXT));
    m_filterCombo->addItem(QStringLiteral("Binary / Hex Only"), static_cast<int>(OMNI_UDP_FMT_BINARY));
    m_filterCombo->setMinimumWidth(145);

    m_autoExpireChk = new QCheckBox(QStringLiteral("Auto-expire inactive senders after"));
    m_autoExpireChk->setChecked(false);

    m_expireSecSpin = new QSpinBox();
    m_expireSecSpin->setRange(5, 3600);
    m_expireSecSpin->setValue(30);
    m_expireSecSpin->setSuffix(QStringLiteral(" s"));
    m_expireSecSpin->setEnabled(false);

    auto *hintLbl = new QLabel(QStringLiteral(
        "Tip: Selecting a sender in the combo list syncs the table & packet inspector below."));
    hintLbl->setObjectName(QStringLiteral("hintLabel"));

    comboFilterRow->addWidget(new QLabel(QStringLiteral("Filter:")));
    comboFilterRow->addWidget(m_filterCombo);
    comboFilterRow->addSpacing(8);
    comboFilterRow->addWidget(m_autoExpireChk);
    comboFilterRow->addWidget(m_expireSecSpin);
    comboFilterRow->addStretch(1);
    comboFilterRow->addWidget(hintLbl);

    comboVBox->addLayout(comboTopRow);
    comboVBox->addLayout(comboFilterRow);
    rootLay->addWidget(comboBoxGroup);

    /* =====================================================================
     * 2b. Selected Board LED & Relay K1 Identify Bar
     * ===================================================================== */
    auto *boardIoBox = new QGroupBox(QStringLiteral("Selected Board Hardware Identify — LEDs (L2..L7) && Relay K1 (PD7 / J6)"));
    auto *boardIoVBox = new QVBoxLayout(boardIoBox);
    boardIoVBox->setContentsMargins(10, 6, 10, 6);
    boardIoVBox->setSpacing(6);

    auto *ioCtrlRow = new QHBoxLayout();
    ioCtrlRow->setSpacing(8);

    m_autoGlowChk = new QCheckBox(QStringLiteral("Auto-Glow on Select"));
    m_autoGlowChk->setChecked(true);
    m_autoGlowChk->setToolTip(QStringLiteral(
        "Automatically turn ON the selected LEDs / Relay K1 on the chosen board and turn OFF the previous board."));

    m_glowLedsChk = new QCheckBox(QStringLiteral("LEDs:"));
    m_glowLedsChk->setChecked(true);
    m_glowLedsChk->setToolTip(QStringLiteral("Glow on-board LEDs (L2..L7 on PD15..PD10) when a board is selected"));

    m_glowLedPatternCombo = new QComboBox();
    m_glowLedPatternCombo->addItem(QStringLiteral("All (L2–L7)"),          0x3F);
    m_glowLedPatternCombo->addItem(QStringLiteral("L2 (PD15)"),            0x01);
    m_glowLedPatternCombo->addItem(QStringLiteral("L3 (PD14)"),            0x02);
    m_glowLedPatternCombo->addItem(QStringLiteral("L4 (PD13)"),            0x04);
    m_glowLedPatternCombo->addItem(QStringLiteral("L5 (PD12)"),            0x08);
    m_glowLedPatternCombo->addItem(QStringLiteral("L6 (PD11)"),            0x10);
    m_glowLedPatternCombo->addItem(QStringLiteral("L7 (PD10)"),            0x20);
    m_glowLedPatternCombo->addItem(QStringLiteral("Alternating (L2,4,6)"), 0x15);
    m_glowLedPatternCombo->setMinimumWidth(135);

    m_glowRelayChk = new QCheckBox(QStringLiteral("Relay K1"));
    m_glowRelayChk->setChecked(true);
    m_glowRelayChk->setToolTip(QStringLiteral("Energize mechanical Relay K1 (PD7 / J6: COM <-> NO) on the selected board"));

    m_ctrlProtoCombo = new QComboBox();
    m_ctrlProtoCombo->addItem(QStringLiteral("Z-UDP"), 0);
    m_ctrlProtoCombo->addItem(QStringLiteral("Z-TCP"), 1);
    m_ctrlProtoCombo->setMinimumWidth(72);
    m_ctrlProtoCombo->setToolTip(QStringLiteral("Z-Protocol transport for board LED/Relay control"));

    m_ctrlPortSpin = new QSpinBox();
    m_ctrlPortSpin->setRange(1, 65535);
    m_ctrlPortSpin->setValue(static_cast<int>(OMNI_Z_DEFAULT_PORT));
    m_ctrlPortSpin->setMinimumWidth(78);
    m_ctrlPortSpin->setToolTip(QStringLiteral("OmniPy Z-Protocol control port (default: 15555)"));

    m_glowNowBtn = new QPushButton(QStringLiteral("Glow / Identify"));
    m_glowNowBtn->setObjectName(QStringLiteral("activeBtn"));
    m_glowNowBtn->setToolTip(QStringLiteral("Immediately glow LEDs / Relay K1 on the currently selected board"));

    m_boardOffBtn = new QPushButton(QStringLiteral("All OFF"));
    m_boardOffBtn->setObjectName(QStringLiteral("dangerBtn"));
    m_boardOffBtn->setToolTip(QStringLiteral("Turn OFF all 6 LEDs (L2..L7) and Relay K1 on the selected board"));

    m_boardIoBadge = new QLabel(QStringLiteral("IDLE"));
    m_boardIoBadge->setObjectName(QStringLiteral("badgeMuted"));
    m_boardIoBadge->setMinimumWidth(145);
    m_boardIoBadge->setAlignment(Qt::AlignCenter);

    ioCtrlRow->addWidget(m_autoGlowChk);
    ioCtrlRow->addSpacing(6);
    ioCtrlRow->addWidget(m_glowLedsChk);
    ioCtrlRow->addWidget(m_glowLedPatternCombo);
    ioCtrlRow->addWidget(m_glowRelayChk);
    ioCtrlRow->addSpacing(6);
    ioCtrlRow->addWidget(new QLabel(QStringLiteral("Ctrl:")));
    ioCtrlRow->addWidget(m_ctrlProtoCombo);
    ioCtrlRow->addWidget(m_ctrlPortSpin);
    ioCtrlRow->addStretch(1);
    ioCtrlRow->addWidget(m_glowNowBtn);
    ioCtrlRow->addWidget(m_boardOffBtn);
    ioCtrlRow->addWidget(m_boardIoBadge);

    m_boardIndicator = new BoardIndicatorWidget(boardIoBox);

    boardIoVBox->addLayout(ioCtrlRow);
    boardIoVBox->addWidget(m_boardIndicator);
    rootLay->addWidget(boardIoBox);

    /* =====================================================================
     * 3. Main Vertical Splitter: (Table + Inspector) / (Test Sender + Log)
     * ===================================================================== */
    auto *mainVSplit = new QSplitter(Qt::Vertical);

    auto *topHSplit = new QSplitter(Qt::Horizontal);

    /* Left: Discovered Senders Table */
    auto *tableBox = new QGroupBox(QStringLiteral("Discovered Senders Table"));
    auto *tableLay = new QVBoxLayout(tableBox);
    tableLay->setContentsMargins(8, 6, 8, 8);

    m_deviceTable = new QTableWidget(0, 8);
    m_deviceTable->setHorizontalHeaderLabels({
        QStringLiteral("Source IP"),
        QStringLiteral("Src Port"),
        QStringLiteral("Format"),
        QStringLiteral("Label / Device"),
        QStringLiteral("Packets"),
        QStringLiteral("Last Seen"),
        QStringLiteral("Bytes"),
        QStringLiteral("LED / Relay")
    });
    m_deviceTable->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_deviceTable->setSelectionMode(QAbstractItemView::SingleSelection);
    m_deviceTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_deviceTable->setAlternatingRowColors(true);
    m_deviceTable->verticalHeader()->setVisible(false);
    m_deviceTable->verticalHeader()->setDefaultSectionSize(24);
    m_deviceTable->horizontalHeader()->setStretchLastSection(false);
    m_deviceTable->horizontalHeader()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
    m_deviceTable->horizontalHeader()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
    m_deviceTable->horizontalHeader()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
    m_deviceTable->horizontalHeader()->setSectionResizeMode(3, QHeaderView::Stretch);
    m_deviceTable->horizontalHeader()->setSectionResizeMode(4, QHeaderView::ResizeToContents);
    m_deviceTable->horizontalHeader()->setSectionResizeMode(5, QHeaderView::ResizeToContents);
    m_deviceTable->horizontalHeader()->setSectionResizeMode(6, QHeaderView::ResizeToContents);
    m_deviceTable->horizontalHeader()->setSectionResizeMode(7, QHeaderView::ResizeToContents);

    tableLay->addWidget(m_deviceTable);
    topHSplit->addWidget(tableBox);

    /* Right: Selected Sender Packet Inspector */
    auto *inspBox = new QGroupBox(QStringLiteral("Selected Sender — Latest Broadcast Packet Inspector"));
    auto *inspLay = new QVBoxLayout(inspBox);
    inspLay->setContentsMargins(8, 6, 8, 8);
    inspLay->setSpacing(6);

    auto *metaGrid = new QGridLayout();
    metaGrid->setHorizontalSpacing(10);
    metaGrid->setVerticalSpacing(4);

    m_detSrcLbl = new QLabel(QStringLiteral("Source: —"));
    m_detSrcLbl->setObjectName(QStringLiteral("sdkCallBadge"));

    m_detFmtBadge = new QLabel(QStringLiteral("NO SELECTION"));
    m_detFmtBadge->setObjectName(QStringLiteral("badgeMuted"));
    m_detFmtBadge->setAlignment(Qt::AlignCenter);
    m_detFmtBadge->setMinimumWidth(100);

    m_detTimingLbl = new QLabel(QStringLiteral("First Seen: —  |  Last Seen: —"));
    m_detStatsLbl  = new QLabel(QStringLiteral("Packets: 0  |  Latest Size: 0 B  |  Total: 0 B"));

    metaGrid->addWidget(m_detSrcLbl,    0, 0);
    metaGrid->addWidget(m_detFmtBadge,  0, 1);
    metaGrid->addWidget(m_detTimingLbl, 1, 0, 1, 2);
    metaGrid->addWidget(m_detStatsLbl,  2, 0, 1, 2);
    metaGrid->setColumnStretch(0, 1);

    inspLay->addLayout(metaGrid);

    m_inspectTabs = new QTabWidget();

    m_decodedView = new QPlainTextEdit();
    m_decodedView->setObjectName(QStringLiteral("monoBox"));
    m_decodedView->setReadOnly(true);
    m_decodedView->setPlaceholderText(QStringLiteral("Decoded Z-Protocol / JSON / Text payload will appear here."));

    m_hexView = new QPlainTextEdit();
    m_hexView->setObjectName(QStringLiteral("monoBox"));
    m_hexView->setReadOnly(true);
    m_hexView->setPlaceholderText(QStringLiteral("Hex + ASCII dump of the latest broadcast datagram."));

    m_sdkCodeView = new QPlainTextEdit();
    m_sdkCodeView->setObjectName(QStringLiteral("monoBox"));
    m_sdkCodeView->setReadOnly(true);
    m_sdkCodeView->setPlainText(QString::fromUtf8(kSdkExampleCode));

    m_inspectTabs->addTab(m_decodedView, QStringLiteral("Decoded Payload"));
    m_inspectTabs->addTab(m_hexView,     QStringLiteral("Hex + ASCII Dump"));
    m_inspectTabs->addTab(m_sdkCodeView, QStringLiteral("C11 SDK Example"));

    inspLay->addWidget(m_inspectTabs, 1);
    topHSplit->addWidget(inspBox);
    topHSplit->setStretchFactor(0, 11);
    topHSplit->setStretchFactor(1, 10);

    mainVSplit->addWidget(topHSplit);

    /* Bottom: Test Broadcast Simulator + Live Packet Log */
    auto *bottomBox = new QGroupBox(QStringLiteral("Live Broadcast Packet Log && Built-In Test Broadcast Sender"));
    auto *bottomLay = new QVBoxLayout(bottomBox);
    bottomLay->setContentsMargins(8, 6, 8, 8);
    bottomLay->setSpacing(6);

    auto *testRow = new QHBoxLayout();
    testRow->setSpacing(6);

    m_testDestCombo = new QComboBox();
    m_testDestCombo->setEditable(true);
    m_testDestCombo->setMinimumWidth(145);
    m_testDestCombo->setToolTip(QStringLiteral("Destination IP for test UDP broadcast packet"));

    m_testFmtCombo = new QComboBox();
    m_testFmtCombo->addItem(QStringLiteral("OmniPy Z-Proto Beacon"), 0);
    m_testFmtCombo->addItem(QStringLiteral("JSON Beacon"),           1);
    m_testFmtCombo->addItem(QStringLiteral("Plain Text"),            2);
    m_testFmtCombo->addItem(QStringLiteral("Raw Hex Bytes"),         3);
    m_testFmtCombo->setMinimumWidth(155);

    m_testPayloadEdit = new QLineEdit();
    m_testPayloadEdit->setPlaceholderText(QStringLiteral("Enter test beacon payload..."));

    m_sendTestBtn = new QPushButton(QStringLiteral("Send Test Broadcast"));
    m_sendTestBtn->setObjectName(QStringLiteral("activeBtn"));

    m_pauseLogChk = new QCheckBox(QStringLiteral("Pause Log"));
    m_clearLogBtn = new QPushButton(QStringLiteral("Clear Log"));

    testRow->addWidget(new QLabel(QStringLiteral("Test Dest:")));
    testRow->addWidget(m_testDestCombo);
    testRow->addWidget(m_testFmtCombo);
    testRow->addWidget(m_testPayloadEdit, 1);
    testRow->addWidget(m_sendTestBtn);
    testRow->addSpacing(8);
    testRow->addWidget(m_pauseLogChk);
    testRow->addWidget(m_clearLogBtn);

    m_logView = new QPlainTextEdit();
    m_logView->setObjectName(QStringLiteral("monoBox"));
    m_logView->setReadOnly(true);
    m_logView->setMaximumBlockCount(1000);
    m_logView->setMinimumHeight(130);

    bottomLay->addLayout(testRow);
    bottomLay->addWidget(m_logView, 1);

    mainVSplit->addWidget(bottomBox);
    mainVSplit->setStretchFactor(0, 14);
    mainVSplit->setStretchFactor(1, 7);

    rootLay->addWidget(mainVSplit, 1);
    setCentralWidget(central);

    /* Wire up signals */
    connect(m_listenBtn,     &QPushButton::clicked, this, &MainWindow::onStartStopClicked);
    connect(m_refreshIfBtn,  &QPushButton::clicked, this, &MainWindow::onRefreshInterfacesClicked);
    connect(m_themeBtn,      &QPushButton::clicked, this, &MainWindow::onToggleTheme);

    connect(m_deviceCombo, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, &MainWindow::onDeviceComboChanged);
    connect(m_deviceTable, &QTableWidget::itemSelectionChanged,
            this, &MainWindow::onDeviceTableSelectionChanged);
    connect(m_filterCombo, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, &MainWindow::onFormatFilterChanged);

    connect(m_copyIpBtn,    &QPushButton::clicked, this, &MainWindow::onCopyIpClicked);
    connect(m_copyUriBtn,   &QPushButton::clicked, this, &MainWindow::onCopyUriClicked);
    connect(m_removeBtn,    &QPushButton::clicked, this, &MainWindow::onRemoveSelectedClicked);
    connect(m_clearListBtn, &QPushButton::clicked, this, &MainWindow::onClearListClicked);

    connect(m_autoGlowChk, &QCheckBox::toggled, this, [this](bool checked) {
        if (m_actAutoGlow && m_actAutoGlow->isChecked() != checked) {
            m_actAutoGlow->setChecked(checked);
        }
        if (checked && !selectedDeviceIp().isEmpty()) {
            syncSelectedBoardHardware(true);
        }
    });
    connect(m_glowLedsChk, &QCheckBox::toggled, this, &MainWindow::onGlowOptionsChanged);
    connect(m_glowLedPatternCombo, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, &MainWindow::onGlowOptionsChanged);
    connect(m_glowRelayChk, &QCheckBox::toggled, this, &MainWindow::onGlowOptionsChanged);
    connect(m_ctrlProtoCombo, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, &MainWindow::onGlowOptionsChanged);
    connect(m_ctrlPortSpin, QOverload<int>::of(&QSpinBox::valueChanged),
            this, &MainWindow::onGlowOptionsChanged);
    connect(m_glowNowBtn,     &QPushButton::clicked, this, &MainWindow::onGlowNowClicked);
    connect(m_boardOffBtn,    &QPushButton::clicked, this, &MainWindow::onBoardAllOffClicked);
    connect(m_boardIndicator, &BoardIndicatorWidget::ledClicked,   this, &MainWindow::onBoardLedClicked);
    connect(m_boardIndicator, &BoardIndicatorWidget::relayClicked, this, &MainWindow::onBoardRelayClicked);

    connect(m_autoExpireChk, &QCheckBox::toggled, this, [this](bool checked) {
        m_expireSecSpin->setEnabled(checked);
        if (m_actAutoExpire && m_actAutoExpire->isChecked() != checked) {
            m_actAutoExpire->setChecked(checked);
        }
    });

    connect(m_testFmtCombo, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, &MainWindow::onTestFormatChanged);
    connect(m_sendTestBtn,  &QPushButton::clicked, this, &MainWindow::onSendTestBroadcastClicked);
    connect(m_clearLogBtn,  &QPushButton::clicked, this, &MainWindow::onClearLogClicked);

    statusBar()->showMessage(QStringLiteral(
        "Ready — listening on UDP :%1 populates the Discovered Broadcast Senders combo list automatically.")
                                 .arg(OMNI_UDP_DEFAULT_BROADCAST_PORT));
}

void MainWindow::configureListener(const QString &bindIp, quint16 port, bool reusePort)
{
    if (!bindIp.trimmed().isEmpty()) {
        const QString clean = bindIp.trimmed();
        int idx = m_bindIpCombo->findData(clean);
        if (idx >= 0) {
            m_bindIpCombo->setCurrentIndex(idx);
        } else {
            m_bindIpCombo->setCurrentText(clean);
        }
    }
    if (port > 0) {
        m_portSpin->setValue(static_cast<int>(port));
    }
    m_reusePortChk->setChecked(reusePort);
}

void MainWindow::configureBoardControl(quint16 ctrlPort, bool autoGlow)
{
    if (m_ctrlPortSpin && ctrlPort > 0) {
        m_ctrlPortSpin->blockSignals(true);
        m_ctrlPortSpin->setValue(static_cast<int>(ctrlPort));
        m_ctrlPortSpin->blockSignals(false);
    }
    if (m_autoGlowChk) {
        m_autoGlowChk->blockSignals(true);
        m_autoGlowChk->setChecked(autoGlow);
        m_autoGlowChk->blockSignals(false);
    }
    if (m_actAutoGlow) {
        m_actAutoGlow->blockSignals(true);
        m_actAutoGlow->setChecked(autoGlow);
        m_actAutoGlow->blockSignals(false);
    }
}

void MainWindow::startListeningNow()
{
    if (m_listening) return;
    const QString bindIp = selectedBindIp();
    const quint16 port   = static_cast<quint16>(m_portSpin->value());
    const bool reusePort = m_reusePortChk->isChecked();

    setBadgeStyle(m_statusBadge, QStringLiteral("badgeRunning"),
                  QStringLiteral("BINDING :%1...").arg(port));
    QMetaObject::invokeMethod(m_worker, "startListening", Qt::QueuedConnection,
                              Q_ARG(QString, bindIp),
                              Q_ARG(quint16, port),
                              Q_ARG(bool, reusePort));
}

void MainWindow::stopListeningNow()
{
    if (!m_listening) return;
    QMetaObject::invokeMethod(m_worker, "stopListening", Qt::QueuedConnection);
}

void MainWindow::setThemeOverride(bool dark)
{
    m_darkTheme = dark;
    applyStyles();
}

void MainWindow::setScreenshotPath(const QString &path)
{
    m_screenshotPath = path;
}

void MainWindow::populateBindInterfaces()
{
    const QString prevBind = selectedBindIp();
    const QString prevDest = m_testDestCombo ? m_testDestCombo->currentText().trimmed() : QString();

    m_bindIpCombo->clear();
    m_bindIpCombo->addItem(QStringLiteral("0.0.0.0  (All Interfaces — Broadcasts)"),
                           QStringLiteral("0.0.0.0"));

    if (m_testDestCombo) {
        m_testDestCombo->clear();
        m_testDestCombo->addItem(QStringLiteral("255.255.255.255"));
        m_testDestCombo->addItem(QStringLiteral("127.0.0.1"));
    }

    omni_udp_iface_t ifaces[32];
    const size_t n = omni_udp_list_interfaces(ifaces, 32U);
    for (size_t i = 0; i < n; ++i) {
        const QString ip    = QString::fromLatin1(ifaces[i].ip);
        const QString name  = QString::fromLatin1(ifaces[i].name);
        const QString bcast = QString::fromLatin1(ifaces[i].broadcast);

        if (m_bindIpCombo->findData(ip) < 0) {
            m_bindIpCombo->addItem(QStringLiteral("%1  (%2)").arg(ip, name), ip);
        }
        if (m_testDestCombo && !bcast.isEmpty() && m_testDestCombo->findText(bcast) < 0) {
            m_testDestCombo->addItem(bcast);
        }
    }

    if (!prevBind.isEmpty()) {
        int idx = m_bindIpCombo->findData(prevBind);
        if (idx >= 0) m_bindIpCombo->setCurrentIndex(idx);
        else m_bindIpCombo->setCurrentText(prevBind);
    }
    if (m_testDestCombo && !prevDest.isEmpty()) {
        int idx = m_testDestCombo->findText(prevDest);
        if (idx >= 0) m_testDestCombo->setCurrentIndex(idx);
        else m_testDestCombo->setCurrentText(prevDest);
    }
}

QString MainWindow::selectedBindIp() const
{
    if (!m_bindIpCombo) return QStringLiteral("0.0.0.0");
    const QString txt = m_bindIpCombo->currentText().trimmed();
    const int idx     = m_bindIpCombo->currentIndex();
    if (idx >= 0 && m_bindIpCombo->itemText(idx) == txt) {
        const QString data = m_bindIpCombo->itemData(idx).toString().trimmed();
        if (!data.isEmpty()) return data;
    }
    /* Strip trailing parenthesized interface comment if user edited text */
    const int sp = txt.indexOf(QLatin1Char(' '));
    return (sp > 0) ? txt.left(sp).trimmed() : (txt.isEmpty() ? QStringLiteral("0.0.0.0") : txt);
}

QString MainWindow::selectedDeviceIp() const
{
    if (!m_deviceCombo || m_deviceCombo->currentIndex() < 0) return QString();
    return m_deviceCombo->currentData().toString();
}

bool MainWindow::matchesFilter(const DiscoveredDevice &dev) const
{
    const int filterFmt = m_filterCombo ? m_filterCombo->currentData().toInt() : 0;
    if (filterFmt == 0) return true;
    return dev.latest.format == filterFmt;
}

QString MainWindow::formatComboItem(const DiscoveredDevice &dev) const
{
    const QString lbl = dev.latest.label.isEmpty()
                            ? QStringLiteral("Sender")
                            : dev.latest.label.left(40);
    return QStringLiteral("%1  |  %2  [%3]  (%4 %5, %6)")
        .arg(dev.srcIp,
             lbl,
             dev.latest.formatName,
             QString::number(dev.packetCount),
             dev.packetCount == 1 ? QStringLiteral("pkt") : QStringLiteral("pkts"),
             dev.lastSeen.toString(QStringLiteral("HH:mm:ss")));
}

void MainWindow::rebuildIndexMap()
{
    m_ipToIndex.clear();
    for (int i = 0; i < m_devices.size(); ++i) {
        m_ipToIndex.insert(m_devices[i].srcIp, i);
    }
}

void MainWindow::rebuildDeviceViews(const QString &preferredIp)
{
    const QString keepIp = preferredIp.isEmpty() ? selectedDeviceIp() : preferredIp;

    m_syncingSelection = true;
    m_deviceCombo->clear();
    m_deviceTable->setRowCount(0);

    int selectComboIdx = -1;
    int visibleRow     = 0;

    for (const auto &dev : m_devices) {
        if (!matchesFilter(dev)) continue;

        const int comboIdx = m_deviceCombo->count();
        m_deviceCombo->addItem(formatComboItem(dev), dev.srcIp);
        if (dev.srcIp == keepIp) {
            selectComboIdx = comboIdx;
        }

        m_deviceTable->insertRow(visibleRow);
        updateTableRow(visibleRow, dev);
        visibleRow++;
    }

    if (m_deviceCombo->count() == 0) {
        const QString placeholder = m_listening
            ? QStringLiteral("(Listening on UDP :%1 — waiting for broadcast packets...)").arg(m_activePort)
            : QStringLiteral("(No broadcast senders discovered yet — press Start Listening)");
        m_deviceCombo->addItem(placeholder, QString());
        m_deviceCombo->setCurrentIndex(0);
    } else {
        const int targetIdx = (selectComboIdx >= 0) ? selectComboIdx : 0;
        m_deviceCombo->setCurrentIndex(targetIdx);
        m_deviceTable->selectRow(targetIdx);
    }

    m_syncingSelection = false;

    updateCounters();
    const QString selIp = selectedDeviceIp();
    updateInspectorForIp(selIp);
    handleSelectedBoardChange(selIp);
    updateUiEnabledState();
}

void MainWindow::updateTableRow(int row, const DiscoveredDevice &dev)
{
    auto setCell = [this, row](int col, const QString &text, Qt::Alignment align = Qt::AlignLeft | Qt::AlignVCenter) {
        QTableWidgetItem *it = m_deviceTable->item(row, col);
        if (!it) {
            it = new QTableWidgetItem();
            m_deviceTable->setItem(row, col, it);
        }
        it->setText(text);
#if QT_VERSION >= QT_VERSION_CHECK(6, 4, 0)
        it->setTextAlignment(align);
#else
        it->setTextAlignment(static_cast<int>(align));
#endif
        if (col == 0) {
            it->setData(Qt::UserRole, text);
        }
    };

    QString hwText = QStringLiteral("—");
    if (!m_boardIoStatus.targetIp.isEmpty() && m_boardIoStatus.targetIp == dev.srcIp) {
        if (m_boardIoStatus.busy) {
            hwText = QStringLiteral("SYNCING...");
        } else if (m_boardIoStatus.ledMask != 0U && m_boardIoStatus.relayClosed) {
            hwText = QStringLiteral("● LED+K1");
        } else if (m_boardIoStatus.ledMask != 0U) {
            hwText = QStringLiteral("● LED ON");
        } else if (m_boardIoStatus.relayClosed) {
            hwText = QStringLiteral("● K1 ON");
        } else if (m_boardIoStatus.statusBadge == QStringLiteral("NO REPLY")) {
            hwText = QStringLiteral("NO REPLY");
        } else if (m_boardIoStatus.reachable) {
            hwText = QStringLiteral("OFF");
        }
    }

    setCell(0, dev.srcIp);
    setCell(1, QString::number(dev.lastSrcPort), Qt::AlignRight | Qt::AlignVCenter);
    setCell(2, dev.latest.formatName, Qt::AlignCenter);
    setCell(3, dev.latest.label.isEmpty() ? dev.latest.summary : dev.latest.label);
    setCell(4, QString::number(dev.packetCount), Qt::AlignRight | Qt::AlignVCenter);
    setCell(5, dev.lastSeen.toString(QStringLiteral("HH:mm:ss.zzz")), Qt::AlignCenter);
    setCell(6, QString::number(dev.latest.rawBytes.size()), Qt::AlignRight | Qt::AlignVCenter);
    setCell(7, hwText, Qt::AlignCenter);
}

void MainWindow::refreshTableHardwareBadges()
{
    if (!m_deviceTable) return;
    for (int r = 0; r < m_deviceTable->rowCount(); ++r) {
        QTableWidgetItem *ipIt = m_deviceTable->item(r, 0);
        if (!ipIt) continue;
        const QString rowIp = ipIt->data(Qt::UserRole).toString();
        if (m_ipToIndex.contains(rowIp)) {
            updateTableRow(r, m_devices[m_ipToIndex.value(rowIp)]);
        }
    }
}

uint8_t MainWindow::configuredGlowLedMask() const
{
    if (!m_glowLedsChk || !m_glowLedsChk->isChecked()) return 0U;
    if (!m_glowLedPatternCombo) return 0x3FU;
    return static_cast<uint8_t>(m_glowLedPatternCombo->currentData().toUInt() & 0x3FU);
}

quint16 MainWindow::configuredCtrlPort() const
{
    if (!m_ctrlPortSpin) return static_cast<quint16>(OMNI_Z_DEFAULT_PORT);
    return static_cast<quint16>(m_ctrlPortSpin->value());
}

bool MainWindow::configuredUseTcp() const
{
    return m_ctrlProtoCombo && (m_ctrlProtoCombo->currentData().toInt() == 1);
}

void MainWindow::handleSelectedBoardChange(const QString &ip)
{
    if (ip == m_lastSelectedBoardIp) {
        return;
    }
    m_lastSelectedBoardIp = ip;
    if (ip.isEmpty()) {
        m_boardIoStatus = BoardIoStatus{};
        if (m_boardIndicator) {
            m_boardIndicator->setBoardState(QString(), 0, false, false, false);
        }
        setBadgeStyle(m_boardIoBadge, QStringLiteral("badgeMuted"), QStringLiteral("IDLE"));
        refreshTableHardwareBadges();
    } else if (m_boardIndicator) {
        m_boardIndicator->setBoardState(ip, 0, false, false,
                                        m_autoGlowChk && m_autoGlowChk->isChecked());
    }
    syncSelectedBoardHardware(false);
}

void MainWindow::syncSelectedBoardHardware(bool forceApply)
{
    if (!m_boardIoWorker) return;
    const QString ip       = selectedDeviceIp();
    const bool autoGlow    = m_autoGlowChk && m_autoGlowChk->isChecked();
    const uint8_t ledMask  = configuredGlowLedMask();
    const bool glowRelay   = m_glowRelayChk && m_glowRelayChk->isChecked();

    m_boardIoWorker->queueSelection(ip,
                                    configuredCtrlPort(),
                                    configuredUseTcp(),
                                    autoGlow,
                                    ledMask,
                                    glowRelay,
                                    forceApply);
}

void MainWindow::updateInspectorForIp(const QString &ip)
{
    if (ip.isEmpty() || !m_ipToIndex.contains(ip)) {
        m_detSrcLbl->setText(QStringLiteral("Source: —"));
        setBadgeStyle(m_detFmtBadge, QStringLiteral("badgeMuted"), QStringLiteral("NO SELECTION"));
        m_detTimingLbl->setText(QStringLiteral("First Seen: —  |  Last Seen: —"));
        m_detStatsLbl->setText(QStringLiteral("Packets: 0  |  Latest Size: 0 B  |  Total: 0 B"));
        m_decodedView->clear();
        m_hexView->clear();
        return;
    }

    const DiscoveredDevice &dev = m_devices[m_ipToIndex.value(ip)];
    const BroadcastPacketEvent &ev = dev.latest;

    m_detSrcLbl->setText(QStringLiteral("Source: %1:%2  →  UDP :%3")
                             .arg(dev.srcIp)
                             .arg(dev.lastSrcPort)
                             .arg(dev.dstPort));

    QString badgeObj = QStringLiteral("badgeRunning");
    if (ev.format == OMNI_UDP_FMT_ZPROTO) {
        badgeObj = ev.zCrcOk ? QStringLiteral("badgePass") : QStringLiteral("badgeErr");
    } else if (ev.format == OMNI_UDP_FMT_JSON) {
        badgeObj = QStringLiteral("badgePass");
    }
    setBadgeStyle(m_detFmtBadge, badgeObj, ev.formatName);

    m_detTimingLbl->setText(QStringLiteral("First Seen: %1  |  Last Seen: %2")
                                .arg(dev.firstSeen.toString(QStringLiteral("HH:mm:ss.zzz")),
                                     dev.lastSeen.toString(QStringLiteral("HH:mm:ss.zzz"))));
    m_detStatsLbl->setText(QStringLiteral("Packets: %1  |  Latest Size: %2 B  |  Total Received: %3 B")
                               .arg(dev.packetCount)
                               .arg(ev.rawBytes.size())
                               .arg(dev.totalBytes));

    m_decodedView->setPlainText(ev.prettyPayload);
    m_hexView->setPlainText(ev.hexDump);
}

void MainWindow::updateCounters()
{
    const int nDev = m_devices.size();
    setBadgeStyle(m_deviceCountBadge,
                  nDev > 0 ? QStringLiteral("badgePass") : QStringLiteral("badgeRunning"),
                  QStringLiteral("%1 %2").arg(nDev).arg(nDev == 1 ? QStringLiteral("device") : QStringLiteral("devices")));
    setBadgeStyle(m_pktCountBadge,
                  QStringLiteral("badgeMuted"),
                  QStringLiteral("%1 %2").arg(m_totalPackets).arg(m_totalPackets == 1 ? QStringLiteral("pkt") : QStringLiteral("pkts")));
}

void MainWindow::onStartStopClicked()
{
    if (m_listening) {
        stopListeningNow();
    } else {
        startListeningNow();
    }
}

void MainWindow::onRefreshInterfacesClicked()
{
    populateBindInterfaces();
    onLogMessage(LISTENER_LOG_INFO, QStringLiteral("Refreshed local IPv4 network interfaces."));
}

void MainWindow::onToggleTheme()
{
    m_darkTheme = !m_darkTheme;
    applyStyles();
}

void MainWindow::onDeviceComboChanged(int index)
{
    if (m_syncingSelection) return;

    const QString ip = (index >= 0) ? m_deviceCombo->itemData(index).toString() : QString();
    m_syncingSelection = true;
    if (ip.isEmpty()) {
        m_deviceTable->clearSelection();
    } else {
        for (int r = 0; r < m_deviceTable->rowCount(); ++r) {
            if (QTableWidgetItem *it = m_deviceTable->item(r, 0)) {
                if (it->data(Qt::UserRole).toString() == ip) {
                    m_deviceTable->selectRow(r);
                    break;
                }
            }
        }
    }
    m_syncingSelection = false;

    updateInspectorForIp(ip);
    handleSelectedBoardChange(ip);
    updateUiEnabledState();
}

void MainWindow::onDeviceTableSelectionChanged()
{
    if (m_syncingSelection) return;
    const auto selected = m_deviceTable->selectedItems();
    if (selected.isEmpty()) return;

    const int row = selected.first()->row();
    QTableWidgetItem *ipItem = m_deviceTable->item(row, 0);
    if (!ipItem) return;

    const QString ip = ipItem->data(Qt::UserRole).toString();
    const int comboIdx = m_deviceCombo->findData(ip);
    if (comboIdx >= 0) {
        m_syncingSelection = true;
        m_deviceCombo->setCurrentIndex(comboIdx);
        m_syncingSelection = false;
    }

    updateInspectorForIp(ip);
    handleSelectedBoardChange(ip);
    updateUiEnabledState();
}

void MainWindow::onFormatFilterChanged(int)
{
    rebuildDeviceViews();
}

void MainWindow::onCopyIpClicked()
{
    const QString ip = selectedDeviceIp();
    if (ip.isEmpty()) return;
    if (QClipboard *cb = QApplication::clipboard()) {
        cb->setText(ip);
    }
    statusBar()->showMessage(QStringLiteral("Copied sender IP to clipboard: %1").arg(ip), 3000);
}

void MainWindow::onCopyUriClicked()
{
    const QString ip = selectedDeviceIp();
    if (ip.isEmpty()) return;
    const QString uri = QStringLiteral("zudp://%1:%2").arg(ip).arg(OMNI_UDP_DEFAULT_ZPROTO_PORT);
    if (QClipboard *cb = QApplication::clipboard()) {
        cb->setText(uri);
    }
    statusBar()->showMessage(QStringLiteral("Copied OmniPy URI to clipboard: %1").arg(uri), 3000);
}

void MainWindow::onRemoveSelectedClicked()
{
    const QString ip = selectedDeviceIp();
    if (ip.isEmpty() || !m_ipToIndex.contains(ip)) return;

    const int idx = m_ipToIndex.value(ip);
    m_devices.removeAt(idx);
    rebuildIndexMap();
    rebuildDeviceViews();
    onLogMessage(LISTENER_LOG_INFO, QStringLiteral("Removed sender %1 from discovered combo list.").arg(ip));
}

void MainWindow::onClearListClicked()
{
    m_devices.clear();
    m_ipToIndex.clear();
    m_totalPackets = 0;
    m_totalBytes   = 0;
    rebuildDeviceViews();
    onLogMessage(LISTENER_LOG_INFO, QStringLiteral("Cleared discovered broadcast senders list."));
}

void MainWindow::onExportDevicesClicked()
{
    if (m_devices.isEmpty()) {
        QMessageBox::information(this, QStringLiteral("Export Discovered Devices"),
                                 QStringLiteral("There are no discovered devices to export yet."));
        return;
    }

    const QString path = QFileDialog::getSaveFileName(
        this,
        QStringLiteral("Export Discovered Broadcast Devices"),
        QStringLiteral("discovered_devices.csv"),
        QStringLiteral("CSV Files (*.csv);;JSON Files (*.json);;All Files (*)"));
    if (path.isEmpty()) return;

    QFile f(path);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text)) {
        QMessageBox::warning(this, QStringLiteral("Export Failed"),
                             QStringLiteral("Could not open '%1' for writing.").arg(path));
        return;
    }

    if (path.endsWith(QStringLiteral(".json"), Qt::CaseInsensitive)) {
        QJsonArray arr;
        for (const auto &d : m_devices) {
            QJsonObject obj;
            obj.insert(QStringLiteral("src_ip"),       d.srcIp);
            obj.insert(QStringLiteral("src_port"),     d.lastSrcPort);
            obj.insert(QStringLiteral("dst_port"),     d.dstPort);
            obj.insert(QStringLiteral("format"),       d.latest.formatName);
            obj.insert(QStringLiteral("label"),        d.latest.label);
            obj.insert(QStringLiteral("summary"),      d.latest.summary);
            obj.insert(QStringLiteral("packets"),      static_cast<qint64>(d.packetCount));
            obj.insert(QStringLiteral("total_bytes"),  static_cast<qint64>(d.totalBytes));
            obj.insert(QStringLiteral("first_seen"),   d.firstSeen.toString(Qt::ISODate));
            obj.insert(QStringLiteral("last_seen"),    d.lastSeen.toString(Qt::ISODate));
            arr.append(obj);
        }
        f.write(QJsonDocument(arr).toJson(QJsonDocument::Indented));
    } else {
        QTextStream ts(&f);
        ts << "src_ip,src_port,dst_port,format,label,packets,total_bytes,first_seen,last_seen,summary\n";
        for (const auto &d : m_devices) {
            ts << csvEscape(d.srcIp) << ','
               << d.lastSrcPort << ','
               << d.dstPort << ','
               << csvEscape(d.latest.formatName) << ','
               << csvEscape(d.latest.label) << ','
               << d.packetCount << ','
               << d.totalBytes << ','
               << csvEscape(d.firstSeen.toString(Qt::ISODate)) << ','
               << csvEscape(d.lastSeen.toString(Qt::ISODate)) << ','
               << csvEscape(d.latest.summary) << '\n';
        }
    }
    f.close();
    onLogMessage(LISTENER_LOG_OK, QStringLiteral("Exported %1 discovered devices to %2").arg(m_devices.size()).arg(path));
}

void MainWindow::onTestFormatChanged(int)
{
    const int fmt = m_testFmtCombo->currentData().toInt();
    switch (fmt) {
    case 0:
        m_testPayloadEdit->setText(QStringLiteral("OmniPy-STM32F429-Gen3 v3.1"));
        break;
    case 1:
        m_testPayloadEdit->setText(QStringLiteral("{\"name\":\"OmniPy-Lab-01\",\"board\":\"STM32F429\",\"port\":15555,\"status\":\"ready\"}"));
        break;
    case 2:
        m_testPayloadEdit->setText(QStringLiteral("NAME=OmniPy-Node-02,BOARD=STM32F429,PORT=15555"));
        break;
    case 3:
        m_testPayloadEdit->setText(QStringLiteral("DE AD BE EF 01 02 03 04 CA FE BA BE"));
        break;
    default:
        break;
    }
}

void MainWindow::onSendTestBroadcastClicked()
{
    const QString destIp = m_testDestCombo->currentText().trimmed();
    const quint16 port   = m_listening ? m_activePort : static_cast<quint16>(m_portSpin->value());
    const int fmt        = m_testFmtCombo->currentData().toInt();
    const QString text   = m_testPayloadEdit->text();

    QByteArray wire;
    QString desc;

    if (fmt == 0) {
        const QByteArray inner = text.toUtf8();
        uint8_t frame[OMNI_UDP_MAX_PACKET];
        const size_t n = omni_udp_build_zproto_beacon(
            frame, sizeof(frame),
            0U /* OMNI_CMD_VERSION */,
            m_testMsgId++,
            reinterpret_cast<const uint8_t *>(inner.constData()),
            static_cast<uint16_t>(qMin<int>(inner.size(), 1200)));
        if (n == 0) {
            onLogMessage(LISTENER_LOG_ERROR, QStringLiteral("Failed to build Z-Protocol beacon packet."));
            return;
        }
        wire = QByteArray(reinterpret_cast<const char *>(frame), static_cast<int>(n));
        desc = QStringLiteral("OmniPy Z-Protocol Beacon");
    } else if (fmt == 1) {
        wire = text.toUtf8();
        desc = QStringLiteral("JSON Beacon");
    } else if (fmt == 2) {
        wire = text.toUtf8();
        desc = QStringLiteral("Plain Text");
    } else {
        QString cleaned = text;
        cleaned.replace(QLatin1Char(','), QLatin1Char(' '));
        cleaned.replace(QLatin1Char(':'), QLatin1Char(' '));
#if QT_VERSION >= QT_VERSION_CHECK(5, 14, 0)
        const QStringList tokens = cleaned.split(QLatin1Char(' '), Qt::SkipEmptyParts);
#else
        const QStringList tokens = cleaned.split(QLatin1Char(' '), QString::SkipEmptyParts);
#endif
        for (const QString &tok : tokens) {
            bool ok = false;
            const uint val = tok.toUInt(&ok, 16);
            if (!ok || val > 0xFFU) {
                onLogMessage(LISTENER_LOG_WARN,
                             QStringLiteral("Invalid hex byte '%1' — expected space-separated bytes like 'DE AD BE EF'.").arg(tok));
                return;
            }
            wire.append(static_cast<char>(val));
        }
        desc = QStringLiteral("Raw Hex Bytes");
    }

    QMetaObject::invokeMethod(m_worker, "sendTestBroadcast", Qt::QueuedConnection,
                              Q_ARG(QString, destIp),
                              Q_ARG(quint16, port),
                              Q_ARG(QByteArray, wire),
                              Q_ARG(QString, desc));
}

void MainWindow::onClearLogClicked()
{
    m_logEntries.clear();
    m_logView->clear();
}

void MainWindow::onExpireTick()
{
    if (!m_autoExpireChk || !m_autoExpireChk->isChecked() || m_devices.isEmpty()) {
        return;
    }

    const qint64 nowMono  = static_cast<qint64>(omni_udp_monotonic_ms());
    const qint64 maxAgeMs = static_cast<qint64>(m_expireSecSpin->value()) * 1000LL;
    bool removedAny = false;

    for (int i = m_devices.size() - 1; i >= 0; --i) {
        if (nowMono - m_devices[i].lastSeenMonoMs > maxAgeMs) {
            onLogMessage(LISTENER_LOG_WARN,
                         QStringLiteral("Expired inactive sender %1 (no broadcast for >%2 s).")
                             .arg(m_devices[i].srcIp)
                             .arg(m_expireSecSpin->value()));
            m_devices.removeAt(i);
            removedAny = true;
        }
    }

    if (removedAny) {
        rebuildIndexMap();
        rebuildDeviceViews();
    }
}

void MainWindow::onListeningChanged(bool listening, const QString &bindIp, quint16 port, const QString &errorMsg)
{
    m_listening    = listening;
    m_activeBindIp = bindIp;
    m_activePort   = port;

    if (listening) {
        m_listenBtn->setText(QStringLiteral("Stop Listening"));
        m_listenBtn->setObjectName(QStringLiteral("dangerBtn"));
        setBadgeStyle(m_statusBadge, QStringLiteral("badgePass"),
                      QStringLiteral("LISTENING :%1").arg(port));
        if (m_actStartStop) m_actStartStop->setText(QStringLiteral("Stop Listening"));
        statusBar()->showMessage(QStringLiteral("Listening for UDP broadcasts on %1:%2").arg(bindIp).arg(port));
    } else {
        m_listenBtn->setText(QStringLiteral("Start Listening"));
        m_listenBtn->setObjectName(QStringLiteral("primaryBtn"));
        if (!errorMsg.isEmpty()) {
            setBadgeStyle(m_statusBadge, QStringLiteral("badgeErr"), QStringLiteral("BIND ERROR"));
            statusBar()->showMessage(QStringLiteral("Bind failed: %1").arg(errorMsg));
        } else {
            setBadgeStyle(m_statusBadge, QStringLiteral("badgeMuted"), QStringLiteral("STOPPED"));
            statusBar()->showMessage(QStringLiteral("UDP listener stopped."));
        }
        if (m_actStartStop) m_actStartStop->setText(QStringLiteral("Start Listening"));
    }

    m_listenBtn->style()->unpolish(m_listenBtn);
    m_listenBtn->style()->polish(m_listenBtn);

    if (m_devices.isEmpty()) {
        rebuildDeviceViews();
    }
    updateUiEnabledState();
}

void MainWindow::onPacketReceived(const BroadcastPacketEvent &pkt)
{
    m_totalPackets++;
    m_totalBytes += static_cast<quint64>(pkt.rawBytes.size());

    const bool isNew = !m_ipToIndex.contains(pkt.srcIp);

    if (isNew) {
        DiscoveredDevice dev;
        dev.srcIp          = pkt.srcIp;
        dev.lastSrcPort    = pkt.srcPort;
        dev.dstPort        = pkt.dstPort;
        dev.firstSeen      = pkt.receivedAt;
        dev.lastSeen       = pkt.receivedAt;
        dev.lastSeenMonoMs = pkt.monotonicMs;
        dev.packetCount    = 1;
        dev.totalBytes     = static_cast<quint64>(pkt.rawBytes.size());
        dev.latest         = pkt;

        const int newIdx = m_devices.size();
        m_devices.push_back(dev);
        m_ipToIndex.insert(dev.srcIp, newIdx);

        if (matchesFilter(dev)) {
            const bool hadOnlyPlaceholder = (m_deviceCombo->count() == 1 &&
                                             m_deviceCombo->itemData(0).toString().isEmpty());
            m_syncingSelection = true;
            if (hadOnlyPlaceholder) {
                m_deviceCombo->clear();
            }
            const int comboIdx = m_deviceCombo->count();
            m_deviceCombo->addItem(formatComboItem(dev), dev.srcIp);

            const int row = m_deviceTable->rowCount();
            m_deviceTable->insertRow(row);
            updateTableRow(row, dev);

            if (hadOnlyPlaceholder || comboIdx == 0) {
                m_deviceCombo->setCurrentIndex(0);
                m_deviceTable->selectRow(0);
            }
            m_syncingSelection = false;
        }

        if (!m_pauseLogChk->isChecked()) {
            onLogMessage(LISTENER_LOG_OK,
                         QStringLiteral("NEW SENDER %1:%2 [%3] (%4 B) — %5")
                             .arg(pkt.srcIp)
                             .arg(pkt.srcPort)
                             .arg(pkt.formatName)
                             .arg(pkt.rawBytes.size())
                             .arg(pkt.summary));
        }
    } else {
        const int devIdx = m_ipToIndex.value(pkt.srcIp);
        DiscoveredDevice &dev = m_devices[devIdx];
        dev.lastSrcPort    = pkt.srcPort;
        dev.dstPort        = pkt.dstPort;
        dev.lastSeen       = pkt.receivedAt;
        dev.lastSeenMonoMs = pkt.monotonicMs;
        dev.packetCount++;
        dev.totalBytes    += static_cast<quint64>(pkt.rawBytes.size());
        dev.latest         = pkt;

        const int comboIdx = m_deviceCombo->findData(dev.srcIp);
        const bool pass    = matchesFilter(dev);

        if (pass && comboIdx >= 0) {
            /* Update existing combo item and table row in place without disturbing selection */
            m_deviceCombo->setItemText(comboIdx, formatComboItem(dev));
            for (int r = 0; r < m_deviceTable->rowCount(); ++r) {
                if (QTableWidgetItem *it = m_deviceTable->item(r, 0)) {
                    if (it->data(Qt::UserRole).toString() == dev.srcIp) {
                        updateTableRow(r, dev);
                        break;
                    }
                }
            }
        } else if (pass != (comboIdx >= 0)) {
            rebuildDeviceViews(selectedDeviceIp());
        }

        if (!m_pauseLogChk->isChecked()) {
            onLogMessage(LISTENER_LOG_RX,
                         QStringLiteral("RX %1:%2 [%3] (%4 B, #%5) — %6")
                             .arg(pkt.srcIp)
                             .arg(pkt.srcPort)
                             .arg(pkt.formatName)
                             .arg(pkt.rawBytes.size())
                             .arg(dev.packetCount)
                             .arg(pkt.summary));
        }
    }

    updateCounters();
    const QString selIp = selectedDeviceIp();
    if (selIp == pkt.srcIp) {
        updateInspectorForIp(pkt.srcIp);
    }
    handleSelectedBoardChange(selIp);
    updateUiEnabledState();

    if (!m_screenshotPath.isEmpty() && !m_shotSaved) {
        m_shotSaved = true;
        QTimer::singleShot(260, this, [this]() {
            this->grab().save(m_screenshotPath, "PNG");
        });
    }
}

void MainWindow::onBoardStatusUpdated(const BoardIoStatus &status)
{
    const QString currentIp = selectedDeviceIp();
    if (!status.targetIp.isEmpty() && status.targetIp != currentIp) {
        /* Ignore stale status from a previously selected board while switching */
        return;
    }

    m_boardIoStatus = status;

    if (m_boardIndicator) {
        m_boardIndicator->setBoardState(currentIp,
                                        status.ledMask,
                                        status.relayClosed,
                                        status.reachable,
                                        status.busy);
    }

    if (status.busy) {
        setBadgeStyle(m_boardIoBadge, QStringLiteral("badgeRunning"),
                      QStringLiteral("SYNCING %1").arg(status.targetIp));
    } else if (status.statusBadge == QStringLiteral("ACTIVE")) {
        setBadgeStyle(m_boardIoBadge, QStringLiteral("badgePass"),
                      QStringLiteral("GLOWING %1").arg(status.targetIp));
        statusBar()->showMessage(
            QStringLiteral("Selected board %1 active — LEDs mask 0x%2, Relay K1 %3")
                .arg(status.targetIp)
                .arg(QString::number(status.ledMask, 16).toUpper().rightJustified(2, QLatin1Char('0')))
                .arg(status.relayClosed ? QStringLiteral("CLOSED (ON)") : QStringLiteral("OPEN (OFF)")),
            4000);
    } else if (status.statusBadge == QStringLiteral("NO REPLY")) {
        setBadgeStyle(m_boardIoBadge, QStringLiteral("badgeErr"),
                      QStringLiteral("NO REPLY :%1").arg(status.ctrlPort));
    } else if (status.statusBadge == QStringLiteral("OFF")) {
        setBadgeStyle(m_boardIoBadge, QStringLiteral("badgeMuted"),
                      QStringLiteral("OFF (%1)").arg(status.targetIp));
    } else {
        setBadgeStyle(m_boardIoBadge, QStringLiteral("badgeMuted"), QStringLiteral("IDLE"));
    }

    refreshTableHardwareBadges();
}

void MainWindow::onGlowOptionsChanged()
{
    updateUiEnabledState();
    if (m_autoGlowChk && m_autoGlowChk->isChecked() && !selectedDeviceIp().isEmpty()) {
        syncSelectedBoardHardware(true);
    }
}

void MainWindow::onGlowNowClicked()
{
    if (selectedDeviceIp().isEmpty()) return;
    syncSelectedBoardHardware(true);
}

void MainWindow::onBoardAllOffClicked()
{
    const QString ip = selectedDeviceIp();
    if (ip.isEmpty() || !m_boardIoWorker) return;
    QMetaObject::invokeMethod(m_boardIoWorker, "setAllOff", Qt::QueuedConnection,
                              Q_ARG(QString, ip),
                              Q_ARG(quint16, configuredCtrlPort()),
                              Q_ARG(bool, configuredUseTcp()));
}

void MainWindow::onBoardLedClicked(int ledIndex)
{
    const QString ip = selectedDeviceIp();
    if (ip.isEmpty() || !m_boardIoWorker) return;
    QMetaObject::invokeMethod(m_boardIoWorker, "toggleLed", Qt::QueuedConnection,
                              Q_ARG(QString, ip),
                              Q_ARG(quint16, configuredCtrlPort()),
                              Q_ARG(bool, configuredUseTcp()),
                              Q_ARG(int, ledIndex));
}

void MainWindow::onBoardRelayClicked()
{
    const QString ip = selectedDeviceIp();
    if (ip.isEmpty() || !m_boardIoWorker) return;
    QMetaObject::invokeMethod(m_boardIoWorker, "toggleRelay", Qt::QueuedConnection,
                              Q_ARG(QString, ip),
                              Q_ARG(quint16, configuredCtrlPort()),
                              Q_ARG(bool, configuredUseTcp()));
}

void MainWindow::updateUiEnabledState()
{
    m_bindIpCombo->setEnabled(!m_listening);
    m_refreshIfBtn->setEnabled(!m_listening);
    m_portSpin->setEnabled(!m_listening);
    m_reusePortChk->setEnabled(!m_listening);

    const bool hasSelection = !selectedDeviceIp().isEmpty();
    m_copyIpBtn->setEnabled(hasSelection);
    m_copyUriBtn->setEnabled(hasSelection);
    m_removeBtn->setEnabled(hasSelection);
    m_clearListBtn->setEnabled(!m_devices.isEmpty());

    if (m_glowLedPatternCombo && m_glowLedsChk) {
        m_glowLedPatternCombo->setEnabled(m_glowLedsChk->isChecked());
    }
    if (m_glowNowBtn)  m_glowNowBtn->setEnabled(hasSelection);
    if (m_boardOffBtn) m_boardOffBtn->setEnabled(hasSelection);
}

void MainWindow::setBadgeStyle(QLabel *lbl, const QString &objName, const QString &text)
{
    if (!lbl) return;
    lbl->setText(text);
    if (lbl->objectName() != objName) {
        lbl->setObjectName(objName);
        lbl->style()->unpolish(lbl);
        lbl->style()->polish(lbl);
    }
}

void MainWindow::applyStyles()
{
    if (m_themeBtn) {
        m_themeBtn->setText(m_darkTheme ? QStringLiteral("Light Theme") : QStringLiteral("Dark Theme"));
    }
    if (m_actDarkTheme) {
        m_actDarkTheme->blockSignals(true);
        m_actDarkTheme->setChecked(m_darkTheme);
        m_actDarkTheme->blockSignals(false);
    }

    if (m_darkTheme) {
        setStyleSheet(QStringLiteral(
            "QMainWindow { background: #0f172a; color: #e2e8f0; }"
            "QWidget { color: #e2e8f0; font-size: 12px; }"
            "QMenuBar { background: #1e293b; color: #e2e8f0; border-bottom: 1px solid #334155; }"
            "QMenuBar::item:selected { background: #2563eb; color: #ffffff; }"
            "QMenu { background: #1e293b; color: #e2e8f0; border: 1px solid #334155; }"
            "QMenu::item:selected { background: #2563eb; color: #ffffff; }"
            "QGroupBox { border: 1px solid #334155; border-radius: 6px; margin-top: 10px; padding-top: 6px; font-weight: bold; color: #38bdf8; background: #111827; }"
            "QGroupBox::title { subcontrol-origin: margin; left: 10px; padding: 0 5px; }"
            "QLineEdit, QComboBox, QSpinBox, QPlainTextEdit { background: #1e293b; border: 1px solid #475569; border-radius: 4px; padding: 4px 6px; color: #f8fafc; }"
            "QComboBox#deviceCombo { font-weight: bold; font-size: 13px; border: 2px solid #3b82f6; background: #0f172a; }"
            "QComboBox QAbstractItemView { background: #1e293b; color: #f8fafc; selection-background-color: #2563eb; }"
            "QTableWidget { background: #0b1220; alternate-background-color: #111c30; gridline-color: #1e293b; border: 1px solid #334155; border-radius: 4px; color: #f1f5f9; selection-background-color: #2563eb; selection-color: #ffffff; }"
            "QHeaderView::section { background: #1e293b; color: #cbd5e1; border: 0px; border-right: 1px solid #334155; border-bottom: 1px solid #334155; padding: 4px 6px; font-weight: bold; }"
            "QTabWidget::pane { border: 1px solid #334155; border-radius: 4px; background: #0f172a; }"
            "QTabBar::tab { background: #1e293b; color: #94a3b8; border: 1px solid #334155; padding: 5px 12px; border-top-left-radius: 4px; border-top-right-radius: 4px; }"
            "QTabBar::tab:selected { background: #2563eb; color: #ffffff; border-color: #3b82f6; font-weight: bold; }"
            "QPushButton { background: #1e293b; border: 1px solid #475569; border-radius: 4px; padding: 5px 10px; color: #f8fafc; font-weight: bold; }"
            "QPushButton:hover { background: #334155; }"
            "QPushButton:disabled { background: #0f172a; color: #475569; border-color: #1e293b; }"
            "QPushButton#primaryBtn { background: #2563eb; border-color: #3b82f6; color: #ffffff; }"
            "QPushButton#primaryBtn:hover { background: #1d4ed8; }"
            "QPushButton#activeBtn { background: #16a34a; border-color: #22c55e; color: #ffffff; }"
            "QPushButton#activeBtn:hover { background: #15803d; }"
            "QPushButton#dangerBtn { background: #dc2626; border-color: #ef4444; color: #ffffff; }"
            "QPushButton#dangerBtn:hover { background: #b91c1c; }"
            "QLabel#badgeMuted { background: #1e293b; color: #94a3b8; border: 1px solid #334155; border-radius: 4px; padding: 3px 8px; }"
            "QLabel#badgeRunning { background: #1e3a8a; color: #bfdbfe; border: 1px solid #3b82f6; border-radius: 4px; padding: 3px 8px; font-weight: bold; }"
            "QLabel#badgePass { background: #14532d; color: #86efac; border: 1px solid #22c55e; border-radius: 4px; padding: 3px 8px; font-weight: bold; }"
            "QLabel#badgeErr { background: #7f1d1d; color: #fecaca; border: 1px solid #ef4444; border-radius: 4px; padding: 3px 8px; font-weight: bold; }"
            "QLabel#sdkCallBadge { font-family: monospace; background: #1e293b; color: #38bdf8; border: 1px solid #334155; border-radius: 4px; padding: 4px 8px; }"
            "QLabel#hintLabel { color: #94a3b8; font-style: italic; }"
            "QPlainTextEdit#monoBox { font-family: monospace; font-size: 11px; background: #090e1a; }"
            "QStatusBar { background: #1e293b; color: #cbd5e1; border-top: 1px solid #334155; }"
        ));
    } else {
        setStyleSheet(QStringLiteral(
            "QMainWindow { background: #f1f5f9; color: #0f172a; }"
            "QWidget { color: #0f172a; font-size: 12px; }"
            "QMenuBar { background: #ffffff; color: #0f172a; border-bottom: 1px solid #cbd5e1; }"
            "QMenuBar::item:selected { background: #dbeafe; color: #1e3a8a; }"
            "QMenu { background: #ffffff; color: #0f172a; border: 1px solid #cbd5e1; }"
            "QMenu::item:selected { background: #2563eb; color: #ffffff; }"
            "QGroupBox { border: 1px solid #cbd5e1; border-radius: 6px; margin-top: 10px; padding-top: 6px; font-weight: bold; color: #1d4ed8; background: #ffffff; }"
            "QGroupBox::title { subcontrol-origin: margin; left: 10px; padding: 0 5px; }"
            "QLineEdit, QComboBox, QSpinBox, QPlainTextEdit { background: #ffffff; border: 1px solid #94a3b8; border-radius: 4px; padding: 4px 6px; color: #0f172a; }"
            "QComboBox#deviceCombo { font-weight: bold; font-size: 13px; border: 2px solid #2563eb; background: #f8fafc; }"
            "QComboBox QAbstractItemView { background: #ffffff; color: #0f172a; selection-background-color: #2563eb; selection-color: #ffffff; }"
            "QTableWidget { background: #ffffff; alternate-background-color: #f8fafc; gridline-color: #e2e8f0; border: 1px solid #cbd5e1; border-radius: 4px; color: #0f172a; selection-background-color: #2563eb; selection-color: #ffffff; }"
            "QHeaderView::section { background: #e2e8f0; color: #1e293b; border: 0px; border-right: 1px solid #cbd5e1; border-bottom: 1px solid #cbd5e1; padding: 4px 6px; font-weight: bold; }"
            "QTabWidget::pane { border: 1px solid #cbd5e1; border-radius: 4px; background: #ffffff; }"
            "QTabBar::tab { background: #e2e8f0; color: #334155; border: 1px solid #cbd5e1; padding: 5px 12px; border-top-left-radius: 4px; border-top-right-radius: 4px; }"
            "QTabBar::tab:selected { background: #2563eb; color: #ffffff; border-color: #1d4ed8; font-weight: bold; }"
            "QPushButton { background: #e2e8f0; border: 1px solid #94a3b8; border-radius: 4px; padding: 5px 10px; color: #0f172a; font-weight: bold; }"
            "QPushButton:hover { background: #cbd5e1; }"
            "QPushButton:disabled { background: #f1f5f9; color: #94a3b8; border-color: #cbd5e1; }"
            "QPushButton#primaryBtn { background: #2563eb; border-color: #1d4ed8; color: #ffffff; }"
            "QPushButton#primaryBtn:hover { background: #1d4ed8; }"
            "QPushButton#activeBtn { background: #16a34a; border-color: #15803d; color: #ffffff; }"
            "QPushButton#activeBtn:hover { background: #15803d; }"
            "QPushButton#dangerBtn { background: #dc2626; border-color: #b91c1c; color: #ffffff; }"
            "QPushButton#dangerBtn:hover { background: #b91c1c; }"
            "QLabel#badgeMuted { background: #e2e8f0; color: #334155; border: 1px solid #cbd5e1; border-radius: 4px; padding: 3px 8px; }"
            "QLabel#badgeRunning { background: #dbeafe; color: #1e40af; border: 1px solid #3b82f6; border-radius: 4px; padding: 3px 8px; font-weight: bold; }"
            "QLabel#badgePass { background: #dcfce7; color: #166534; border: 1px solid #22c55e; border-radius: 4px; padding: 3px 8px; font-weight: bold; }"
            "QLabel#badgeErr { background: #fee2e2; color: #991b1b; border: 1px solid #ef4444; border-radius: 4px; padding: 3px 8px; font-weight: bold; }"
            "QLabel#sdkCallBadge { font-family: monospace; background: #eff6ff; color: #1d4ed8; border: 1px solid #bfdbfe; border-radius: 4px; padding: 4px 8px; }"
            "QLabel#hintLabel { color: #64748b; font-style: italic; }"
            "QPlainTextEdit#monoBox { font-family: monospace; font-size: 11px; background: #f8fafc; }"
            "QStatusBar { background: #e2e8f0; color: #334155; border-top: 1px solid #cbd5e1; }"
        ));
    }
    if (m_boardIndicator) {
        m_boardIndicator->setDarkTheme(m_darkTheme);
    }
    rebuildLogView();
}

void MainWindow::renderLogEntry(const LogEntry &entry)
{
    const char *tsCol  = "#64748b";
    const char *txCol  = m_darkTheme ? "#e2e8f0" : "#0f172a";
    const char *lvlCol = m_darkTheme ? "#38bdf8" : "#0284c7";
    const char *lvlStr = "INFO";
    switch (entry.level) {
    case LISTENER_LOG_OK:    lvlCol = m_darkTheme ? "#4ade80" : "#15803d"; lvlStr = "OK  "; break;
    case LISTENER_LOG_WARN:  lvlCol = m_darkTheme ? "#facc15" : "#b45309"; lvlStr = "WARN"; break;
    case LISTENER_LOG_ERROR: lvlCol = m_darkTheme ? "#f87171" : "#dc2626"; lvlStr = "ERR "; break;
    case LISTENER_LOG_RX:    lvlCol = m_darkTheme ? "#a78bfa" : "#6d28d9"; lvlStr = "RX  "; break;
    default: break;
    }

    const QString html = QStringLiteral("<span style='color:%1;'>[%2]</span> "
                                        "<span style='color:%3;font-weight:bold;'>[%4]</span> "
                                        "<span style='color:%5;'>%6</span>")
                             .arg(QString::fromLatin1(tsCol), entry.timestamp,
                                  QString::fromLatin1(lvlCol), htmlEscape(QString::fromLatin1(lvlStr)),
                                  QString::fromLatin1(txCol), htmlEscape(entry.text));
    m_logView->appendHtml(html);
    if (QScrollBar *sb = m_logView->verticalScrollBar()) {
        sb->setValue(sb->maximum());
    }
}

void MainWindow::rebuildLogView()
{
    if (!m_logView) return;
    m_logView->clear();
    for (const auto &e : m_logEntries) {
        renderLogEntry(e);
    }
}

void MainWindow::onLogMessage(int level, const QString &message)
{
    LogEntry e;
    e.timestamp = QDateTime::currentDateTime().toString(QStringLiteral("HH:mm:ss.zzz"));
    e.level     = level;
    e.text      = message;
    if (m_logEntries.size() >= 1000) m_logEntries.removeFirst();
    m_logEntries.push_back(e);
    renderLogEntry(e);
}

void MainWindow::loadSettings()
{
    QSettings s(QStringLiteral("OmniPy"), QStringLiteral("udp_broadcast_listener_gui"));
    const QString bindIp = s.value(QStringLiteral("bindIp"), QStringLiteral("0.0.0.0")).toString();
    const int port       = s.value(QStringLiteral("port"), static_cast<int>(OMNI_UDP_DEFAULT_BROADCAST_PORT)).toInt();
    const bool reusePort = s.value(QStringLiteral("reusePort"), true).toBool();

    configureListener(bindIp, static_cast<quint16>(qBound(1, port, 65535)), reusePort);
    m_darkTheme = s.value(QStringLiteral("darkTheme"), false).toBool();

    const bool autoGlow   = s.value(QStringLiteral("autoGlow"), true).toBool();
    const bool glowLeds   = s.value(QStringLiteral("glowLeds"), true).toBool();
    const int  ledMask    = s.value(QStringLiteral("glowLedMask"), 0x3F).toInt();
    const bool glowRelay  = s.value(QStringLiteral("glowRelay"), true).toBool();
    const int  ctrlPort   = s.value(QStringLiteral("ctrlPort"), static_cast<int>(OMNI_Z_DEFAULT_PORT)).toInt();
    const bool ctrlUseTcp = s.value(QStringLiteral("ctrlUseTcp"), false).toBool();

    configureBoardControl(static_cast<quint16>(qBound(1, ctrlPort, 65535)), autoGlow);
    if (m_glowLedsChk) {
        m_glowLedsChk->blockSignals(true);
        m_glowLedsChk->setChecked(glowLeds);
        m_glowLedsChk->blockSignals(false);
    }
    if (m_glowLedPatternCombo) {
        m_glowLedPatternCombo->blockSignals(true);
        const int idx = m_glowLedPatternCombo->findData(ledMask);
        if (idx >= 0) m_glowLedPatternCombo->setCurrentIndex(idx);
        m_glowLedPatternCombo->blockSignals(false);
    }
    if (m_glowRelayChk) {
        m_glowRelayChk->blockSignals(true);
        m_glowRelayChk->setChecked(glowRelay);
        m_glowRelayChk->blockSignals(false);
    }
    if (m_ctrlProtoCombo) {
        m_ctrlProtoCombo->blockSignals(true);
        m_ctrlProtoCombo->setCurrentIndex(ctrlUseTcp ? 1 : 0);
        m_ctrlProtoCombo->blockSignals(false);
    }
}

void MainWindow::saveSettings()
{
    QSettings s(QStringLiteral("OmniPy"), QStringLiteral("udp_broadcast_listener_gui"));
    s.setValue(QStringLiteral("bindIp"),      selectedBindIp());
    s.setValue(QStringLiteral("port"),        m_portSpin->value());
    s.setValue(QStringLiteral("reusePort"),   m_reusePortChk->isChecked());
    s.setValue(QStringLiteral("darkTheme"),   m_darkTheme);
    s.setValue(QStringLiteral("autoGlow"),    m_autoGlowChk ? m_autoGlowChk->isChecked() : true);
    s.setValue(QStringLiteral("glowLeds"),    m_glowLedsChk ? m_glowLedsChk->isChecked() : true);
    s.setValue(QStringLiteral("glowLedMask"), m_glowLedPatternCombo ? m_glowLedPatternCombo->currentData().toInt() : 0x3F);
    s.setValue(QStringLiteral("glowRelay"),   m_glowRelayChk ? m_glowRelayChk->isChecked() : true);
    s.setValue(QStringLiteral("ctrlPort"),    static_cast<int>(configuredCtrlPort()));
    s.setValue(QStringLiteral("ctrlUseTcp"),  configuredUseTcp());
}
