#include "mainwindow.hpp"

#include <QApplication>
#include <QCheckBox>
#include <QClipboard>
#include <QComboBox>
#include <QDateTime>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QGridLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>
#include <QMimeData>
#include <QPlainTextEdit>
#include <QProgressBar>
#include <QPushButton>
#include <QScrollBar>
#include <QSettings>
#include <QSplitter>
#include <QStatusBar>
#include <QStyle>
#include <QTabWidget>
#include <QTableWidget>
#include <QTextStream>
#include <QUrl>
#include <QVBoxLayout>
#include <cstring>

static const struct {
    const char *label;
    uint32_t    hz;
} kFreqPresets[] = {
    { "10 kHz",   10000U   },
    { "50 kHz",   50000U   },
    { "100 kHz",  100000U  },
    { "250 kHz",  250000U  },
    { "500 kHz",  500000U  },
    { "1 MHz",    1000000U },
    { "2 MHz",    2000000U },
    { "4 MHz",    4000000U }
};

static QString fmtHex32(uint32_t v)
{
    return QStringLiteral("0x%1").arg(QString::number(v, 16).toUpper().rightJustified(8, QLatin1Char('0')));
}

static QString fmtBytes(uint32_t bytes)
{
    if (bytes >= 1024U * 1024U) {
        return QStringLiteral("%1 MB").arg(bytes / (1024.0 * 1024.0), 0, 'f', 2);
    }
    if (bytes >= 1024U) {
        return QStringLiteral("%1 KB").arg(bytes / 1024.0, 0, 'f', 1);
    }
    return QStringLiteral("%1 B").arg(bytes);
}

static QString htmlEscape(const QString &s)
{
    QString out = s;
    out.replace(QLatin1Char('&'), QStringLiteral("&amp;"));
    out.replace(QLatin1Char('<'), QStringLiteral("&lt;"));
    out.replace(QLatin1Char('>'), QStringLiteral("&gt;"));
    return out;
}

MainWindow::MainWindow(bool persistSettings, QWidget *parent)
    : QMainWindow(parent)
    , m_persistSettings(persistSettings)
{
    std::memset(&m_loadedImage, 0, sizeof(m_loadedImage));
    setAcceptDrops(true);

    setupUi();
    applyStyles();

    m_worker = new ProgrammerWorker();
    m_worker->moveToThread(&m_workerThread);
    connect(&m_workerThread, &QThread::finished, m_worker, &QObject::deleteLater);

    connect(m_worker, &ProgrammerWorker::connectionChanged, this, &MainWindow::onConnectionChanged);
    connect(m_worker, &ProgrammerWorker::probeFinished,     this, &MainWindow::onProbeFinished);
    connect(m_worker, &ProgrammerWorker::progressUpdated,   this, &MainWindow::onProgressUpdated);
    connect(m_worker, &ProgrammerWorker::operationFinished, this, &MainWindow::onOperationFinished);
    connect(m_worker, &ProgrammerWorker::memReadFinished,   this, &MainWindow::onMemReadFinished);
    connect(m_worker, &ProgrammerWorker::logReceived,       this, &MainWindow::onLogReceived);

    m_workerThread.start();

    m_autoDetectTimer.setInterval(2000);
    connect(&m_autoDetectTimer, &QTimer::timeout, this, &MainWindow::onAutoDetectTick);

    onScanPorts();
    if (m_persistSettings) {
        loadSettings();
    }
    applyStyles();
    updateUiEnabledState();

    onLogReceived(STM32_LOG_INFO,
                  QStringLiteral("STM32 JTAG / SWD End-User Programmer ready. Select connection, load .hex/.bin/.elf/.srec (or drag & drop), and click PROGRAM STM32."));
}

MainWindow::~MainWindow()
{
    m_autoDetectTimer.stop();
    if (m_persistSettings) {
        saveSettings();
    }
    if (m_worker) {
        m_worker->requestAbort();
        QMetaObject::invokeMethod(m_worker, "disconnectBoard", Qt::BlockingQueuedConnection);
    }
    m_workerThread.quit();
    m_workerThread.wait(3000);

    if (m_hasImage) {
        omni_fw_image_free(&m_loadedImage);
        m_hasImage = false;
    }
}

void MainWindow::setupUi()
{
    setWindowTitle(QStringLiteral("OmniPy STM32 JTAG / SWD Programmer"));
    resize(1220, 840);

    auto *central = new QWidget(this);
    auto *rootLay = new QVBoxLayout(central);
    rootLay->setContentsMargins(10, 10, 10, 8);
    rootLay->setSpacing(8);

    /* =====================================================================
     * 1. Connection Bar
     * ===================================================================== */
    auto *connBox = new QGroupBox(QStringLiteral("1. Programmer Connection"));
    auto *connLay = new QVBoxLayout(connBox);
    connLay->setContentsMargins(10, 8, 10, 8);
    connLay->setSpacing(6);

    auto *connRow1 = new QHBoxLayout();
    m_transportCombo = new QComboBox();
    m_transportCombo->addItem(QStringLiteral("USB Serial (CDC)"),             0);
    m_transportCombo->addItem(QStringLiteral("Wi-Fi / Emu Z-UDP (:15555)"),   1);
    m_transportCombo->addItem(QStringLiteral("Wi-Fi / Emu Z-TCP (:15555)"),   2);
    m_transportCombo->addItem(QStringLiteral("JLayer v1 Remote (:15554)"),    3);
    m_transportCombo->setMinimumWidth(195);

    m_endpointCombo = new QComboBox();
    m_endpointCombo->setEditable(true);
    m_endpointCombo->setMinimumWidth(260);
    m_endpointCombo->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);

    m_scanPortsBtn = new QPushButton(QStringLiteral("Scan Ports"));

    m_backendCombo = new QComboBox();
    m_backendCombo->addItem(QStringLiteral("Auto (Recommended)"),            STM32_BACKEND_AUTO);
    m_backendCombo->addItem(QStringLiteral("In-Firmware + SPI Vault"),       STM32_BACKEND_FW_VAULT);
    m_backendCombo->addItem(QStringLiteral("Direct SJTAG/SWD (TIM8+DMA2)"),  STM32_BACKEND_SJTAG);
    m_backendCombo->addItem(QStringLiteral("Wiegand GPIO Bit-Bang SWD"),     STM32_BACKEND_GPIO_SWD);
    m_backendCombo->addItem(QStringLiteral("JLayer v1 Remote JTAG"),         STM32_BACKEND_JLAYER);
    m_backendCombo->setMinimumWidth(215);

    m_connectBtn = new QPushButton(QStringLiteral("Connect"));
    m_connectBtn->setObjectName(QStringLiteral("primaryBtn"));
    m_connectBtn->setMinimumWidth(115);

    m_themeBtn = new QPushButton(QStringLiteral("Dark Theme"));
    m_themeBtn->setToolTip(QStringLiteral("Switch between Light and Dark application themes"));

    connRow1->addWidget(new QLabel(QStringLiteral("Transport:")));
    connRow1->addWidget(m_transportCombo);
    connRow1->addWidget(new QLabel(QStringLiteral("Port / Host:")));
    connRow1->addWidget(m_endpointCombo, 1);
    connRow1->addWidget(m_scanPortsBtn);
    connRow1->addWidget(new QLabel(QStringLiteral("Backend:")));
    connRow1->addWidget(m_backendCombo);
    connRow1->addWidget(m_connectBtn);
    connRow1->addWidget(m_themeBtn);

    m_connBadge = new QLabel(QStringLiteral("Status: Disconnected"));
    m_connBadge->setObjectName(QStringLiteral("badgeMuted"));

    connLay->addLayout(connRow1);
    connLay->addWidget(m_connBadge);
    rootLay->addWidget(connBox);

    /* =====================================================================
     * 2. Middle Split: Left = Connected STM32 Target | Right = Firmware & Actions
     * ===================================================================== */
    auto *midSplit = new QSplitter(Qt::Horizontal);

    /* ----- LEFT: STM32 Target Setup & Detection ----- */
    auto *targetBox = new QGroupBox(QStringLiteral("2. Connected STM32 Target"));
    auto *targetLay = new QVBoxLayout(targetBox);
    targetLay->setContentsMargins(10, 8, 10, 8);
    targetLay->setSpacing(8);

    auto *cfgGrid = new QGridLayout();
    m_familyCombo = new QComboBox();
    size_t famCount = 0;
    const stm32_family_desc_t *fams = stm32_family_table(&famCount);
    for (size_t i = 0; i < famCount; ++i) {
        m_familyCombo->addItem(QString::fromLatin1(fams[i].display_name),
                               static_cast<int>(fams[i].vendor_id));
    }

    m_ifaceCombo = new QComboBox();
    m_ifaceCombo->addItem(QStringLiteral("SWD (2/3-wire ARM)"),       STM32_IFACE_SWD);
    m_ifaceCombo->addItem(QStringLiteral("JTAG (4/5-wire 1149.1)"),   STM32_IFACE_JTAG);
    m_ifaceCombo->addItem(QStringLiteral("Auto (SWD -> JTAG)"),       STM32_IFACE_AUTO);

    m_freqCombo = new QComboBox();
    m_freqCombo->setEditable(true);
    for (const auto &p : kFreqPresets) {
        m_freqCombo->addItem(QString::fromLatin1(p.label), QVariant::fromValue<quint32>(p.hz));
    }
    m_freqCombo->setCurrentIndex(4); /* 500 kHz */

    m_srstChk = new QCheckBox(QStringLiteral("Use nSRST (Under Reset)"));
    m_k8Chk   = new QCheckBox(QStringLiteral("K8 Header (FW only)"));

    cfgGrid->addWidget(new QLabel(QStringLiteral("STM32 Family:")), 0, 0);
    cfgGrid->addWidget(m_familyCombo,                               0, 1, 1, 3);
    cfgGrid->addWidget(new QLabel(QStringLiteral("Interface:")),    1, 0);
    cfgGrid->addWidget(m_ifaceCombo,                                1, 1);
    cfgGrid->addWidget(new QLabel(QStringLiteral("Clock:")),        1, 2);
    cfgGrid->addWidget(m_freqCombo,                                 1, 3);
    cfgGrid->addWidget(m_srstChk,                                   2, 0, 1, 2);
    cfgGrid->addWidget(m_k8Chk,                                     2, 2, 1, 2);
    targetLay->addLayout(cfgGrid);

    auto *probeRow = new QHBoxLayout();
    m_detectBtn = new QPushButton(QStringLiteral("Detect STM32"));
    m_detectBtn->setObjectName(QStringLiteral("primaryBtn"));
    m_autoDetectChk = new QCheckBox(QStringLiteral("Auto-Detect (2s)"));
    probeRow->addWidget(m_detectBtn, 1);
    probeRow->addWidget(m_autoDetectChk);
    targetLay->addLayout(probeRow);

    m_targetBanner = new QLabel(QStringLiteral("STM32 TARGET: NOT PROBED"));
    m_targetBanner->setAlignment(Qt::AlignCenter);
    m_targetBanner->setObjectName(QStringLiteral("bannerIdle"));
    m_targetBanner->setMinimumHeight(36);
    targetLay->addWidget(m_targetBanner);

    auto *infoGrid = new QGridLayout();
    infoGrid->setHorizontalSpacing(10);
    infoGrid->setVerticalSpacing(4);
    auto makeMonoVal = []() {
        auto *l = new QLabel(QStringLiteral("--"));
        l->setObjectName(QStringLiteral("monoLabel"));
        return l;
    };
    m_valCore   = makeMonoVal();
    m_valDpidr  = makeMonoVal();
    m_valApIdr  = makeMonoVal();
    m_valCpuid  = makeMonoVal();
    m_valDbgmcu = makeMonoVal();
    m_valMemory = makeMonoVal();

    infoGrid->addWidget(new QLabel(QStringLiteral("ARM Core:")),    0, 0);
    infoGrid->addWidget(m_valCore,                                  0, 1);
    infoGrid->addWidget(new QLabel(QStringLiteral("Memory:")),      0, 2);
    infoGrid->addWidget(m_valMemory,                                0, 3);
    infoGrid->addWidget(new QLabel(QStringLiteral("DPIDR/ID:")),    1, 0);
    infoGrid->addWidget(m_valDpidr,                                 1, 1);
    infoGrid->addWidget(new QLabel(QStringLiteral("AP_IDR:")),      1, 2);
    infoGrid->addWidget(m_valApIdr,                                 1, 3);
    infoGrid->addWidget(new QLabel(QStringLiteral("CPUID:")),       2, 0);
    infoGrid->addWidget(m_valCpuid,                                 2, 1);
    infoGrid->addWidget(new QLabel(QStringLiteral("DBGMCU ID:")),   2, 2);
    infoGrid->addWidget(m_valDbgmcu,                                2, 3);
    targetLay->addLayout(infoGrid);
    targetLay->addStretch();

    midSplit->addWidget(targetBox);

    /* ----- RIGHT: Firmware Image & Programming Controls ----- */
    auto *fwBox = new QGroupBox(QStringLiteral("3. Firmware Image & Programming Actions"));
    auto *fwLay = new QVBoxLayout(fwBox);
    fwLay->setContentsMargins(10, 8, 10, 8);
    fwLay->setSpacing(6);

    auto *fileRow = new QHBoxLayout();
    m_fileEdit = new QLineEdit();
    m_fileEdit->setReadOnly(true);
    m_fileEdit->setPlaceholderText(QStringLiteral("Browse or drag & drop .hex, .bin, .elf, or .srec file..."));
    m_browseBtn = new QPushButton(QStringLiteral("Browse..."));
    fileRow->addWidget(m_fileEdit, 1);
    fileRow->addWidget(m_browseBtn);
    fwLay->addLayout(fileRow);

    auto *addrRow = new QHBoxLayout();
    m_baseAddrEdit = new QLineEdit(QStringLiteral("0x08000000"));
    m_baseAddrEdit->setMaximumWidth(130);
    m_vaultTagEdit = new QLineEdit();
    m_vaultTagEdit->setMaxLength(OMNI_VAULT_TAG_LEN - 1);
    m_vaultTagEdit->setPlaceholderText(QStringLiteral("Auto from filename (FW backend)"));
    addrRow->addWidget(new QLabel(QStringLiteral("BIN Base Addr:")));
    addrRow->addWidget(m_baseAddrEdit);
    addrRow->addSpacing(10);
    addrRow->addWidget(new QLabel(QStringLiteral("Vault Tag:")));
    addrRow->addWidget(m_vaultTagEdit, 1);
    fwLay->addLayout(addrRow);

    m_fileSummaryLbl = new QLabel(QStringLiteral("No firmware file loaded."));
    m_fileSummaryLbl->setObjectName(QStringLiteral("subtleLabel"));
    fwLay->addWidget(m_fileSummaryLbl);

    m_segTable = new QTableWidget(0, 5);
    m_segTable->setHorizontalHeaderLabels({
        QStringLiteral("#"), QStringLiteral("Segment"), QStringLiteral("Target Address"),
        QStringLiteral("Size"), QStringLiteral("CRC32")
    });
    m_segTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_segTable->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_segTable->verticalHeader()->setVisible(false);
    m_segTable->horizontalHeader()->setStretchLastSection(true);
    m_segTable->setAlternatingRowColors(true);
    m_segTable->setMaximumHeight(115);
    fwLay->addWidget(m_segTable);

    auto *optRow = new QHBoxLayout();
    m_optEraseChk    = new QCheckBox(QStringLiteral("Erase Flash"));
    m_optVerifyChk   = new QCheckBox(QStringLiteral("Verify CRC32"));
    m_optResetRunChk = new QCheckBox(QStringLiteral("Reset && Run"));
    m_optEraseChk->setChecked(true);
    m_optVerifyChk->setChecked(true);
    m_optResetRunChk->setChecked(true);
    optRow->addWidget(m_optEraseChk);
    optRow->addWidget(m_optVerifyChk);
    optRow->addWidget(m_optResetRunChk);
    optRow->addStretch();
    fwLay->addLayout(optRow);

    auto *actRow = new QHBoxLayout();
    m_programBtn = new QPushButton(QStringLiteral("PROGRAM STM32"));
    m_programBtn->setObjectName(QStringLiteral("programBtn"));
    m_programBtn->setMinimumHeight(40);

    m_verifyBtn   = new QPushButton(QStringLiteral("Verify"));
    m_eraseBtn    = new QPushButton(QStringLiteral("Erase..."));
    m_read256Btn  = new QPushButton(QStringLiteral("Read 256B"));
    m_dumpFileBtn = new QPushButton(QStringLiteral("Dump Flash..."));
    m_resetBtn    = new QPushButton(QStringLiteral("Reset"));
    m_abortBtn    = new QPushButton(QStringLiteral("ABORT"));
    m_abortBtn->setObjectName(QStringLiteral("dangerBtn"));
    m_abortBtn->setMinimumHeight(40);

    actRow->addWidget(m_programBtn, 2);
    actRow->addWidget(m_verifyBtn);
    actRow->addWidget(m_eraseBtn);
    actRow->addWidget(m_read256Btn);
    actRow->addWidget(m_dumpFileBtn);
    actRow->addWidget(m_resetBtn);
    actRow->addWidget(m_abortBtn);
    fwLay->addLayout(actRow);

    midSplit->addWidget(fwBox);
    midSplit->setStretchFactor(0, 4);
    midSplit->setStretchFactor(1, 6);

    /* =====================================================================
     * 3. Prominent Progress Status Panel
     * ===================================================================== */
    auto *progBox = new QGroupBox(QStringLiteral("4. Programming Progress & Live Status"));
    auto *progLay = new QVBoxLayout(progBox);
    progLay->setContentsMargins(10, 8, 10, 8);
    progLay->setSpacing(6);

    /* Stage Stepper Pills */
    auto *stepRow = new QHBoxLayout();
    stepRow->setSpacing(6);
    auto makeStep = [](const QString &txt) {
        auto *l = new QLabel(txt);
        l->setAlignment(Qt::AlignCenter);
        l->setObjectName(QStringLiteral("stepPending"));
        l->setMinimumHeight(24);
        return l;
    };
    m_stepProbe   = makeStep(QStringLiteral("1. Probe"));
    m_stepStage   = makeStep(QStringLiteral("2. Stage"));
    m_stepErase   = makeStep(QStringLiteral("3. Erase"));
    m_stepProgram = makeStep(QStringLiteral("4. Program"));
    m_stepVerify  = makeStep(QStringLiteral("5. Verify"));
    m_stepReset   = makeStep(QStringLiteral("6. Reset"));
    stepRow->addWidget(m_stepProbe, 1);
    stepRow->addWidget(m_stepStage, 1);
    stepRow->addWidget(m_stepErase, 1);
    stepRow->addWidget(m_stepProgram, 1);
    stepRow->addWidget(m_stepVerify, 1);
    stepRow->addWidget(m_stepReset, 1);
    progLay->addLayout(stepRow);

    /* Progress Bar */
    m_progressBar = new QProgressBar();
    m_progressBar->setRange(0, 100);
    m_progressBar->setValue(0);
    m_progressBar->setMinimumHeight(24);
    m_progressBar->setFormat(QStringLiteral("IDLE — 0%"));
    progLay->addWidget(m_progressBar);

    /* Telemetry Badges Row */
    auto *teleRow = new QHBoxLayout();
    m_stageBadge   = new QLabel(QStringLiteral("Stage: IDLE"));
    m_bytesBadge   = new QLabel(QStringLiteral("Transferred: --"));
    m_speedBadge   = new QLabel(QStringLiteral("Speed: -- KB/s"));
    m_elapsedBadge = new QLabel(QStringLiteral("Elapsed: 0.00 s"));
    m_resultBadge  = new QLabel(QStringLiteral("READY"));
    m_stageBadge->setObjectName(QStringLiteral("badgeMuted"));
    m_bytesBadge->setObjectName(QStringLiteral("badgeMuted"));
    m_speedBadge->setObjectName(QStringLiteral("badgeMuted"));
    m_elapsedBadge->setObjectName(QStringLiteral("badgeMuted"));
    m_resultBadge->setObjectName(QStringLiteral("badgeMuted"));
    m_resultBadge->setMinimumWidth(95);
    m_resultBadge->setAlignment(Qt::AlignCenter);

    teleRow->addWidget(m_stageBadge);
    teleRow->addWidget(m_bytesBadge);
    teleRow->addWidget(m_speedBadge);
    teleRow->addWidget(m_elapsedBadge);
    teleRow->addStretch();
    teleRow->addWidget(m_resultBadge);
    progLay->addLayout(teleRow);

    m_statusLineLbl = new QLabel(QStringLiteral("Ready. Connect to OmniPy programmer board to begin."));
    m_statusLineLbl->setObjectName(QStringLiteral("monoLabel"));
    progLay->addWidget(m_statusLineLbl);

    /* =====================================================================
     * 4. Bottom Vertical Split (Top Area vs Log / Hex Dump / Wiring Tabs)
     * ===================================================================== */
    auto *vSplit = new QSplitter(Qt::Vertical);
    auto *upperWrap = new QWidget();
    auto *upperLay  = new QVBoxLayout(upperWrap);
    upperLay->setContentsMargins(0, 0, 0, 0);
    upperLay->setSpacing(8);
    upperLay->addWidget(midSplit, 1);
    upperLay->addWidget(progBox);
    vSplit->addWidget(upperWrap);

    m_bottomTabs = new QTabWidget();

    /* Tab 1: Activity Log */
    auto *logTab = new QWidget();
    auto *logLay = new QVBoxLayout(logTab);
    logLay->setContentsMargins(6, 6, 6, 6);
    logLay->setSpacing(5);

    auto *logToolRow = new QHBoxLayout();
    m_logFilterCombo = new QComboBox();
    m_logFilterCombo->addItem(QStringLiteral("All (Debug+)"),       STM32_LOG_DEBUG);
    m_logFilterCombo->addItem(QStringLiteral("Info & Above"),       STM32_LOG_INFO);
    m_logFilterCombo->addItem(QStringLiteral("Warnings & Errors"),  STM32_LOG_WARN);
    m_logFilterCombo->setCurrentIndex(1);

    m_autoScrollChk = new QCheckBox(QStringLiteral("Auto-scroll"));
    m_autoScrollChk->setChecked(true);
    m_saveLogBtn  = new QPushButton(QStringLiteral("Save Log..."));
    m_copyLogBtn  = new QPushButton(QStringLiteral("Copy Log"));
    m_clearLogBtn = new QPushButton(QStringLiteral("Clear"));

    logToolRow->addWidget(new QLabel(QStringLiteral("Filter:")));
    logToolRow->addWidget(m_logFilterCombo);
    logToolRow->addWidget(m_autoScrollChk);
    logToolRow->addStretch();
    logToolRow->addWidget(m_saveLogBtn);
    logToolRow->addWidget(m_copyLogBtn);
    logToolRow->addWidget(m_clearLogBtn);
    logLay->addLayout(logToolRow);

    m_logView = new QPlainTextEdit();
    m_logView->setReadOnly(true);
    m_logView->setMaximumBlockCount(3000);
    m_logView->setObjectName(QStringLiteral("monoBox"));
    logLay->addWidget(m_logView, 1);
    m_bottomTabs->addTab(logTab, QStringLiteral("Programmer Log"));

    /* Tab 2: Memory Hex Dump */
    m_hexDumpView = new QPlainTextEdit();
    m_hexDumpView->setReadOnly(true);
    m_hexDumpView->setObjectName(QStringLiteral("monoBox"));
    m_hexDumpView->setPlainText(QStringLiteral("Click 'Read 256B' or 'Dump Flash...' to inspect STM32 flash/memory contents."));
    m_bottomTabs->addTab(m_hexDumpView, QStringLiteral("Memory Hex Dump"));

    /* Tab 3: Wiring Reference */
    auto *wiringView = new QPlainTextEdit();
    wiringView->setReadOnly(true);
    wiringView->setObjectName(QStringLiteral("monoBox"));
    wiringView->setPlainText(QStringLiteral(
        "OmniPy Gen3 -> External STM32 Target Wiring (50-ohm Protected Wiegand Port J4 / J3)\n"
        "=====================================================================================\n"
        "  OmniPy Pin        STM32F429 Pin    ARM SWD (2/3-wire)      4/5-Wire JTAG\n"
        "  ----------------  ---------------  ----------------------  -----------------------\n"
        "  J4.2  (GND)       VSS              Target GND              Target GND\n"
        "  J4.3  (WD0)       PE10             Target SWCLK (PA14)     Target TCK  (PA14)\n"
        "  J4.4  (WD1)       PE9              Target SWDIO (PA13)     Target TMS  (PA13)\n"
        "  J3.1  (RED)       PE8              (not needed)            Target TDI  (PA15)\n"
        "  J3.2  (GRN)       PE7              (not needed)            Target TDO  (PB3)\n"
        "  J3.3  (YEL)       PA3              Target NRST (optional)  Target NRST (optional)\n"
        "\n"
        "Quick End-User Tips:\n"
        "  * Ensure the target STM32 board is powered (3.3V) and shares GND (J4.2) with OmniPy.\n"
        "  * If target firmware disables SWD pins or enters sleep, enable 'Use nSRST (Under Reset)'.\n"
        "  * Supported formats: Intel HEX (.hex), ELF32 (.elf), Motorola S-Record (.srec), Raw Binary (.bin).\n"
        "  * Drag & drop any firmware file directly onto this window to load it.\n"));
    m_bottomTabs->addTab(wiringView, QStringLiteral("STM32 Wiring Guide"));

    vSplit->addWidget(m_bottomTabs);
    vSplit->setStretchFactor(0, 3);
    vSplit->setStretchFactor(1, 2);

    rootLay->addWidget(vSplit, 1);
    setCentralWidget(central);
    statusBar()->showMessage(QStringLiteral("Disconnected"));

    QMenu *viewMenu = menuBar()->addMenu(QStringLiteral("&View"));
    QAction *actLight = viewMenu->addAction(QStringLiteral("&Light Theme"));
    QAction *actDark  = viewMenu->addAction(QStringLiteral("&Dark Theme"));
    connect(actLight, &QAction::triggered, this, [this]() { applyTheme(false); });
    connect(actDark,  &QAction::triggered, this, [this]() { applyTheme(true); });

    /* Signals */
    connect(m_transportCombo, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, &MainWindow::onTransportChanged);
    connect(m_scanPortsBtn,  &QPushButton::clicked, this, &MainWindow::onScanPorts);
    connect(m_connectBtn,    &QPushButton::clicked, this, &MainWindow::onConnectToggle);
    connect(m_themeBtn,      &QPushButton::clicked, this, &MainWindow::onToggleTheme);

    connect(m_browseBtn,     &QPushButton::clicked, this, &MainWindow::onBrowseFirmware);
    connect(m_baseAddrEdit,  &QLineEdit::editingFinished, this, &MainWindow::onBaseAddrEdited);

    connect(m_detectBtn,     &QPushButton::clicked, this, &MainWindow::onDetectTarget);
    connect(m_autoDetectChk, &QCheckBox::toggled,   this, &MainWindow::onAutoDetectToggled);

    connect(m_programBtn,    &QPushButton::clicked, this, &MainWindow::onProgramClicked);
    connect(m_verifyBtn,     &QPushButton::clicked, this, &MainWindow::onVerifyClicked);
    connect(m_eraseBtn,      &QPushButton::clicked, this, &MainWindow::onEraseClicked);
    connect(m_read256Btn,    &QPushButton::clicked, this, &MainWindow::onReadPreviewClicked);
    connect(m_dumpFileBtn,   &QPushButton::clicked, this, &MainWindow::onDumpToFileClicked);
    connect(m_resetBtn,      &QPushButton::clicked, this, &MainWindow::onResetClicked);
    connect(m_abortBtn,      &QPushButton::clicked, this, &MainWindow::onAbortClicked);

    connect(m_logFilterCombo, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, &MainWindow::onLogFilterChanged);
    connect(m_saveLogBtn,    &QPushButton::clicked, this, &MainWindow::onSaveLog);
    connect(m_copyLogBtn,    &QPushButton::clicked, this, &MainWindow::onCopyLog);
    connect(m_clearLogBtn,   &QPushButton::clicked, this, &MainWindow::onClearLog);
}

void MainWindow::onToggleTheme()
{
    applyTheme(!m_darkTheme);
}

void MainWindow::applyTheme(bool dark)
{
    m_darkTheme = dark;
    applyStyles();
    if (m_persistSettings) {
        QSettings s;
        s.setValue(QStringLiteral("darkTheme"), dark);
    }
}

void MainWindow::applyStyles()
{
    if (m_themeBtn) {
        m_themeBtn->setText(m_darkTheme ? QStringLiteral("Light Theme") : QStringLiteral("Dark Theme"));
    }

    if (m_darkTheme) {
        setStyleSheet(QStringLiteral(
            "QMainWindow { background: #0f172a; color: #e2e8f0; }"
            "QWidget { color: #e2e8f0; font-size: 12px; }"
            "QMenuBar { background: #0b1220; color: #e2e8f0; border-bottom: 1px solid #263449; }"
            "QMenuBar::item:selected { background: #1e3a8a; }"
            "QMenu { background: #1e293b; color: #e2e8f0; border: 1px solid #334155; }"
            "QMenu::item:selected { background: #2563eb; color: #ffffff; }"
            "QGroupBox { border: 1px solid #263449; border-radius: 6px; margin-top: 10px; padding-top: 6px; font-weight: bold; color: #93c5fd; background: #131d31; }"
            "QGroupBox::title { subcontrol-origin: margin; left: 10px; padding: 0 5px; }"
            "QLineEdit, QComboBox, QTableWidget, QPlainTextEdit { background: #0b1220; border: 1px solid #2b3c55; border-radius: 4px; padding: 4px 6px; color: #f1f5f9; }"
            "QComboBox QAbstractItemView { background: #0f172a; color: #f1f5f9; selection-background-color: #2563eb; }"
            "QTableWidget { alternate-background-color: #111b2e; gridline-color: #1f2e46; }"
            "QHeaderView::section { background: #1e293b; color: #cbd5e1; padding: 4px; border: 1px solid #2b3c55; font-weight: bold; }"
            "QPushButton { background: #1f304a; border: 1px solid #355075; border-radius: 4px; padding: 5px 11px; color: #f8fafc; font-weight: bold; }"
            "QPushButton:hover { background: #294061; }"
            "QPushButton:disabled { background: #172033; color: #64748b; border-color: #243045; }"
            "QPushButton#primaryBtn { background: #1d4ed8; border-color: #3b82f6; color: #ffffff; }"
            "QPushButton#primaryBtn:hover { background: #2563eb; }"
            "QPushButton#programBtn { background: #15803d; border-color: #22c55e; color: #ffffff; font-size: 13px; }"
            "QPushButton#programBtn:hover { background: #16a34a; }"
            "QPushButton#dangerBtn { background: #991b1b; border-color: #ef4444; color: #ffffff; }"
            "QPushButton#dangerBtn:hover { background: #b91c1c; }"
            "QProgressBar { border: 1px solid #2e405b; border-radius: 5px; text-align: center; background: #0b1220; font-weight: bold; color: #f8fafc; }"
            "QProgressBar::chunk { background: #2563eb; border-radius: 4px; }"
            "QTabWidget::pane { border: 1px solid #263449; background: #131d31; }"
            "QTabBar::tab { background: #1e293b; color: #cbd5e1; padding: 6px 14px; border: 1px solid #263449; border-bottom: none; border-top-left-radius: 4px; border-top-right-radius: 4px; }"
            "QTabBar::tab:selected { background: #2563eb; color: #ffffff; font-weight: bold; }"
            "QLabel#bannerIdle { background: #1e293b; border: 1px solid #475569; border-radius: 5px; color: #cbd5e1; font-weight: bold; font-size: 13px; padding: 4px; }"
            "QLabel#bannerAttached { background: #14532d; border: 2px solid #22c55e; border-radius: 5px; color: #dcfce7; font-weight: bold; font-size: 13px; padding: 4px; }"
            "QLabel#bannerDetached { background: #7f1d1d; border: 2px solid #ef4444; border-radius: 5px; color: #fee2e2; font-weight: bold; font-size: 13px; padding: 4px; }"
            "QLabel#badgeMuted { background: #1e293b; color: #cbd5e1; border: 1px solid #334155; border-radius: 4px; padding: 3px 8px; }"
            "QLabel#badgeRunning { background: #1e3a8a; color: #bfdbfe; border: 1px solid #3b82f6; border-radius: 4px; padding: 3px 8px; font-weight: bold; }"
            "QLabel#badgePass { background: #14532d; color: #86efac; border: 1px solid #22c55e; border-radius: 4px; padding: 3px 8px; font-weight: bold; }"
            "QLabel#badgeFail { background: #7f1d1d; color: #fca5a5; border: 1px solid #ef4444; border-radius: 4px; padding: 3px 8px; font-weight: bold; }"
            "QLabel#badgeWarn { background: #78350f; color: #fde68a; border: 1px solid #f59e0b; border-radius: 4px; padding: 3px 8px; font-weight: bold; }"
            "QLabel#stepPending { background: #1a2438; color: #64748b; border: 1px solid #293852; border-radius: 4px; font-weight: bold; }"
            "QLabel#stepActive { background: #1d4ed8; color: #ffffff; border: 1px solid #60a5fa; border-radius: 4px; font-weight: bold; }"
            "QLabel#stepDone { background: #14532d; color: #86efac; border: 1px solid #22c55e; border-radius: 4px; font-weight: bold; }"
            "QLabel#stepError { background: #7f1d1d; color: #fecaca; border: 1px solid #ef4444; border-radius: 4px; font-weight: bold; }"
            "QLabel#monoLabel { font-family: monospace; color: #e2e8f0; }"
            "QLabel#subtleLabel { color: #94a3b8; }"
            "QPlainTextEdit#monoBox { font-family: monospace; font-size: 11px; }"
            "QStatusBar { background: #0b1220; color: #cbd5e1; border-top: 1px solid #263449; }"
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
            "QLineEdit, QComboBox, QTableWidget, QPlainTextEdit { background: #ffffff; border: 1px solid #94a3b8; border-radius: 4px; padding: 4px 6px; color: #0f172a; }"
            "QComboBox QAbstractItemView { background: #ffffff; color: #0f172a; selection-background-color: #2563eb; selection-color: #ffffff; }"
            "QTableWidget { alternate-background-color: #f8fafc; gridline-color: #e2e8f0; }"
            "QHeaderView::section { background: #e2e8f0; color: #1e293b; padding: 4px; border: 1px solid #cbd5e1; font-weight: bold; }"
            "QPushButton { background: #e2e8f0; border: 1px solid #94a3b8; border-radius: 4px; padding: 5px 11px; color: #0f172a; font-weight: bold; }"
            "QPushButton:hover { background: #cbd5e1; }"
            "QPushButton:disabled { background: #f1f5f9; color: #94a3b8; border-color: #cbd5e1; }"
            "QPushButton#primaryBtn { background: #2563eb; border-color: #1d4ed8; color: #ffffff; }"
            "QPushButton#primaryBtn:hover { background: #1d4ed8; }"
            "QPushButton#programBtn { background: #16a34a; border-color: #15803d; color: #ffffff; font-size: 13px; }"
            "QPushButton#programBtn:hover { background: #15803d; }"
            "QPushButton#dangerBtn { background: #dc2626; border-color: #b91c1c; color: #ffffff; }"
            "QPushButton#dangerBtn:hover { background: #b91c1c; }"
            "QProgressBar { border: 1px solid #94a3b8; border-radius: 5px; text-align: center; background: #e2e8f0; font-weight: bold; color: #0f172a; }"
            "QProgressBar::chunk { background: #2563eb; border-radius: 4px; }"
            "QTabWidget::pane { border: 1px solid #cbd5e1; background: #ffffff; }"
            "QTabBar::tab { background: #e2e8f0; color: #334155; padding: 6px 14px; border: 1px solid #cbd5e1; border-bottom: none; border-top-left-radius: 4px; border-top-right-radius: 4px; }"
            "QTabBar::tab:selected { background: #2563eb; color: #ffffff; font-weight: bold; }"
            "QLabel#bannerIdle { background: #e2e8f0; border: 1px solid #94a3b8; border-radius: 5px; color: #334155; font-weight: bold; font-size: 13px; padding: 4px; }"
            "QLabel#bannerAttached { background: #dcfce7; border: 2px solid #16a34a; border-radius: 5px; color: #14532d; font-weight: bold; font-size: 13px; padding: 4px; }"
            "QLabel#bannerDetached { background: #fee2e2; border: 2px solid #dc2626; border-radius: 5px; color: #7f1d1d; font-weight: bold; font-size: 13px; padding: 4px; }"
            "QLabel#badgeMuted { background: #e2e8f0; color: #334155; border: 1px solid #cbd5e1; border-radius: 4px; padding: 3px 8px; }"
            "QLabel#badgeRunning { background: #dbeafe; color: #1e40af; border: 1px solid #3b82f6; border-radius: 4px; padding: 3px 8px; font-weight: bold; }"
            "QLabel#badgePass { background: #dcfce7; color: #166534; border: 1px solid #22c55e; border-radius: 4px; padding: 3px 8px; font-weight: bold; }"
            "QLabel#badgeFail { background: #fee2e2; color: #991b1b; border: 1px solid #ef4444; border-radius: 4px; padding: 3px 8px; font-weight: bold; }"
            "QLabel#badgeWarn { background: #fef3c7; color: #92400e; border: 1px solid #f59e0b; border-radius: 4px; padding: 3px 8px; font-weight: bold; }"
            "QLabel#stepPending { background: #e2e8f0; color: #64748b; border: 1px solid #cbd5e1; border-radius: 4px; font-weight: bold; }"
            "QLabel#stepActive { background: #2563eb; color: #ffffff; border: 1px solid #1d4ed8; border-radius: 4px; font-weight: bold; }"
            "QLabel#stepDone { background: #dcfce7; color: #166534; border: 1px solid #22c55e; border-radius: 4px; font-weight: bold; }"
            "QLabel#stepError { background: #fee2e2; color: #991b1b; border: 1px solid #ef4444; border-radius: 4px; font-weight: bold; }"
            "QLabel#monoLabel { font-family: monospace; color: #0f172a; }"
            "QLabel#subtleLabel { color: #475569; }"
            "QPlainTextEdit#monoBox { font-family: monospace; font-size: 11px; }"
            "QStatusBar { background: #e2e8f0; color: #334155; border-top: 1px solid #cbd5e1; }"
        ));
    }
    rebuildLogView();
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

void MainWindow::loadSettings()
{
    QSettings s;
    int tIdx = s.value(QStringLiteral("transport"), 0).toInt();
    if (tIdx >= 0 && tIdx < m_transportCombo->count()) m_transportCombo->setCurrentIndex(tIdx);
    int bIdx = s.value(QStringLiteral("backend"), 0).toInt();
    if (bIdx >= 0 && bIdx < m_backendCombo->count()) m_backendCombo->setCurrentIndex(bIdx);
    int fIdx = s.value(QStringLiteral("family"), 0).toInt();
    if (fIdx >= 0 && fIdx < m_familyCombo->count()) m_familyCombo->setCurrentIndex(fIdx);
    int iIdx = s.value(QStringLiteral("iface"), 0).toInt();
    if (iIdx >= 0 && iIdx < m_ifaceCombo->count()) m_ifaceCombo->setCurrentIndex(iIdx);
    QString freq = s.value(QStringLiteral("freq"), QStringLiteral("500 kHz")).toString();
    if (!freq.isEmpty()) m_freqCombo->setCurrentText(freq);
    QString ep = s.value(QStringLiteral("endpoint")).toString();
    if (!ep.isEmpty() && tIdx != 0) m_endpointCombo->setCurrentText(ep);
    m_baseAddrEdit->setText(s.value(QStringLiteral("baseAddr"), QStringLiteral("0x08000000")).toString());
    m_lastDir   = s.value(QStringLiteral("lastDir")).toString();
    m_darkTheme = s.value(QStringLiteral("darkTheme"), false).toBool();
}

void MainWindow::saveSettings()
{
    QSettings s;
    s.setValue(QStringLiteral("transport"), m_transportCombo->currentIndex());
    s.setValue(QStringLiteral("backend"),   m_backendCombo->currentIndex());
    s.setValue(QStringLiteral("family"),    m_familyCombo->currentIndex());
    s.setValue(QStringLiteral("iface"),     m_ifaceCombo->currentIndex());
    s.setValue(QStringLiteral("freq"),      m_freqCombo->currentText());
    s.setValue(QStringLiteral("endpoint"),  m_endpointCombo->currentText());
    s.setValue(QStringLiteral("baseAddr"),  m_baseAddrEdit->text());
    s.setValue(QStringLiteral("lastDir"),   m_lastDir);
    s.setValue(QStringLiteral("darkTheme"), m_darkTheme);
}

/* ============================================================================
 * Drag & Drop Firmware Loading
 * ============================================================================ */
void MainWindow::dragEnterEvent(QDragEnterEvent *event)
{
    if (event->mimeData()->hasUrls()) {
        event->acceptProposedAction();
    }
}

void MainWindow::dropEvent(QDropEvent *event)
{
    const QList<QUrl> urls = event->mimeData()->urls();
    if (!urls.isEmpty()) {
        QString local = urls.first().toLocalFile();
        if (!local.isEmpty()) {
            loadFirmwareFile(local);
        }
    }
}

/* ============================================================================
 * Connection Management
 * ============================================================================ */
void MainWindow::onScanPorts()
{
    int transport = m_transportCombo->currentData().toInt();
    m_endpointCombo->clear();

    if (transport == 0) {
        stm32_serial_port_t ports[32];
        size_t n = stm32_enumerate_serial_ports(ports, 32);
        for (size_t i = 0; i < n; ++i) {
            QString label = QString::fromUtf8(ports[i].display_label);
            if (ports[i].is_omnipy) label = QStringLiteral("★ ") + label;
            m_endpointCombo->addItem(label, QString::fromUtf8(ports[i].device_path));
        }
        if (m_endpointCombo->count() == 0) {
#if defined(_WIN32) || defined(WIN32)
            m_endpointCombo->addItem(QStringLiteral("COM3"), QStringLiteral("COM3"));
#else
            m_endpointCombo->addItem(QStringLiteral("/dev/ttyACM0"), QStringLiteral("/dev/ttyACM0"));
#endif
        }
    } else if (transport == 3) {
        m_endpointCombo->addItem(QStringLiteral("127.0.0.1:15554 (Local Virtual Board / JLayer)"),
                                 QStringLiteral("127.0.0.1:15554"));
        m_endpointCombo->addItem(QStringLiteral("192.168.0.213:15554"), QStringLiteral("192.168.0.213:15554"));
    } else {
        m_endpointCombo->addItem(QStringLiteral("192.168.0.213:15555 (OmniPy Default)"),
                                 QStringLiteral("192.168.0.213:15555"));
        m_endpointCombo->addItem(QStringLiteral("127.0.0.1:15555 (QEMU / Local Emu)"),
                                 QStringLiteral("127.0.0.1:15555"));
        m_endpointCombo->addItem(QStringLiteral("192.168.4.1:15555 (OmniPy AP)"),
                                 QStringLiteral("192.168.4.1:15555"));
    }
}

void MainWindow::onTransportChanged(int)
{
    int transport = m_transportCombo->currentData().toInt();
    if (transport == 3) {
        int jIdx = m_backendCombo->findData(STM32_BACKEND_JLAYER);
        if (jIdx >= 0) m_backendCombo->setCurrentIndex(jIdx);
    }
    onScanPorts();
}

QString MainWindow::buildConnectUri() const
{
    QString raw = m_endpointCombo->currentText().trimmed();
    int idx = m_endpointCombo->currentIndex();
    if (idx >= 0 && m_endpointCombo->itemText(idx) == raw &&
        !m_endpointCombo->itemData(idx).toString().isEmpty()) {
        raw = m_endpointCombo->itemData(idx).toString();
    }
    if (raw.contains(QStringLiteral("://"))) return raw;

    int transport = m_transportCombo->currentData().toInt();
    if (transport == 0) {
        return QStringLiteral("serial://") + raw;
    } else if (transport == 1) {
        if (!raw.contains(QLatin1Char(':'))) raw += QStringLiteral(":15555");
        return QStringLiteral("zudp://") + raw;
    } else if (transport == 2) {
        if (!raw.contains(QLatin1Char(':'))) raw += QStringLiteral(":15555");
        return QStringLiteral("ztcp://") + raw;
    } else {
        if (!raw.contains(QLatin1Char(':'))) raw += QStringLiteral(":15554");
        return QStringLiteral("jlayer://") + raw;
    }
}

void MainWindow::connectUri(const QString &uri, int backend)
{
    if (uri.startsWith(QStringLiteral("jlayer://"), Qt::CaseInsensitive)) {
        m_transportCombo->setCurrentIndex(3);
    } else if (uri.startsWith(QStringLiteral("zudp://"), Qt::CaseInsensitive)) {
        m_transportCombo->setCurrentIndex(1);
    } else if (uri.startsWith(QStringLiteral("ztcp://"), Qt::CaseInsensitive)) {
        m_transportCombo->setCurrentIndex(2);
    } else if (uri.startsWith(QStringLiteral("serial://"), Qt::CaseInsensitive) ||
               uri.startsWith(QStringLiteral("/dev/")) ||
               uri.startsWith(QStringLiteral("COM"), Qt::CaseInsensitive)) {
        m_transportCombo->setCurrentIndex(0);
    }
    m_endpointCombo->setCurrentText(uri);
    int bIdx = m_backendCombo->findData(backend);
    if (bIdx >= 0) m_backendCombo->setCurrentIndex(bIdx);

    m_busy = true;
    setBadgeStyle(m_resultBadge, QStringLiteral("badgeRunning"), QStringLiteral("CONNECTING"));
    updateUiEnabledState();
    QMetaObject::invokeMethod(m_worker, "connectToBoard", Qt::QueuedConnection,
                              Q_ARG(QString, uri), Q_ARG(int, backend));
}

void MainWindow::onConnectToggle()
{
    if (m_connected) {
        m_autoDetectChk->setChecked(false);
        m_autoDetectTimer.stop();
        QMetaObject::invokeMethod(m_worker, "disconnectBoard", Qt::QueuedConnection);
    } else {
        QString uri = buildConnectUri();
        int backend = m_backendCombo->currentData().toInt();
        m_busy = true;
        setBadgeStyle(m_resultBadge, QStringLiteral("badgeRunning"), QStringLiteral("CONNECTING"));
        updateUiEnabledState();
        QMetaObject::invokeMethod(m_worker, "connectToBoard", Qt::QueuedConnection,
                                  Q_ARG(QString, uri), Q_ARG(int, backend));
    }
}

void MainWindow::setClockFreq(const QString &freqText)
{
    if (!freqText.trimmed().isEmpty()) {
        m_freqCombo->setCurrentText(freqText.trimmed());
    }
}

void MainWindow::setAutoProgram(bool enable, bool exitOnDone)
{
    m_autoProgramPending = enable;
    m_exitOnDone         = exitOnDone;
}

void MainWindow::setLogFilePath(const QString &logPath)
{
    m_logFilePath = logPath;
}

void MainWindow::onConnectionChanged(bool connected,
                                     const QString &uri,
                                     const QString &boardVer,
                                     const QString &transport,
                                     const QString &activeBackend)
{
    m_connected = connected;
    m_busy      = false;
    m_probing   = false;

    if (connected) {
        m_connectBtn->setText(QStringLiteral("Disconnect"));
        setBadgeStyle(m_connBadge, QStringLiteral("badgePass"),
                      QStringLiteral("Connected [%1] %2  |  FW: %3  |  Backend: %4")
                          .arg(transport, uri, boardVer, activeBackend));
        setBadgeStyle(m_resultBadge, QStringLiteral("badgeMuted"), QStringLiteral("READY"));
        statusBar()->showMessage(QStringLiteral("Connected to %1 (%2)").arg(uri, activeBackend));
        /* Automatically probe attached STM32 right after connecting */
        onDetectTarget();
    } else {
        m_autoDetectChk->setChecked(false);
        m_autoDetectTimer.stop();
        m_connectBtn->setText(QStringLiteral("Connect"));
        setBadgeStyle(m_connBadge, QStringLiteral("badgeMuted"), QStringLiteral("Status: Disconnected"));
        setBadgeStyle(m_targetBanner, QStringLiteral("bannerIdle"), QStringLiteral("STM32 TARGET: DISCONNECTED"));
        setBadgeStyle(m_resultBadge, QStringLiteral("badgeMuted"), QStringLiteral("IDLE"));
        m_valCore->setText(QStringLiteral("--"));
        m_valDpidr->setText(QStringLiteral("--"));
        m_valApIdr->setText(QStringLiteral("--"));
        m_valCpuid->setText(QStringLiteral("--"));
        m_valDbgmcu->setText(QStringLiteral("--"));
        m_valMemory->setText(QStringLiteral("--"));
        resetStepper();
        m_progressBar->setValue(0);
        m_progressBar->setFormat(QStringLiteral("IDLE — 0%"));
        statusBar()->showMessage(QStringLiteral("Disconnected"));
        if (m_autoProgramPending && m_exitOnDone) {
            m_autoProgramPending = false;
            m_exitCode = 1;
            QTimer::singleShot(150, qApp, &QApplication::quit);
        }
    }

    updateUiEnabledState();
}

/* ============================================================================
 * Firmware Loading
 * ============================================================================ */
bool MainWindow::parseHexOrDec(const QString &text, uint32_t *outVal)
{
    QString t = text.trimmed();
    bool ok = false;
    uint32_t v = 0;
    if (t.startsWith(QStringLiteral("0x"), Qt::CaseInsensitive)) {
        v = t.mid(2).toUInt(&ok, 16);
    } else {
        v = t.toUInt(&ok, 10);
    }
    if (ok && outVal) *outVal = v;
    return ok;
}

bool MainWindow::loadFirmwareFile(const QString &filePath)
{
    uint32_t baseAddr = 0x08000000U;
    parseHexOrDec(m_baseAddrEdit->text(), &baseAddr);

    omni_fw_image_t nextImg;
    std::memset(&nextImg, 0, sizeof(nextImg));
    char errBuf[256] = {0};

    QByteArray p8 = filePath.toUtf8();
    omni_status_t st = omni_fw_image_load_file(p8.constData(), baseAddr, &nextImg, errBuf, sizeof(errBuf));
    if (st != OMNI_OK) {
        QString err = QString::fromUtf8(errBuf[0] ? errBuf : omni_status_str(st));
        onLogReceived(STM32_LOG_ERROR, QStringLiteral("Failed to load '%1': %2").arg(filePath, err));
        m_fileSummaryLbl->setText(QStringLiteral("Load failed: %1").arg(err));
        return false;
    }

    if (m_hasImage) {
        omni_fw_image_free(&m_loadedImage);
    }
    m_loadedImage = nextImg;
    m_hasImage    = true;
    m_loadedPath  = filePath;

    QFileInfo fi(filePath);
    m_lastDir = fi.absolutePath();
    m_fileEdit->setText(filePath);

    if (m_vaultTagEdit->text().trimmed().isEmpty()) {
        QString base = fi.completeBaseName();
        base.replace(QLatin1Char(' '), QLatin1Char('_'));
        m_vaultTagEdit->setText(base.left(OMNI_VAULT_TAG_LEN - 1));
    }

    m_fileSummaryLbl->setText(
        QStringLiteral("Format: %1  |  Size: %2 (%3 B)  |  Segments: %4  |  Base: %5  |  CRC32: %6")
            .arg(QString::fromLatin1(m_loadedImage.format_name))
            .arg(fmtBytes(m_loadedImage.total_size))
            .arg(m_loadedImage.total_size)
            .arg(m_loadedImage.num_segments)
            .arg(fmtHex32(m_loadedImage.target_base_addr))
            .arg(fmtHex32(m_loadedImage.crc32)));

    populateSegmentsTable();
    onLogReceived(STM32_LOG_OK,
                  QStringLiteral("Loaded %1 '%2' (%3 B, %4 segment(s), Base=%5, CRC32=%6)")
                      .arg(QString::fromLatin1(m_loadedImage.format_name), fi.fileName())
                      .arg(m_loadedImage.total_size)
                      .arg(m_loadedImage.num_segments)
                      .arg(fmtHex32(m_loadedImage.target_base_addr))
                      .arg(fmtHex32(m_loadedImage.crc32)));
    updateUiEnabledState();
    return true;
}

void MainWindow::populateSegmentsTable()
{
    m_segTable->setRowCount(0);
    if (!m_hasImage) return;

    m_segTable->setRowCount(m_loadedImage.num_segments);
    for (int s = 0; s < m_loadedImage.num_segments; ++s) {
        const auto &seg = m_loadedImage.segs[s];
        m_segTable->setItem(s, 0, new QTableWidgetItem(QString::number(s + 1)));
        m_segTable->setItem(s, 1, new QTableWidgetItem(QString::fromLatin1(seg.name)));
        m_segTable->setItem(s, 2, new QTableWidgetItem(fmtHex32(seg.target_addr)));
        m_segTable->setItem(s, 3, new QTableWidgetItem(fmtBytes(seg.length)));
        m_segTable->setItem(s, 4, new QTableWidgetItem(fmtHex32(seg.crc32)));
    }
    m_segTable->resizeColumnsToContents();
}

void MainWindow::onBrowseFirmware()
{
    QString path = QFileDialog::getOpenFileName(
        this,
        QStringLiteral("Select STM32 Firmware File"),
        m_lastDir,
        QStringLiteral("STM32 Firmware (*.hex *.ihex *.bin *.elf *.srec *.s19 *.mot);;All Files (*)"));
    if (path.isEmpty()) return;
    m_vaultTagEdit->clear();
    loadFirmwareFile(path);
}

void MainWindow::onBaseAddrEdited()
{
    if (m_hasImage && std::strcmp(m_loadedImage.format_name, "BIN") == 0 && !m_loadedPath.isEmpty()) {
        loadFirmwareFile(m_loadedPath);
    }
}

/* ============================================================================
 * Options Builder
 * ============================================================================ */
uint32_t MainWindow::currentFreqHz() const
{
    QString txt = m_freqCombo->currentText().trimmed();
    int idx = m_freqCombo->currentIndex();
    if (idx >= 0 && m_freqCombo->itemText(idx) == txt && m_freqCombo->itemData(idx).isValid()) {
        return m_freqCombo->itemData(idx).toUInt();
    }
    uint32_t hz = OMNI_JP_DEFAULT_FREQ_HZ;
    QByteArray u8 = txt.toUtf8();
    stm32_parse_freq_hz(u8.constData(), &hz);
    return hz;
}

stm32_prog_options_t MainWindow::currentOptions() const
{
    stm32_prog_options_t opts;
    stm32_prog_default_options(&opts);
    opts.backend     = static_cast<stm32_backend_t>(m_backendCombo->currentData().toInt());
    opts.iface       = static_cast<stm32_iface_t>(m_ifaceCombo->currentData().toInt());
    opts.family      = static_cast<omni_jp_vendor_t>(m_familyCombo->currentData().toInt());
    opts.freq_hz     = currentFreqHz();
    parseHexOrDec(m_baseAddrEdit->text(), &opts.base_addr);
    opts.erase       = m_optEraseChk->isChecked();
    opts.verify      = m_optVerifyChk->isChecked();
    opts.reset_run   = m_optResetRunChk->isChecked();
    opts.use_srst    = m_srstChk->isChecked();
    opts.use_port_k8 = m_k8Chk->isChecked();
    opts.use_dma     = true;
    QByteArray tag8 = m_vaultTagEdit->text().trimmed().toUtf8();
    if (!tag8.isEmpty()) {
        std::strncpy(opts.vault_tag, tag8.constData(), OMNI_VAULT_TAG_LEN - 1);
    }
    return opts;
}

/* ============================================================================
 * Target Actions
 * ============================================================================ */
void MainWindow::onDetectTarget()
{
    if (!m_connected || m_busy || m_probing) return;
    m_probing = true;
    updateUiEnabledState();
    QMetaObject::invokeMethod(m_worker, "probeTarget", Qt::QueuedConnection,
                              Q_ARG(stm32_prog_options_t, currentOptions()));
}

void MainWindow::onAutoDetectToggled(bool checked)
{
    if (checked && m_connected) {
        m_autoDetectTimer.start();
        onDetectTarget();
    } else {
        m_autoDetectTimer.stop();
    }
}

void MainWindow::onAutoDetectTick()
{
    if (m_connected && !m_busy && !m_probing) {
        onDetectTarget();
    }
}

void MainWindow::onProbeFinished(bool ok, const stm32_target_info_t &info, const QString &err)
{
    m_probing = false;
    if (ok && info.attached) {
        QString name = QString::fromUtf8(info.target_name);
        setBadgeStyle(m_targetBanner, QStringLiteral("bannerAttached"),
                      QStringLiteral("ATTACHED (%1): %2  [%3 ms]")
                          .arg(QString::fromLatin1(stm32_iface_name(info.active_iface)), name)
                          .arg(info.elapsed_ms));
        m_valCore->setText(QString::fromUtf8(info.core_name));
        m_valDpidr->setText(fmtHex32(info.dpidr_or_idcode));
        m_valApIdr->setText(fmtHex32(info.ap_idr));
        m_valCpuid->setText(fmtHex32(info.cpuid));
        m_valDbgmcu->setText(QStringLiteral("%1 (0x%2)")
                                 .arg(fmtHex32(info.dbgmcu_idcode))
                                 .arg(QString::number(info.dev_id, 16).toUpper().rightJustified(3, QLatin1Char('0'))));
        m_valMemory->setText(QStringLiteral("%1 KB Flash / %2 KB RAM")
                                 .arg(info.flash_kb).arg(info.ram_kb));
    } else {
        setBadgeStyle(m_targetBanner, QStringLiteral("bannerDetached"),
                      QStringLiteral("NO STM32 TARGET DETECTED (%1)").arg(err));
        m_valCore->setText(QStringLiteral("--"));
        m_valDpidr->setText(QStringLiteral("--"));
        m_valApIdr->setText(QStringLiteral("--"));
        m_valCpuid->setText(QStringLiteral("--"));
        m_valDbgmcu->setText(QStringLiteral("--"));
        m_valMemory->setText(QStringLiteral("Check J4/J3 wiring & 3.3V power"));
    }
    updateUiEnabledState();

    if (m_autoProgramPending) {
        m_autoProgramPending = false;
        if (ok && info.attached && m_hasImage) {
            QTimer::singleShot(150, this, &MainWindow::onProgramClicked);
        } else if (m_exitOnDone) {
            m_exitCode = 2;
            QTimer::singleShot(150, qApp, &QApplication::quit);
        }
    }
}

void MainWindow::onProgramClicked()
{
    if (!m_connected || m_busy) return;
    if (!m_hasImage || m_loadedPath.isEmpty()) {
        QMessageBox::warning(this, QStringLiteral("No Firmware Loaded"),
                             QStringLiteral("Please select a .hex, .bin, .elf, or .srec firmware file first."));
        return;
    }

    m_busy = true;
    resetStepper();
    m_progressBar->setValue(0);
    m_progressBar->setFormat(QStringLiteral("STARTING — 0%"));
    setBadgeStyle(m_resultBadge, QStringLiteral("badgeRunning"), QStringLiteral("RUNNING"));
    m_statusLineLbl->setText(QStringLiteral("Starting STM32 programming..."));
    updateUiEnabledState();

    QMetaObject::invokeMethod(m_worker, "programFile", Qt::QueuedConnection,
                              Q_ARG(QString, m_loadedPath),
                              Q_ARG(stm32_prog_options_t, currentOptions()));
}

void MainWindow::onVerifyClicked()
{
    if (!m_connected || m_busy) return;
    if (!m_hasImage || m_loadedPath.isEmpty()) {
        QMessageBox::warning(this, QStringLiteral("No Firmware Loaded"),
                             QStringLiteral("Please load a firmware file to verify against STM32 flash."));
        return;
    }

    m_busy = true;
    resetStepper();
    m_progressBar->setValue(0);
    m_progressBar->setFormat(QStringLiteral("VERIFYING — 0%"));
    setBadgeStyle(m_resultBadge, QStringLiteral("badgeRunning"), QStringLiteral("VERIFYING"));
    updateUiEnabledState();

    QMetaObject::invokeMethod(m_worker, "verifyFile", Qt::QueuedConnection,
                              Q_ARG(QString, m_loadedPath),
                              Q_ARG(stm32_prog_options_t, currentOptions()));
}

void MainWindow::onEraseClicked()
{
    if (!m_connected || m_busy) return;

    QStringList choices = {
        QStringLiteral("Erase Loaded Firmware Range"),
        QStringLiteral("Erase 64 KB at Base Address"),
        QStringLiteral("Full Chip Mass Erase")
    };
    bool ok = false;
    QString pick = QInputDialog::getItem(this, QStringLiteral("Erase STM32 Flash"),
                                         QStringLiteral("Select erase mode:"), choices, 0, false, &ok);
    if (!ok) return;

    bool mass = (pick == choices[2]);
    uint32_t addr = 0x08000000U, len = 65536U;
    parseHexOrDec(m_baseAddrEdit->text(), &addr);
    if (pick == choices[0] && m_hasImage) {
        addr = m_loadedImage.target_base_addr;
        len  = m_loadedImage.total_size;
    }

    if (mass) {
        auto ans = QMessageBox::warning(
            this, QStringLiteral("Confirm Mass Erase"),
            QStringLiteral("Perform a FULL CHIP MASS ERASE on the connected STM32?"),
            QMessageBox::Yes | QMessageBox::No, QMessageBox::No);
        if (ans != QMessageBox::Yes) return;
    }

    m_busy = true;
    resetStepper();
    m_progressBar->setValue(0);
    setBadgeStyle(m_resultBadge, QStringLiteral("badgeRunning"), QStringLiteral("ERASING"));
    updateUiEnabledState();

    QMetaObject::invokeMethod(m_worker, "eraseTarget", Qt::QueuedConnection,
                              Q_ARG(quint32, addr),
                              Q_ARG(quint32, len),
                              Q_ARG(bool, mass),
                              Q_ARG(stm32_prog_options_t, currentOptions()));
}

void MainWindow::onReadPreviewClicked()
{
    if (!m_connected || m_busy) return;
    uint32_t addr = 0x08000000U;
    parseHexOrDec(m_baseAddrEdit->text(), &addr);
    if (m_hasImage) addr = m_loadedImage.target_base_addr;

    m_busy = true;
    m_progressBar->setValue(0);
    setBadgeStyle(m_resultBadge, QStringLiteral("badgeRunning"), QStringLiteral("READING"));
    updateUiEnabledState();

    QMetaObject::invokeMethod(m_worker, "readMemory", Qt::QueuedConnection,
                              Q_ARG(quint32, addr),
                              Q_ARG(quint32, 256U),
                              Q_ARG(QString, QString()),
                              Q_ARG(stm32_prog_options_t, currentOptions()));
}

void MainWindow::onDumpToFileClicked()
{
    if (!m_connected || m_busy) return;
    uint32_t addr = 0x08000000U;
    parseHexOrDec(m_baseAddrEdit->text(), &addr);

    bool ok = false;
    int kb = QInputDialog::getInt(this, QStringLiteral("Dump STM32 Flash to File"),
                                  QStringLiteral("Read size in KB (starting at %1):").arg(fmtHex32(addr)),
                                  64, 1, 2048, 16, &ok);
    if (!ok) return;

    QString savePath = QFileDialog::getSaveFileName(
        this, QStringLiteral("Save STM32 Flash Dump"),
        m_lastDir + QStringLiteral("/stm32_flash_dump.bin"),
        QStringLiteral("Binary Files (*.bin);;All Files (*)"));
    if (savePath.isEmpty()) return;

    m_busy = true;
    m_progressBar->setValue(0);
    setBadgeStyle(m_resultBadge, QStringLiteral("badgeRunning"), QStringLiteral("READING"));
    updateUiEnabledState();

    QMetaObject::invokeMethod(m_worker, "readMemory", Qt::QueuedConnection,
                              Q_ARG(quint32, addr),
                              Q_ARG(quint32, static_cast<quint32>(kb) * 1024U),
                              Q_ARG(QString, savePath),
                              Q_ARG(stm32_prog_options_t, currentOptions()));
}

void MainWindow::onResetClicked()
{
    if (!m_connected || m_busy) return;
    m_busy = true;
    setBadgeStyle(m_resultBadge, QStringLiteral("badgeRunning"), QStringLiteral("RESETTING"));
    updateUiEnabledState();

    QMetaObject::invokeMethod(m_worker, "resetTarget", Qt::QueuedConnection,
                              Q_ARG(bool, false),
                              Q_ARG(stm32_prog_options_t, currentOptions()));
}

void MainWindow::onAbortClicked()
{
    if (m_worker) {
        onLogReceived(STM32_LOG_WARN, QStringLiteral("Abort requested by user..."));
        m_worker->requestAbort();
    }
}

/* ============================================================================
 * Live Progress & Result Rendering
 * ============================================================================ */
static int phaseToStepIndex(stm32_phase_t p)
{
    switch (p) {
    case STM32_PHASE_PROBING:
    case STM32_PHASE_HALTING:     return 0;
    case STM32_PHASE_UPLOADING:   return 1;
    case STM32_PHASE_ERASING:     return 2;
    case STM32_PHASE_PROGRAMMING: return 3;
    case STM32_PHASE_VERIFYING:   return 4;
    case STM32_PHASE_RESETTING:   return 5;
    case STM32_PHASE_DONE:        return 6;
    default:                      return -1;
    }
}

void MainWindow::resetStepper()
{
    m_highestCompleted = STM32_PHASE_IDLE;
    QLabel *pills[] = { m_stepProbe, m_stepStage, m_stepErase, m_stepProgram, m_stepVerify, m_stepReset };
    for (QLabel *lbl : pills) {
        setBadgeStyle(lbl, QStringLiteral("stepPending"), lbl->text());
    }
}

void MainWindow::updateStepper(stm32_phase_t activePhase)
{
    QLabel *pills[] = { m_stepProbe, m_stepStage, m_stepErase, m_stepProgram, m_stepVerify, m_stepReset };
    int cur = phaseToStepIndex(activePhase);

    if (activePhase == STM32_PHASE_DONE) {
        for (QLabel *lbl : pills) {
            setBadgeStyle(lbl, QStringLiteral("stepDone"), lbl->text());
        }
        return;
    }
    if (activePhase == STM32_PHASE_ERROR || activePhase == STM32_PHASE_ABORTED) {
        int prev = phaseToStepIndex(m_highestCompleted);
        for (int i = 0; i < 6; ++i) {
            if (i < prev) setBadgeStyle(pills[i], QStringLiteral("stepDone"), pills[i]->text());
            else if (i == prev) setBadgeStyle(pills[i], QStringLiteral("stepError"), pills[i]->text());
            else setBadgeStyle(pills[i], QStringLiteral("stepPending"), pills[i]->text());
        }
        return;
    }
    if (cur >= 0) {
        m_highestCompleted = activePhase;
        for (int i = 0; i < 6; ++i) {
            if (i < cur) setBadgeStyle(pills[i], QStringLiteral("stepDone"), pills[i]->text());
            else if (i == cur) setBadgeStyle(pills[i], QStringLiteral("stepActive"), pills[i]->text());
            else setBadgeStyle(pills[i], QStringLiteral("stepPending"), pills[i]->text());
        }
    }
}

void MainWindow::onProgressUpdated(const stm32_progress_t &p)
{
    QString phaseStr = QString::fromLatin1(stm32_phase_name(p.phase));
    m_progressBar->setValue(static_cast<int>(p.overall_percent));
    m_progressBar->setFormat(QStringLiteral("%1 — %2%").arg(phaseStr).arg(p.overall_percent));

    m_stageBadge->setText(QStringLiteral("Stage: %1").arg(phaseStr));
    if (p.bytes_total > 0U) {
        m_bytesBadge->setText(QStringLiteral("Transferred: %1 / %2 (%3%)")
                                  .arg(fmtBytes(p.bytes_done), fmtBytes(p.bytes_total))
                                  .arg(p.phase_percent));
    } else {
        m_bytesBadge->setText(QStringLiteral("Transferred: --"));
    }
    if (p.speed_kbps > 0.05) {
        m_speedBadge->setText(QStringLiteral("Speed: %1 KB/s").arg(p.speed_kbps, 0, 'f', 1));
    } else {
        m_speedBadge->setText(QStringLiteral("Speed: -- KB/s"));
    }
    m_elapsedBadge->setText(QStringLiteral("Elapsed: %1 s").arg(p.elapsed_ms / 1000.0, 0, 'f', 2));

    if (p.status_text[0] != '\0') {
        m_statusLineLbl->setText(QString::fromUtf8(p.status_text));
    }

    updateStepper(p.phase);
}

void MainWindow::onOperationFinished(const QString &opName, bool ok, const stm32_op_result_t &res)
{
    m_busy = false;
    QString sum = QString::fromUtf8(res.summary);

    if (res.aborted) {
        setBadgeStyle(m_resultBadge, QStringLiteral("badgeWarn"), QStringLiteral("ABORTED"));
        m_progressBar->setFormat(QStringLiteral("ABORTED"));
        statusBar()->showMessage(QStringLiteral("%1 aborted").arg(opName), 6000);
    } else if (ok) {
        setBadgeStyle(m_resultBadge, QStringLiteral("badgePass"), QStringLiteral("PASS"));
        m_progressBar->setValue(100);
        m_progressBar->setFormat(QStringLiteral("%1 PASS (%2 ms)").arg(opName).arg(res.elapsed_ms));
        statusBar()->showMessage(sum, 6000);
    } else {
        setBadgeStyle(m_resultBadge, QStringLiteral("badgeFail"), QStringLiteral("FAIL"));
        m_progressBar->setFormat(QStringLiteral("%1 FAIL").arg(opName));
        statusBar()->showMessage(sum, 6000);
    }
    if (!sum.isEmpty()) m_statusLineLbl->setText(sum);
    updateUiEnabledState();

    if (m_exitOnDone) {
        m_exitCode = ok ? 0 : (res.aborted ? 130 : 3);
        if (!m_logFilePath.isEmpty()) {
            QFile f(m_logFilePath);
            if (f.open(QIODevice::WriteOnly | QIODevice::Text)) {
                QTextStream ts(&f);
                for (const auto &e : m_logEntries) {
                    QString lvl = QString::fromLatin1(stm32_log_level_str(static_cast<stm32_log_level_t>(e.level))).leftJustified(4);
                    ts << '[' << e.timestamp << "] [" << lvl << "] " << e.text << '\n';
                }
                f.close();
            }
        }
        QTimer::singleShot(1500, qApp, &QApplication::quit);
    }
}

void MainWindow::onMemReadFinished(bool ok, quint32 addr, const QByteArray &data,
                                   const QString &savePath, const stm32_op_result_t &res)
{
    m_busy = false;
    if (res.aborted) {
        setBadgeStyle(m_resultBadge, QStringLiteral("badgeWarn"), QStringLiteral("ABORTED"));
    } else if (ok) {
        setBadgeStyle(m_resultBadge, QStringLiteral("badgePass"), QStringLiteral("PASS"));
        m_progressBar->setValue(100);
        m_progressBar->setFormat(QStringLiteral("READ PASS (%1)").arg(fmtBytes(static_cast<uint32_t>(data.size()))));

        int previewLen = qMin(data.size(), 4096);
        QString out;
        if (!savePath.isEmpty()) {
            out += QStringLiteral("Saved %1 bytes to: %2\n").arg(data.size()).arg(savePath);
            if (data.size() > previewLen) {
                out += QStringLiteral("Showing first %1 bytes:\n\n").arg(previewLen);
            } else {
                out += QStringLiteral("\n");
            }
        }
        for (int off = 0; off < previewLen; off += 16) {
            out += fmtHex32(addr + static_cast<uint32_t>(off)) + QStringLiteral(": ");
            QString ascii;
            for (int c = 0; c < 16; ++c) {
                if (off + c < previewLen) {
                    unsigned char b = static_cast<unsigned char>(data[off + c]);
                    out += QStringLiteral("%1 ").arg(b, 2, 16, QLatin1Char('0')).toUpper();
                    ascii += (b >= 32 && b <= 126) ? QChar(b) : QLatin1Char('.');
                } else {
                    out += QStringLiteral("   ");
                }
                if (c == 7) out += QLatin1Char(' ');
            }
            out += QStringLiteral(" |%1|\n").arg(ascii);
        }
        m_hexDumpView->setPlainText(out);
        m_bottomTabs->setCurrentIndex(1);
    } else {
        setBadgeStyle(m_resultBadge, QStringLiteral("badgeFail"), QStringLiteral("FAIL"));
        m_hexDumpView->setPlainText(QStringLiteral("Memory read failed: %1").arg(QString::fromUtf8(res.summary)));
    }
    updateUiEnabledState();
}

/* ============================================================================
 * Structured Activity Log (Color-Coded, Filterable, Saveable)
 * ============================================================================ */
void MainWindow::renderLogEntry(const LogEntry &entry)
{
    int minLevel = m_logFilterCombo->currentData().toInt();
    if (entry.level < minLevel) return;

    const char *color = m_darkTheme ? "#cbd5e1" : "#334155";
    const char *tsCol = m_darkTheme ? "#64748b" : "#64748b";
    const char *txCol = m_darkTheme ? "#e2e8f0" : "#0f172a";
    switch (entry.level) {
    case STM32_LOG_DEBUG: color = m_darkTheme ? "#64748b" : "#64748b"; break;
    case STM32_LOG_INFO:  color = m_darkTheme ? "#38bdf8" : "#0284c7"; break;
    case STM32_LOG_OK:    color = m_darkTheme ? "#4ade80" : "#15803d"; break;
    case STM32_LOG_WARN:  color = m_darkTheme ? "#facc15" : "#b45309"; break;
    case STM32_LOG_ERROR: color = m_darkTheme ? "#f87171" : "#dc2626"; break;
    default: break;
    }

    QString lvlStr = QString::fromLatin1(stm32_log_level_str(static_cast<stm32_log_level_t>(entry.level))).leftJustified(4);
    QString html = QStringLiteral("<span style='color:%1;'>[%2]</span> "
                                  "<span style='color:%3;font-weight:bold;'>[%4]</span> "
                                  "<span style='color:%5;'>%6</span>")
                       .arg(QString::fromLatin1(tsCol), entry.timestamp,
                            QString::fromLatin1(color), htmlEscape(lvlStr),
                            QString::fromLatin1(txCol), htmlEscape(entry.text));
    m_logView->appendHtml(html);

    if (m_autoScrollChk->isChecked()) {
        if (QScrollBar *sb = m_logView->verticalScrollBar()) {
            sb->setValue(sb->maximum());
        }
    }
}

void MainWindow::rebuildLogView()
{
    m_logView->clear();
    for (const auto &e : m_logEntries) {
        renderLogEntry(e);
    }
}

void MainWindow::onLogReceived(int level, const QString &message)
{
    LogEntry entry;
    entry.timestamp = QDateTime::currentDateTime().toString(QStringLiteral("HH:mm:ss.zzz"));
    entry.level     = level;
    entry.text      = message;
    if (m_logEntries.size() >= 3000) {
        m_logEntries.removeFirst();
    }
    m_logEntries.push_back(entry);
    renderLogEntry(entry);
}

void MainWindow::onLogFilterChanged(int)
{
    rebuildLogView();
}

void MainWindow::onSaveLog()
{
    QString path = QFileDialog::getSaveFileName(
        this, QStringLiteral("Save Programmer Log"),
        m_lastDir + QStringLiteral("/stm32_programmer.log"),
        QStringLiteral("Log Files (*.log *.txt);;All Files (*)"));
    if (path.isEmpty()) return;

    QFile f(path);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Text)) {
        QMessageBox::warning(this, QStringLiteral("Save Failed"), f.errorString());
        return;
    }
    QTextStream ts(&f);
    for (const auto &e : m_logEntries) {
        QString lvl = QString::fromLatin1(stm32_log_level_str(static_cast<stm32_log_level_t>(e.level))).leftJustified(4);
        ts << '[' << e.timestamp << "] [" << lvl << "] " << e.text << '\n';
    }
    f.close();
    statusBar()->showMessage(QStringLiteral("Saved log to %1").arg(path), 4000);
}

void MainWindow::onCopyLog()
{
    QString plain;
    for (const auto &e : m_logEntries) {
        QString lvl = QString::fromLatin1(stm32_log_level_str(static_cast<stm32_log_level_t>(e.level))).leftJustified(4);
        plain += QStringLiteral("[%1] [%2] %3\n").arg(e.timestamp, lvl, e.text);
    }
    if (QClipboard *cb = QApplication::clipboard()) {
        cb->setText(plain);
    }
    statusBar()->showMessage(QStringLiteral("Copied %1 log lines to clipboard").arg(m_logEntries.size()), 3000);
}

void MainWindow::onClearLog()
{
    m_logEntries.clear();
    m_logView->clear();
}

/* ============================================================================
 * UI Enabled State
 * ============================================================================ */
void MainWindow::updateUiEnabledState()
{
    bool idleConn = m_connected && !m_busy;

    m_transportCombo->setEnabled(!m_connected && !m_busy);
    m_endpointCombo->setEnabled(!m_connected && !m_busy);
    m_scanPortsBtn->setEnabled(!m_connected && !m_busy);
    m_backendCombo->setEnabled(!m_connected && !m_busy);
    m_connectBtn->setEnabled(!m_busy || m_connected);

    m_detectBtn->setEnabled(idleConn && !m_probing);
    m_autoDetectChk->setEnabled(m_connected);

    m_programBtn->setEnabled(idleConn && m_hasImage);
    m_verifyBtn->setEnabled(idleConn && m_hasImage);
    m_eraseBtn->setEnabled(idleConn);
    m_read256Btn->setEnabled(idleConn);
    m_dumpFileBtn->setEnabled(idleConn);
    m_resetBtn->setEnabled(idleConn);
    m_abortBtn->setEnabled(m_connected && m_busy);
}
