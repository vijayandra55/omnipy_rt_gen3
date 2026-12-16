#include "mainwindow.hpp"

#include <QAction>
#include <QApplication>
#include <QCheckBox>
#include <QClipboard>
#include <QComboBox>
#include <QDateTime>
#include <QDir>
#include <QGridLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QMenu>
#include <QMenuBar>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QScrollBar>
#include <QSettings>
#include <QSlider>
#include <QSplitter>
#include <QStatusBar>
#include <QStyle>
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

static const char *kSdkExampleCode =
    "#include \"omni_board_demo_sdk.h\"\n"
    "\n"
    "int main(void) {\n"
    "    omni_device_t *dev = omni_connect(\"zudp://192.168.0.8:15555\");\n"
    "    if (!dev) return 1;\n"
    "\n"
    "    /* LEDs L2..L7 (indices 0..5 on PD15..PD10) */\n"
    "    for (uint8_t i = 0; i < 6; i++) {\n"
    "        omni_led_set(dev, i, 1, NULL);\n"
    "        omni_sleep_ms(120);\n"
    "    }\n"
    "    /* Mechanical Relay K1 (PD7 / J6) & Buzzer (PA6) */\n"
    "    omni_relay_k1_pulse_ms(dev, 300);\n"
    "    omni_buzzer_beep(dev, 80);\n"
    "\n"
    "    omni_disconnect(dev);\n"
    "    return 0;\n"
    "}\n";

MainWindow::MainWindow(bool persistSettings, QWidget *parent)
    : QMainWindow(parent)
    , m_persistSettings(persistSettings)
{
    setupMenuBar();
    setupUi();

    m_worker = new DanceWorker();
    m_worker->moveToThread(&m_workerThread);
    connect(&m_workerThread, &QThread::finished, m_worker, &QObject::deleteLater);

    connect(m_worker, &DanceWorker::connectionChanged,   this, &MainWindow::onConnectionChanged);
    connect(m_worker, &DanceWorker::stateUpdated,        this, &MainWindow::onStateUpdated);
    connect(m_worker, &DanceWorker::danceRunningChanged, this, &MainWindow::onDanceRunningChanged);
    connect(m_worker, &DanceWorker::demoCompleted,       this, &MainWindow::onDemoCompleted);
    connect(m_worker, &DanceWorker::logMessage,          this, &MainWindow::onLogMessage);

    m_workerThread.start();

    scanEndpoints();
    if (m_persistSettings) {
        loadSettings();
    }
    applyStyles();
    updateUiEnabledState();

    onLogMessage(DEMO_LOG_INFO,
                 QStringLiteral("OmniPy Board Dance & I/O Showcase ready! Connect to your board (e.g. 192.168.0.8) and press START BOARD DANCE."));
}

MainWindow::~MainWindow()
{
    if (m_persistSettings) {
        saveSettings();
    }
    if (m_worker) {
        QMetaObject::invokeMethod(m_worker, "disconnectBoard", Qt::BlockingQueuedConnection);
    }
    m_workerThread.quit();
    m_workerThread.wait(3000);
}

void MainWindow::setupMenuBar()
{
    QMenu *fileMenu = menuBar()->addMenu(QStringLiteral("&File"));
    fileMenu->addAction(QStringLiteral("All Outputs OFF"), this, &MainWindow::onAllOffClicked);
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
}

void MainWindow::setupUi()
{
    setWindowTitle(QStringLiteral("OmniPy Board Dance & I/O Showcase — LEDs, Relay K1 & Buzzer"));
    resize(1180, 780);

    auto *central = new QWidget(this);
    auto *rootLay = new QVBoxLayout(central);
    rootLay->setContentsMargins(10, 8, 10, 8);
    rootLay->setSpacing(8);

    /* =====================================================================
     * 1. Connection Bar
     * ===================================================================== */
    auto *connBox = new QGroupBox(QStringLiteral("Board Connection (Open-Source Self-Contained C11 SDK)"));
    auto *connRow = new QHBoxLayout(connBox);
    connRow->setContentsMargins(10, 6, 10, 6);
    connRow->setSpacing(8);

    m_transportCombo = new QComboBox();
    m_transportCombo->addItem(QStringLiteral("Wi-Fi Z-UDP (:15555)"), 0);
    m_transportCombo->addItem(QStringLiteral("Wi-Fi Z-TCP (:15555)"), 1);
    m_transportCombo->addItem(QStringLiteral("USB Serial (CDC)"),     2);
    m_transportCombo->setMinimumWidth(160);

    m_endpointCombo = new QComboBox();
    m_endpointCombo->setEditable(true);
    m_endpointCombo->setMinimumWidth(210);

    m_connectBtn = new QPushButton(QStringLiteral("Connect"));
    m_connectBtn->setObjectName(QStringLiteral("primaryBtn"));
    m_connectBtn->setMinimumWidth(105);

    m_connBadge = new QLabel(QStringLiteral("DISCONNECTED"));
    m_connBadge->setObjectName(QStringLiteral("badgeMuted"));
    m_connBadge->setMinimumWidth(185);
    m_connBadge->setAlignment(Qt::AlignCenter);

    m_allOffBtn = new QPushButton(QStringLiteral("ALL OFF"));
    m_allOffBtn->setObjectName(QStringLiteral("dangerBtn"));

    m_themeBtn = new QPushButton(QStringLiteral("Dark Theme"));

    connRow->addWidget(new QLabel(QStringLiteral("Transport:")));
    connRow->addWidget(m_transportCombo);
    connRow->addWidget(new QLabel(QStringLiteral("Board:")));
    connRow->addWidget(m_endpointCombo, 1);
    connRow->addWidget(m_connectBtn);
    connRow->addWidget(m_connBadge);
    connRow->addWidget(m_allOffBtn);
    connRow->addWidget(m_themeBtn);
    rootLay->addWidget(connBox);

    /* =====================================================================
     * 2. Interactive Virtual Board Visualizer
     * ===================================================================== */
    m_boardVis = new BoardVisualizerWidget(central);
    m_boardVis->setMinimumHeight(255);
    rootLay->addWidget(m_boardVis, 2);

    /* =====================================================================
     * 3. Two-Column Controls: Board Dance Studio | Manual I/O Controls
     * ===================================================================== */
    auto *ctrlRow = new QHBoxLayout();
    ctrlRow->setSpacing(8);

    /* ---- Left: Choreographed Board Dance Studio ---- */
    auto *danceBox = new QGroupBox(QStringLiteral("Choreographed Board Dance (LEDs + Relay K1 + Buzzer)"));
    auto *danceLay = new QVBoxLayout(danceBox);
    danceLay->setContentsMargins(10, 8, 10, 8);
    danceLay->setSpacing(8);

    auto *dRow1 = new QHBoxLayout();
    m_patternCombo = new QComboBox();
    m_patternCombo->addItem(QStringLiteral("Grand Symphony Dance (4-Stage Show)"), DANCE_GRAND_SYMPHONY);
    m_patternCombo->addItem(QStringLiteral("Knight Rider Scanner (L2 <-> L7)"),    DANCE_KNIGHT_RIDER);
    m_patternCombo->addItem(QStringLiteral("6-Bit Binary Counter (0 .. 63)"),      DANCE_BINARY_COUNTER);
    m_patternCombo->addItem(QStringLiteral("Center Bloom Wave + Relay Beat"),      DANCE_CENTER_WAVE);
    m_patternCombo->addItem(QStringLiteral("Party Strobe & Relay Groove"),         DANCE_PARTY_STROBE);
    m_patternCombo->addItem(QStringLiteral("SOS Morse Beacon (... --- ...)"),      DANCE_SOS_BEACON);

    m_danceBtn = new QPushButton(QStringLiteral("START BOARD DANCE"));
    m_danceBtn->setObjectName(QStringLiteral("activeBtn"));
    m_danceBtn->setMinimumWidth(165);
    m_danceBtn->setMinimumHeight(34);

    dRow1->addWidget(m_patternCombo, 1);
    dRow1->addWidget(m_danceBtn);
    danceLay->addLayout(dRow1);

    auto *dRow2 = new QHBoxLayout();
    m_tempoSlider = new QSlider(Qt::Horizontal);
    m_tempoSlider->setRange(70, 450);
    m_tempoSlider->setValue(160);
    m_tempoLabel = new QLabel(QStringLiteral("160 ms/beat"));
    m_tempoLabel->setMinimumWidth(88);

    m_useRelayChk  = new QCheckBox(QStringLiteral("Relay K1 Clicks"));
    m_useRelayChk->setChecked(true);
    m_useBuzzerChk = new QCheckBox(QStringLiteral("Buzzer Beeps"));
    m_useBuzzerChk->setChecked(true);

    dRow2->addWidget(new QLabel(QStringLiteral("Tempo:")));
    dRow2->addWidget(m_tempoSlider, 1);
    dRow2->addWidget(m_tempoLabel);
    dRow2->addSpacing(8);
    dRow2->addWidget(m_useRelayChk);
    dRow2->addWidget(m_useBuzzerChk);
    danceLay->addLayout(dRow2);

    auto *chimeRow = new QHBoxLayout();
    chimeRow->addWidget(new QLabel(QStringLiteral("Quick Chimes:")));
    const char *kChimeLabels[4] = { "Startup Chime", "Doorbell", "Victory Fanfare", "Triple Alert" };
    const char *kChimeKeys[4]   = { "startup",       "doorbell", "fanfare",         "alert" };
    for (int i = 0; i < 4; ++i) {
        m_chimeBtns[i] = new QPushButton(QString::fromLatin1(kChimeLabels[i]));
        connect(m_chimeBtns[i], &QPushButton::clicked, this, [this, key = QString::fromLatin1(kChimeKeys[i])]() {
            QMetaObject::invokeMethod(m_worker, "playChime", Qt::QueuedConnection, Q_ARG(QString, key));
        });
        chimeRow->addWidget(m_chimeBtns[i]);
    }
    danceLay->addLayout(chimeRow);

    /* ---- Right: Direct Manual I/O Controls ---- */
    auto *manBox = new QGroupBox(QStringLiteral("Direct Hardware Controls"));
    auto *manLay = new QVBoxLayout(manBox);
    manLay->setContentsMargins(10, 8, 10, 8);
    manLay->setSpacing(8);

    auto *ledRow = new QHBoxLayout();
    ledRow->addWidget(new QLabel(QStringLiteral("LEDs:")));
    for (int i = 0; i < 6; ++i) {
        m_ledBtns[i] = new QPushButton(QStringLiteral("L%1").arg(i + 2));
        m_ledBtns[i]->setCheckable(true);
        m_ledBtns[i]->setMinimumWidth(42);
        connect(m_ledBtns[i], &QPushButton::clicked, this, [this, i](bool checked) {
            QMetaObject::invokeMethod(m_worker, "setLed", Qt::QueuedConnection, Q_ARG(int, i), Q_ARG(bool, checked));
        });
        ledRow->addWidget(m_ledBtns[i]);
    }
    m_ledsOnBtn  = new QPushButton(QStringLiteral("All ON"));
    m_ledsOffBtn = new QPushButton(QStringLiteral("All OFF"));
    ledRow->addWidget(m_ledsOnBtn);
    ledRow->addWidget(m_ledsOffBtn);
    manLay->addLayout(ledRow);

    auto *relRow = new QHBoxLayout();
    relRow->addWidget(new QLabel(QStringLiteral("Relay K1 (PD7):")));
    m_relayOnBtn    = new QPushButton(QStringLiteral("Close (ON)"));
    m_relayOffBtn   = new QPushButton(QStringLiteral("Open (OFF)"));
    m_relayPulseBtn = new QPushButton(QStringLiteral("Pulse 300ms"));
    relRow->addWidget(m_relayOnBtn);
    relRow->addWidget(m_relayOffBtn);
    relRow->addWidget(m_relayPulseBtn);
    relRow->addStretch(1);
    manLay->addLayout(relRow);

    auto *buzRow = new QHBoxLayout();
    buzRow->addWidget(new QLabel(QStringLiteral("Buzzer (PA6):")));
    m_beepShortBtn  = new QPushButton(QStringLiteral("Beep 60ms"));
    m_beepLongBtn   = new QPushButton(QStringLiteral("Beep 200ms"));
    m_buzzerHoldBtn = new QPushButton(QStringLiteral("Hold ON"));
    m_buzzerHoldBtn->setCheckable(true);
    buzRow->addWidget(m_beepShortBtn);
    buzRow->addWidget(m_beepLongBtn);
    buzRow->addWidget(m_buzzerHoldBtn);
    buzRow->addStretch(1);
    manLay->addLayout(buzRow);

    ctrlRow->addWidget(danceBox, 11);
    ctrlRow->addWidget(manBox, 9);
    rootLay->addLayout(ctrlRow);

    /* =====================================================================
     * 4. Bottom Split: Live C11 Open-Source SDK Code | Activity Log
     * ===================================================================== */
    auto *bottomSplit = new QSplitter(Qt::Horizontal, central);

    auto *sdkBox = new QGroupBox(QStringLiteral("Live Open-Source C11 SDK Preview (Copy && Compile Standalone)"));
    auto *sdkLay = new QVBoxLayout(sdkBox);
    sdkLay->setContentsMargins(8, 6, 8, 6);
    sdkLay->setSpacing(4);

    auto *liveRow = new QHBoxLayout();
    m_liveCallLbl = new QLabel(QStringLiteral("Last call: (connect to see live SDK calls)"));
    m_liveCallLbl->setObjectName(QStringLiteral("sdkCallBadge"));
    auto *copyBtn = new QPushButton(QStringLiteral("Copy C Example"));
    liveRow->addWidget(m_liveCallLbl, 1);
    liveRow->addWidget(copyBtn);
    sdkLay->addLayout(liveRow);

    m_sdkCodeView = new QPlainTextEdit();
    m_sdkCodeView->setObjectName(QStringLiteral("monoBox"));
    m_sdkCodeView->setReadOnly(true);
    m_sdkCodeView->setPlainText(QString::fromLatin1(kSdkExampleCode));
    sdkLay->addWidget(m_sdkCodeView, 1);

    auto *logBox = new QGroupBox(QStringLiteral("Activity Log"));
    auto *logLay = new QVBoxLayout(logBox);
    logLay->setContentsMargins(8, 6, 8, 6);
    logLay->setSpacing(4);

    auto *logTop = new QHBoxLayout();
    logTop->addWidget(new QLabel(QStringLiteral("Live hardware events & Z-Protocol responses:")));
    logTop->addStretch(1);
    auto *clearLogBtn = new QPushButton(QStringLiteral("Clear"));
    logTop->addWidget(clearLogBtn);
    logLay->addLayout(logTop);

    m_logView = new QPlainTextEdit();
    m_logView->setObjectName(QStringLiteral("monoBox"));
    m_logView->setReadOnly(true);
    m_logView->setMaximumBlockCount(1000);
    logLay->addWidget(m_logView, 1);

    bottomSplit->addWidget(sdkBox);
    bottomSplit->addWidget(logBox);
    bottomSplit->setSizes({ 580, 580 });
    rootLay->addWidget(bottomSplit, 2);

    setCentralWidget(central);

    /* Wire Signals */
    connect(m_transportCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &MainWindow::onTransportChanged);
    connect(m_connectBtn,     &QPushButton::clicked, this, &MainWindow::onConnectClicked);
    connect(m_allOffBtn,      &QPushButton::clicked, this, &MainWindow::onAllOffClicked);
    connect(m_themeBtn,       &QPushButton::clicked, this, &MainWindow::onToggleTheme);

    connect(m_boardVis, &BoardVisualizerWidget::ledClicked, this, [this](int idx) {
        QMetaObject::invokeMethod(m_worker, "toggleLed", Qt::QueuedConnection, Q_ARG(int, idx));
    });
    connect(m_boardVis, &BoardVisualizerWidget::relayClicked, this, [this]() {
        QMetaObject::invokeMethod(m_worker, "toggleRelay", Qt::QueuedConnection);
    });
    connect(m_boardVis, &BoardVisualizerWidget::buzzerClicked, this, [this]() {
        QMetaObject::invokeMethod(m_worker, "beepBuzzer", Qt::QueuedConnection, Q_ARG(uint16_t, 60));
    });

    connect(m_danceBtn,     &QPushButton::clicked, this, &MainWindow::onDanceToggleClicked);
    connect(m_patternCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &MainWindow::onDanceOptionChanged);
    connect(m_tempoSlider,  &QSlider::valueChanged, this, [this](int v) {
        m_tempoLabel->setText(QStringLiteral("%1 ms/beat").arg(v));
        onDanceOptionChanged();
    });
    connect(m_useRelayChk,  &QCheckBox::toggled, this, &MainWindow::onDanceOptionChanged);
    connect(m_useBuzzerChk, &QCheckBox::toggled, this, &MainWindow::onDanceOptionChanged);

    connect(m_ledsOnBtn,  &QPushButton::clicked, this, [this]() {
        QMetaObject::invokeMethod(m_worker, "setLedMask", Qt::QueuedConnection, Q_ARG(uint8_t, 0x3F));
    });
    connect(m_ledsOffBtn, &QPushButton::clicked, this, [this]() {
        QMetaObject::invokeMethod(m_worker, "setLedMask", Qt::QueuedConnection, Q_ARG(uint8_t, 0x00));
    });
    connect(m_relayOnBtn,    &QPushButton::clicked, this, [this]() {
        QMetaObject::invokeMethod(m_worker, "setRelay", Qt::QueuedConnection, Q_ARG(bool, true));
    });
    connect(m_relayOffBtn,   &QPushButton::clicked, this, [this]() {
        QMetaObject::invokeMethod(m_worker, "setRelay", Qt::QueuedConnection, Q_ARG(bool, false));
    });
    connect(m_relayPulseBtn, &QPushButton::clicked, this, [this]() {
        QMetaObject::invokeMethod(m_worker, "pulseRelay", Qt::QueuedConnection, Q_ARG(uint32_t, 300));
    });
    connect(m_beepShortBtn,  &QPushButton::clicked, this, [this]() {
        QMetaObject::invokeMethod(m_worker, "beepBuzzer", Qt::QueuedConnection, Q_ARG(uint16_t, 60));
    });
    connect(m_beepLongBtn,   &QPushButton::clicked, this, [this]() {
        QMetaObject::invokeMethod(m_worker, "beepBuzzer", Qt::QueuedConnection, Q_ARG(uint16_t, 200));
    });
    connect(m_buzzerHoldBtn, &QPushButton::toggled, this, [this](bool on) {
        m_buzzerHoldBtn->setText(on ? QStringLiteral("Hold: ON") : QStringLiteral("Hold ON"));
        QMetaObject::invokeMethod(m_worker, "setBuzzerHold", Qt::QueuedConnection, Q_ARG(bool, on));
    });

    connect(copyBtn, &QPushButton::clicked, this, [this]() {
        if (QClipboard *cb = QApplication::clipboard()) {
            cb->setText(m_sdkCodeView->toPlainText());
        }
        statusBar()->showMessage(QStringLiteral("Copied C11 SDK example to clipboard."), 3000);
    });
    connect(clearLogBtn, &QPushButton::clicked, this, [this]() {
        m_logEntries.clear();
        m_logView->clear();
    });

    statusBar()->showMessage(QStringLiteral("Ready — connect to your OmniPy board (e.g. 192.168.0.8) and click START BOARD DANCE."));
}

void MainWindow::scanEndpoints()
{
    const int transport = m_transportCombo->currentData().toInt();
    m_endpointCombo->clear();
    if (transport == 2) {
#if defined(_WIN32) || defined(WIN32)
        for (int i = 1; i <= 16; ++i) m_endpointCombo->addItem(QStringLiteral("COM%1").arg(i));
#else
        QDir d(QStringLiteral("/dev"));
        const QStringList list = d.entryList({ QStringLiteral("ttyACM*"), QStringLiteral("ttyUSB*") }, QDir::System);
        for (const QString &n : list) m_endpointCombo->addItem(QStringLiteral("/dev/") + n);
        if (m_endpointCombo->count() == 0) m_endpointCombo->addItem(QStringLiteral("/dev/ttyACM0"));
#endif
    } else {
        m_endpointCombo->addItem(QStringLiteral("192.168.0.8:15555"));
        m_endpointCombo->addItem(QStringLiteral("192.168.0.7:15555"));
        m_endpointCombo->addItem(QStringLiteral("192.168.0.213:15555"));
        m_endpointCombo->addItem(QStringLiteral("127.0.0.1:15555"));
    }
}

QString MainWindow::buildConnectUri() const
{
    QString ep = m_endpointCombo->currentText().trimmed();
    if (ep.contains(QStringLiteral("://"))) return ep;
    const int transport = m_transportCombo->currentData().toInt();
    if (transport == 2) return ep;
    if (!ep.contains(QLatin1Char(':'))) ep += QStringLiteral(":15555");
    return (transport == 1 ? QStringLiteral("ztcp://") : QStringLiteral("zudp://")) + ep;
}

void MainWindow::connectUri(const QString &uri)
{
    const QString u = uri.trimmed();
    if (u.startsWith(QStringLiteral("ztcp://"))) {
        m_transportCombo->setCurrentIndex(1);
        m_endpointCombo->setCurrentText(u.mid(7));
    } else if (u.startsWith(QStringLiteral("zudp://"))) {
        m_transportCombo->setCurrentIndex(0);
        m_endpointCombo->setCurrentText(u.mid(7));
    } else if (u.startsWith(QStringLiteral("/dev/")) || u.startsWith(QStringLiteral("COM"))) {
        m_transportCombo->setCurrentIndex(2);
        m_endpointCombo->setCurrentText(u);
    } else {
        m_endpointCombo->setCurrentText(u);
    }
    onConnectClicked();
}

void MainWindow::setAutoDance(int pattern, int maxSteps, bool exitOnDone)
{
    m_autoDance    = true;
    m_autoPattern  = pattern;
    m_autoMaxSteps = maxSteps;
    m_exitOnDone   = exitOnDone;
    int idx = m_patternCombo->findData(pattern);
    if (idx >= 0) m_patternCombo->setCurrentIndex(idx);
}

void MainWindow::setScreenshotPath(const QString &path)
{
    m_screenshotPath = path;
}

void MainWindow::setThemeOverride(bool dark)
{
    m_darkTheme = dark;
    applyStyles();
}

void MainWindow::onTransportChanged(int)
{
    scanEndpoints();
}

void MainWindow::onConnectClicked()
{
    if (m_connected) {
        QMetaObject::invokeMethod(m_worker, "disconnectBoard", Qt::QueuedConnection);
        return;
    }
    m_connectBtn->setEnabled(false);
    setBadgeStyle(m_connBadge, QStringLiteral("badgeRunning"), QStringLiteral("CONNECTING..."));
    QMetaObject::invokeMethod(m_worker, "connectBoard", Qt::QueuedConnection,
                              Q_ARG(QString, buildConnectUri()));
}

void MainWindow::onAllOffClicked()
{
    m_buzzerHoldBtn->blockSignals(true);
    m_buzzerHoldBtn->setChecked(false);
    m_buzzerHoldBtn->setText(QStringLiteral("Hold ON"));
    m_buzzerHoldBtn->blockSignals(false);
    QMetaObject::invokeMethod(m_worker, "allOutputsOff", Qt::QueuedConnection);
}

void MainWindow::onToggleTheme()
{
    m_darkTheme = !m_darkTheme;
    applyStyles();
}

void MainWindow::onDanceToggleClicked()
{
    if (!m_connected) return;
    if (m_dancing) {
        QMetaObject::invokeMethod(m_worker, "stopDance", Qt::QueuedConnection);
    } else {
        QMetaObject::invokeMethod(m_worker, "startDance", Qt::QueuedConnection,
                                  Q_ARG(int, m_patternCombo->currentData().toInt()),
                                  Q_ARG(int, m_tempoSlider->value()),
                                  Q_ARG(bool, m_useRelayChk->isChecked()),
                                  Q_ARG(bool, m_useBuzzerChk->isChecked()),
                                  Q_ARG(int, 0));
    }
}

void MainWindow::onDanceOptionChanged()
{
    if (!m_connected) return;
    QMetaObject::invokeMethod(m_worker, "updateDanceOptions", Qt::QueuedConnection,
                              Q_ARG(int, m_patternCombo->currentData().toInt()),
                              Q_ARG(int, m_tempoSlider->value()),
                              Q_ARG(bool, m_useRelayChk->isChecked()),
                              Q_ARG(bool, m_useBuzzerChk->isChecked()));
}

void MainWindow::onConnectionChanged(bool connected, const QString &boardInfo, const QString &uri)
{
    m_connected = connected;
    m_connectBtn->setEnabled(true);
    m_boardVis->setConnected(connected);

    if (connected) {
        m_connectBtn->setText(QStringLiteral("Disconnect"));
        QString shortVer = boardInfo.section(QLatin1Char(' '), 0, 0);
        if (shortVer.isEmpty()) shortVer = QStringLiteral("ONLINE");
        setBadgeStyle(m_connBadge, QStringLiteral("badgePass"), QStringLiteral("CONNECTED · %1").arg(shortVer));
        statusBar()->showMessage(QStringLiteral("Connected to %1 (%2)").arg(uri, boardInfo));

        if (m_autoDance) {
            m_autoDance = false;
            QMetaObject::invokeMethod(m_worker, "startDance", Qt::QueuedConnection,
                                      Q_ARG(int, m_autoPattern),
                                      Q_ARG(int, m_tempoSlider->value()),
                                      Q_ARG(bool, m_useRelayChk->isChecked()),
                                      Q_ARG(bool, m_useBuzzerChk->isChecked()),
                                      Q_ARG(int, m_autoMaxSteps));
        }
    } else {
        m_dancing = false;
        m_connectBtn->setText(QStringLiteral("Connect"));
        setBadgeStyle(m_connBadge, QStringLiteral("badgeMuted"), QStringLiteral("DISCONNECTED"));
        statusBar()->showMessage(QStringLiteral("Disconnected."));
        if (m_exitOnDone) {
            m_exitCode = 1;
            QApplication::quit();
        }
    }
    updateUiEnabledState();
}

void MainWindow::onStateUpdated(const BoardIoState &state)
{
    m_boardVis->setBoardState(state);
    for (int i = 0; i < 6; ++i) {
        const bool on = (state.ledMask & (1U << i)) != 0U;
        m_ledBtns[i]->blockSignals(true);
        m_ledBtns[i]->setChecked(on);
        m_ledBtns[i]->blockSignals(false);
    }
    if (!state.lastSdkCall.isEmpty()) {
        m_liveCallLbl->setText(QStringLiteral("Live C11 call: %1").arg(state.lastSdkCall));
    }
    if (!m_screenshotPath.isEmpty() && !m_shotSaved && state.stepIndex >= 6 && state.ledMask != 0) {
        m_shotSaved = true;
        QTimer::singleShot(40, this, [this]() {
            this->grab().save(m_screenshotPath, "PNG");
        });
    }
}

void MainWindow::onDanceRunningChanged(bool running, const QString &patternName)
{
    m_dancing = running;
    m_danceBtn->setText(running ? QStringLiteral("STOP DANCE") : QStringLiteral("START BOARD DANCE"));
    m_danceBtn->setObjectName(running ? QStringLiteral("dangerBtn") : QStringLiteral("activeBtn"));
    m_danceBtn->style()->unpolish(m_danceBtn);
    m_danceBtn->style()->polish(m_danceBtn);
    if (running) {
        statusBar()->showMessage(QStringLiteral("Dancing: %1").arg(patternName));
    }
}

void MainWindow::onDemoCompleted()
{
    if (!m_screenshotPath.isEmpty() && !m_shotSaved) {
        m_shotSaved = true;
        this->grab().save(m_screenshotPath, "PNG");
    }
    if (m_exitOnDone) {
        m_exitCode = 0;
        QTimer::singleShot(150, qApp, &QApplication::quit);
    }
}

void MainWindow::updateUiEnabledState()
{
    m_transportCombo->setEnabled(!m_connected);
    m_endpointCombo->setEnabled(!m_connected);
    m_allOffBtn->setEnabled(m_connected);
    m_danceBtn->setEnabled(m_connected);
    for (int i = 0; i < 4; ++i) m_chimeBtns[i]->setEnabled(m_connected);
    for (int i = 0; i < 6; ++i) m_ledBtns[i]->setEnabled(m_connected);
    m_ledsOnBtn->setEnabled(m_connected);
    m_ledsOffBtn->setEnabled(m_connected);
    m_relayOnBtn->setEnabled(m_connected);
    m_relayOffBtn->setEnabled(m_connected);
    m_relayPulseBtn->setEnabled(m_connected);
    m_beepShortBtn->setEnabled(m_connected);
    m_beepLongBtn->setEnabled(m_connected);
    m_buzzerHoldBtn->setEnabled(m_connected);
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
    if (m_boardVis) {
        m_boardVis->setDarkTheme(m_darkTheme);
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
            "QLineEdit, QComboBox, QPlainTextEdit { background: #1e293b; border: 1px solid #475569; border-radius: 4px; padding: 4px 6px; color: #f8fafc; }"
            "QComboBox QAbstractItemView { background: #1e293b; color: #f8fafc; selection-background-color: #2563eb; }"
            "QPushButton { background: #1e293b; border: 1px solid #475569; border-radius: 4px; padding: 5px 10px; color: #f8fafc; font-weight: bold; }"
            "QPushButton:hover { background: #334155; }"
            "QPushButton:checked { background: #2563eb; border-color: #60a5fa; color: #ffffff; }"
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
            "QLabel#sdkCallBadge { font-family: monospace; background: #1e293b; color: #38bdf8; border: 1px solid #334155; border-radius: 4px; padding: 4px 8px; }"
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
            "QLineEdit, QComboBox, QPlainTextEdit { background: #ffffff; border: 1px solid #94a3b8; border-radius: 4px; padding: 4px 6px; color: #0f172a; }"
            "QComboBox QAbstractItemView { background: #ffffff; color: #0f172a; selection-background-color: #2563eb; selection-color: #ffffff; }"
            "QPushButton { background: #e2e8f0; border: 1px solid #94a3b8; border-radius: 4px; padding: 5px 10px; color: #0f172a; font-weight: bold; }"
            "QPushButton:hover { background: #cbd5e1; }"
            "QPushButton:checked { background: #2563eb; border-color: #1d4ed8; color: #ffffff; }"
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
            "QLabel#sdkCallBadge { font-family: monospace; background: #eff6ff; color: #1d4ed8; border: 1px solid #bfdbfe; border-radius: 4px; padding: 4px 8px; }"
            "QPlainTextEdit#monoBox { font-family: monospace; font-size: 11px; background: #f8fafc; }"
            "QStatusBar { background: #e2e8f0; color: #334155; border-top: 1px solid #cbd5e1; }"
        ));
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
    case DEMO_LOG_OK:    lvlCol = m_darkTheme ? "#4ade80" : "#15803d"; lvlStr = "OK  "; break;
    case DEMO_LOG_WARN:  lvlCol = m_darkTheme ? "#facc15" : "#b45309"; lvlStr = "WARN"; break;
    case DEMO_LOG_ERROR: lvlCol = m_darkTheme ? "#f87171" : "#dc2626"; lvlStr = "ERR "; break;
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
    QSettings s(QStringLiteral("OmniPy"), QStringLiteral("board_demo_gui"));
    int tIdx = s.value(QStringLiteral("transport"), 0).toInt();
    if (tIdx >= 0 && tIdx < m_transportCombo->count()) m_transportCombo->setCurrentIndex(tIdx);
    scanEndpoints();
    QString ep = s.value(QStringLiteral("endpoint")).toString();
    if (!ep.isEmpty()) m_endpointCombo->setCurrentText(ep);
    m_darkTheme = s.value(QStringLiteral("darkTheme"), false).toBool();
}

void MainWindow::saveSettings()
{
    QSettings s(QStringLiteral("OmniPy"), QStringLiteral("board_demo_gui"));
    s.setValue(QStringLiteral("transport"), m_transportCombo->currentIndex());
    s.setValue(QStringLiteral("endpoint"),  m_endpointCombo->currentText());
    s.setValue(QStringLiteral("darkTheme"), m_darkTheme);
}
