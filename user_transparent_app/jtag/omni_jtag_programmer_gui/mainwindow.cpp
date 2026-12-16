#if defined(_WIN32) || defined(WIN32)
  #ifndef _CRT_SECURE_NO_WARNINGS
    #define _CRT_SECURE_NO_WARNINGS
  #endif
  #ifndef WIN32_LEAN_AND_MEAN
    #define WIN32_LEAN_AND_MEAN
  #endif
  #ifndef NOMINMAX
    #define NOMINMAX
  #endif
#elif defined(__linux__) || defined(LINUX) || defined(__unix__) || defined(__APPLE__)
  /* Linux / POSIX sysfs & /dev serial enumeration */
#else
  #error "Unsupported platform: define WIN32 or LINUX"
#endif

#include "mainwindow.hpp"

#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QGridLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QProgressBar>
#include <QPushButton>
#include <QSettings>
#include <QSplitter>
#include <QStatusBar>
#include <QTabWidget>
#include <QTableWidget>
#include <QVBoxLayout>
#include <algorithm>
#include <cstring>

#if defined(_WIN32) || defined(WIN32)
  #include <windows.h>
#endif

static const struct {
    const char *label;
    uint32_t    hz;
} kFreqPresets[] = {
    { "10 kHz (10000 Hz)",     10000U   },
    { "50 kHz (50000 Hz)",     50000U   },
    { "100 kHz (100000 Hz)",   100000U  },
    { "250 kHz (250000 Hz)",   250000U  },
    { "500 kHz (500000 Hz)",   500000U  },
    { "1 MHz (1000000 Hz)",    1000000U },
    { "2 MHz (2000000 Hz)",    2000000U },
    { "4 MHz (4000000 Hz)",    4000000U },
};

static QString fmtHex32(uint32_t v)
{
    return QStringLiteral("0x%1").arg(QString::number(v, 16).toUpper().rightJustified(8, QLatin1Char('0')));
}

static QString fmtSize(uint32_t bytes)
{
    if (bytes >= 1024U * 1024U) {
        return QStringLiteral("%1 MB").arg(bytes / (1024.0 * 1024.0), 0, 'f', 2);
    }
    if (bytes >= 1024U) {
        return QStringLiteral("%1 KB").arg(bytes / 1024.0, 0, 'f', 1);
    }
    return QStringLiteral("%1 B").arg(bytes);
}

#if defined(__linux__) || defined(LINUX) || defined(__unix__) || defined(__APPLE__)
static QString readSysfsTrim(const QString &path)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly | QIODevice::Text)) {
        return QString();
    }
    return QString::fromLatin1(f.readAll()).trimmed();
}
#endif

static void populateVendorCombo(QComboBox *cb)
{
    cb->addItem(QStringLiteral("Auto-Detect Target"),        OMNI_JP_VENDOR_AUTO);
    cb->addItem(QStringLiteral("STM32F4xx (Cortex-M4)"),     OMNI_JP_VENDOR_STM32F4);
    cb->addItem(QStringLiteral("STM32F1xx (Cortex-M3)"),     OMNI_JP_VENDOR_STM32F1);
    cb->addItem(QStringLiteral("Nordic nRF52 (Cortex-M4F)"), OMNI_JP_VENDOR_NRF52);
    cb->addItem(QStringLiteral("Generic Cortex-M (MEM-AP)"), OMNI_JP_VENDOR_CORTEXM_RAM);
    cb->addItem(QStringLiteral("RISC-V (Debug 0.13 JTAG)"),  OMNI_JP_VENDOR_RISCV_SBA);
    cb->addItem(QStringLiteral("Generic IEEE 1149.1 JTAG"),  OMNI_JP_VENDOR_GENERIC_JTAG);
}

static void populateIfaceCombo(QComboBox *cb)
{
    cb->addItem(QStringLiteral("SWD (2/3-wire ARM)"),     OMNI_JP_IFACE_SWD);
    cb->addItem(QStringLiteral("JTAG (4/5-wire 1149.1)"), OMNI_JP_IFACE_JTAG);
}

static void populateFreqCombo(QComboBox *cb)
{
    cb->setEditable(true);
    for (const auto &p : kFreqPresets) {
        cb->addItem(QString::fromLatin1(p.label), QVariant::fromValue<quint32>(p.hz));
    }
    cb->setCurrentIndex(4); /* Default 500 kHz */
}

MainWindow::MainWindow(QWidget *parent)
    : QMainWindow(parent)
{
    std::memset(&m_vaultInfo, 0, sizeof(m_vaultInfo));
    std::memset(&m_loadedImage, 0, sizeof(m_loadedImage));

    setupUi();
    {
        QSettings s;
        m_darkTheme = s.value(QStringLiteral("darkTheme"), false).toBool();
    }
    applyStyles();

    m_worker = new ProgrammerWorker();
    m_worker->moveToThread(&m_workerThread);
    connect(&m_workerThread, &QThread::finished, m_worker, &QObject::deleteLater);

    connect(m_worker, &ProgrammerWorker::connectionChanged, this, &MainWindow::onConnectionChanged);
    connect(m_worker, &ProgrammerWorker::vaultRefreshed,    this, &MainWindow::onVaultRefreshed);
    connect(m_worker, &ProgrammerWorker::uploadProgress,    this, &MainWindow::onUploadProgress);
    connect(m_worker, &ProgrammerWorker::uploadFinished,    this, &MainWindow::onUploadFinished);
    connect(m_worker, &ProgrammerWorker::vaultOpFinished,   this, &MainWindow::onVaultOpFinished);
    connect(m_worker, &ProgrammerWorker::probeFinished,     this, &MainWindow::onProbeFinished);
    connect(m_worker, &ProgrammerWorker::jobProgress,       this, &MainWindow::onJobProgress);
    connect(m_worker, &ProgrammerWorker::jobFinished,       this, &MainWindow::onJobFinished);
    connect(m_worker, &ProgrammerWorker::targetOpFinished,  this, &MainWindow::onTargetOpFinished);
    connect(m_worker, &ProgrammerWorker::memReadFinished,   this, &MainWindow::onMemReadFinished);
    connect(m_worker, &ProgrammerWorker::logMessage,        this, &MainWindow::appendLog);

    m_workerThread.start();

    m_autoDetectTimer.setInterval(1500);
    connect(&m_autoDetectTimer, &QTimer::timeout, this, &MainWindow::onAutoDetectTick);

    onScanUsbPorts();
    updateUiEnabledState();

#if defined(_WIN32) || defined(WIN32)
    appendLog(QStringLiteral("INFO"),
              QStringLiteral("OmniPy Mass JTAG/SWD Programmer ready. Connect via USB-CDC (COM*) or Wi-Fi Z-UDP/Z-TCP (:15555)."));
#elif defined(__linux__) || defined(LINUX) || defined(__unix__) || defined(__APPLE__)
    appendLog(QStringLiteral("INFO"),
              QStringLiteral("OmniPy Mass JTAG/SWD Programmer ready. Connect via USB-CDC (/dev/ttyACM*) or Wi-Fi Z-UDP/Z-TCP (:15555)."));
#endif
}

MainWindow::~MainWindow()
{
    m_autoDetectTimer.stop();
    if (m_worker) {
        m_worker->requestAbort();
        QMetaObject::invokeMethod(m_worker, "disconnectBoard", Qt::BlockingQueuedConnection);
    }
    m_workerThread.quit();
    m_workerThread.wait(3000);
    if (m_hasLoadedImage) {
        omni_fw_image_free(&m_loadedImage);
        m_hasLoadedImage = false;
    }
}

void MainWindow::setupUi()
{
    setWindowTitle(QStringLiteral("OmniPy JTAG / SWD Mass Programmer & W25Q128 SPI Flash Vault"));
    resize(1380, 880);

    auto *central = new QWidget(this);
    auto *rootLay = new QVBoxLayout(central);
    rootLay->setContentsMargins(8, 8, 8, 8);
    rootLay->setSpacing(6);

    /* =====================================================================
     * 1. Top Connection & Vault Capacity Bar
     * ===================================================================== */
    auto *connBox = new QGroupBox(QStringLiteral("OmniPy Programmer Board Connection"));
    auto *connLay = new QVBoxLayout(connBox);
    connLay->setContentsMargins(8, 6, 8, 6);
    connLay->setSpacing(6);

    auto *connRow1 = new QHBoxLayout();
    m_transportCombo = new QComboBox();
    m_transportCombo->addItem(QStringLiteral("USB Serial (CDC)"), 0);
    m_transportCombo->addItem(QStringLiteral("Wi-Fi / Emu Z-UDP (:15555)"), 1);
    m_transportCombo->addItem(QStringLiteral("Wi-Fi / Emu Z-TCP (:15555)"), 2);
    m_transportCombo->setMinimumWidth(195);

    m_endpointCombo = new QComboBox();
    m_endpointCombo->setEditable(true);
    m_endpointCombo->setMinimumWidth(300);
    m_endpointCombo->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);

    m_scanUsbBtn = new QPushButton(QStringLiteral("Scan USB"));
    m_connectBtn = new QPushButton(QStringLiteral("Connect"));
    m_connectBtn->setMinimumWidth(115);
    m_connectBtn->setObjectName(QStringLiteral("primaryBtn"));
    m_themeBtn = new QPushButton(QStringLiteral("Dark Theme"));
    m_themeBtn->setToolTip(QStringLiteral("Switch between Light and Dark application themes"));

    connRow1->addWidget(new QLabel(QStringLiteral("Transport:")));
    connRow1->addWidget(m_transportCombo);
    connRow1->addWidget(new QLabel(QStringLiteral("Port / Host:")));
    connRow1->addWidget(m_endpointCombo, 1);
    connRow1->addWidget(m_scanUsbBtn);
    connRow1->addWidget(m_connectBtn);
    connRow1->addWidget(m_themeBtn);

    auto *connRow2 = new QHBoxLayout();
    m_boardInfoLabel = new QLabel(QStringLiteral("Board: Disconnected"));
    m_boardInfoLabel->setObjectName(QStringLiteral("badgeMuted"));
    m_jedecLabel = new QLabel(QStringLiteral("W25Q128 SPI3: --"));
    m_jedecLabel->setObjectName(QStringLiteral("badgeMuted"));
    m_vaultCapBar = new QProgressBar();
    m_vaultCapBar->setRange(0, 100);
    m_vaultCapBar->setValue(0);
    m_vaultCapBar->setFormat(QStringLiteral("SPI Vault: -- / 12.75 MB"));
    m_vaultCapBar->setMinimumWidth(260);

    connRow2->addWidget(m_boardInfoLabel, 2);
    connRow2->addWidget(m_jedecLabel, 1);
    connRow2->addWidget(m_vaultCapBar, 1);

    connLay->addLayout(connRow1);
    connLay->addLayout(connRow2);
    rootLay->addWidget(connBox);

    /* =====================================================================
     * 2. Main Split Area (Left: SPI Flash Vault | Right: Target Programmer)
     * ===================================================================== */
    auto *mainVSplit = new QSplitter(Qt::Vertical);
    auto *topHSplit  = new QSplitter(Qt::Horizontal);

    /* ---------- LEFT: W25Q128 SPI3 Flash Image Vault ---------- */
    auto *leftWidget = new QWidget();
    auto *leftLay    = new QVBoxLayout(leftWidget);
    leftLay->setContentsMargins(0, 0, 4, 0);
    leftLay->setSpacing(6);

    auto *vaultBox = new QGroupBox(QStringLiteral("1. On-Board 16 MB W25Q128 SPI Flash Image Vault (0x90240000..0x90EFFFFF)"));
    auto *vaultLay = new QVBoxLayout(vaultBox);

    m_vaultTable = new QTableWidget(0, 9);
    m_vaultTable->setHorizontalHeaderLabels({
        QStringLiteral("Slot"), QStringLiteral("SW2"), QStringLiteral("Tag"),
        QStringLiteral("Vendor"), QStringLiteral("Iface"), QStringLiteral("Size"),
        QStringLiteral("Segs"), QStringLiteral("SPI Addr Ptr"), QStringLiteral("CRC32")
    });
    m_vaultTable->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_vaultTable->setSelectionMode(QAbstractItemView::SingleSelection);
    m_vaultTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_vaultTable->verticalHeader()->setVisible(false);
    m_vaultTable->horizontalHeader()->setStretchLastSection(true);
    m_vaultTable->setAlternatingRowColors(true);
    m_vaultTable->setMinimumHeight(165);
    vaultLay->addWidget(m_vaultTable);

    auto *vaultBtnRow = new QHBoxLayout();
    m_vaultRefreshBtn = new QPushButton(QStringLiteral("Refresh"));
    m_vaultVerifyBtn  = new QPushButton(QStringLiteral("Verify SPI CRC32"));
    m_vaultDefaultBtn = new QPushButton(QStringLiteral("Set SW2 Default ★"));
    m_vaultDeleteBtn  = new QPushButton(QStringLiteral("Delete Tag"));
    m_vaultFormatBtn  = new QPushButton(QStringLiteral("Format Vault"));
    m_vaultFormatBtn->setObjectName(QStringLiteral("dangerBtn"));
    vaultBtnRow->addWidget(m_vaultRefreshBtn);
    vaultBtnRow->addWidget(m_vaultVerifyBtn);
    vaultBtnRow->addWidget(m_vaultDefaultBtn);
    vaultBtnRow->addWidget(m_vaultDeleteBtn);
    vaultBtnRow->addStretch();
    vaultBtnRow->addWidget(m_vaultFormatBtn);
    vaultLay->addLayout(vaultBtnRow);
    leftLay->addWidget(vaultBox, 3);

    /* Load & Save HEX / BIN / ELF / SREC to SPI Flash */
    auto *uploadBox = new QGroupBox(QStringLiteral("2. Load Large Firmware (.hex / .bin / .elf / .srec) & Save to SPI Flash"));
    auto *uploadLay = new QVBoxLayout(uploadBox);

    auto *fileRow = new QHBoxLayout();
    m_filePathEdit = new QLineEdit();
    m_filePathEdit->setPlaceholderText(QStringLiteral("Select .hex, .bin, .elf, or .srec firmware file..."));
    m_filePathEdit->setReadOnly(true);
    m_browseFileBtn = new QPushButton(QStringLiteral("Browse File..."));
    fileRow->addWidget(m_filePathEdit, 1);
    fileRow->addWidget(m_browseFileBtn);
    uploadLay->addLayout(fileRow);

    m_fileSummaryLabel = new QLabel(QStringLiteral("No firmware file loaded."));
    m_fileSummaryLabel->setObjectName(QStringLiteral("subtleLabel"));
    uploadLay->addWidget(m_fileSummaryLabel);

    m_loadedSegTable = new QTableWidget(0, 5);
    m_loadedSegTable->setHorizontalHeaderLabels({
        QStringLiteral("#"), QStringLiteral("Segment"), QStringLiteral("Target Addr"),
        QStringLiteral("Size"), QStringLiteral("CRC32")
    });
    m_loadedSegTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_loadedSegTable->verticalHeader()->setVisible(false);
    m_loadedSegTable->horizontalHeader()->setStretchLastSection(true);
    m_loadedSegTable->setMaximumHeight(115);
    uploadLay->addWidget(m_loadedSegTable);

    auto *metaGrid = new QGridLayout();
    m_tagNameEdit = new QLineEdit();
    m_tagNameEdit->setMaxLength(OMNI_VAULT_TAG_LEN - 1);
    m_tagNameEdit->setPlaceholderText(QStringLiteral("e.g. prod_stm32f4_v2"));
    m_binBaseEdit = new QLineEdit(QStringLiteral("0x08000000"));
    m_binBaseEdit->setMaximumWidth(130);

    m_uploadVendorCombo = new QComboBox();
    populateVendorCombo(m_uploadVendorCombo);
    m_uploadIfaceCombo = new QComboBox();
    populateIfaceCombo(m_uploadIfaceCombo);
    m_uploadFreqCombo = new QComboBox();
    populateFreqCombo(m_uploadFreqCombo);
    m_uploadDefaultChk = new QCheckBox(QStringLiteral("Set as Standalone SW2 Default"));

    metaGrid->addWidget(new QLabel(QStringLiteral("Tag Name:")),      0, 0);
    metaGrid->addWidget(m_tagNameEdit,                                0, 1);
    metaGrid->addWidget(new QLabel(QStringLiteral("BIN Base Addr:")), 0, 2);
    metaGrid->addWidget(m_binBaseEdit,                                0, 3);
    metaGrid->addWidget(new QLabel(QStringLiteral("Target Vendor:")), 1, 0);
    metaGrid->addWidget(m_uploadVendorCombo,                          1, 1);
    metaGrid->addWidget(new QLabel(QStringLiteral("Interface:")),     1, 2);
    metaGrid->addWidget(m_uploadIfaceCombo,                           1, 3);
    metaGrid->addWidget(new QLabel(QStringLiteral("Default Freq:")),  2, 0);
    metaGrid->addWidget(m_uploadFreqCombo,                            2, 1);
    metaGrid->addWidget(m_uploadDefaultChk,                           2, 2, 1, 2);
    uploadLay->addLayout(metaGrid);

    auto *saveRow = new QHBoxLayout();
    m_saveVaultBtn = new QPushButton(QStringLiteral("Save Image to OmniPy SPI Flash"));
    m_saveVaultBtn->setObjectName(QStringLiteral("primaryBtn"));
    m_uploadProgBar = new QProgressBar();
    m_uploadProgBar->setRange(0, 100);
    m_uploadProgBar->setValue(0);
    m_uploadProgBar->setFormat(QStringLiteral("Idle"));
    saveRow->addWidget(m_saveVaultBtn);
    saveRow->addWidget(m_uploadProgBar, 1);
    uploadLay->addLayout(saveRow);

    leftLay->addWidget(uploadBox, 3);
    topHSplit->addWidget(leftWidget);

    /* ---------- RIGHT: External Target Probe & Mass Programmer ---------- */
    auto *rightWidget = new QWidget();
    auto *rightLay    = new QVBoxLayout(rightWidget);
    rightLay->setContentsMargins(4, 0, 0, 0);
    rightLay->setSpacing(6);

    /* Target Settings & Attachment Detection */
    auto *probeBox = new QGroupBox(QStringLiteral("3. External Target Interface & Attachment Detection (Wiegand Port J4 / J3)"));
    auto *probeLay = new QVBoxLayout(probeBox);

    auto *cfgGrid = new QGridLayout();
    m_ifaceCombo  = new QComboBox();
    populateIfaceCombo(m_ifaceCombo);
    m_vendorCombo = new QComboBox();
    populateVendorCombo(m_vendorCombo);
    m_freqCombo   = new QComboBox();
    populateFreqCombo(m_freqCombo);

    m_probeBtn = new QPushButton(QStringLiteral("Detect Attached Target"));
    m_probeBtn->setObjectName(QStringLiteral("primaryBtn"));
    m_autoDetectChk = new QCheckBox(QStringLiteral("Auto-Detect (1.5s)"));

    cfgGrid->addWidget(new QLabel(QStringLiteral("Interface:")), 0, 0);
    cfgGrid->addWidget(m_ifaceCombo,                             0, 1);
    cfgGrid->addWidget(new QLabel(QStringLiteral("Vendor:")),    0, 2);
    cfgGrid->addWidget(m_vendorCombo,                            0, 3);
    cfgGrid->addWidget(new QLabel(QStringLiteral("Clock Freq:")),1, 0);
    cfgGrid->addWidget(m_freqCombo,                              1, 1);
    cfgGrid->addWidget(m_probeBtn,                               1, 2);
    cfgGrid->addWidget(m_autoDetectChk,                          1, 3);
    probeLay->addLayout(cfgGrid);

    m_targetBanner = new QLabel(QStringLiteral("TARGET STATUS: NOT PROBED"));
    m_targetBanner->setAlignment(Qt::AlignCenter);
    m_targetBanner->setObjectName(QStringLiteral("bannerIdle"));
    m_targetBanner->setMinimumHeight(34);
    probeLay->addWidget(m_targetBanner);

    m_targetDetails = new QLabel(QStringLiteral("DPIDR/IDCODE: --   |   AP_IDR: --   |   CPUID: --   |   Flash/RAM: --"));
    m_targetDetails->setObjectName(QStringLiteral("monoLabel"));
    probeLay->addWidget(m_targetDetails);

    rightLay->addWidget(probeBox);

    /* Programming Source Tabs: Saved Vault Segments vs Raw SPI Address Pointer */
    m_sourceTabs = new QTabWidget();

    auto *tabVault = new QWidget();
    auto *tvLay    = new QVBoxLayout(tabVault);
    auto *tvTop    = new QHBoxLayout();
    m_selVaultTagLabel = new QLabel(QStringLiteral("Selected Vault Image: (click a row in Vault table)"));
    m_segAllBtn  = new QPushButton(QStringLiteral("Select All"));
    m_segNoneBtn = new QPushButton(QStringLiteral("Select None"));
    m_copyPtrBtn = new QPushButton(QStringLiteral("Use as Raw SPI Ptr ->"));
    tvTop->addWidget(m_selVaultTagLabel, 1);
    tvTop->addWidget(m_segAllBtn);
    tvTop->addWidget(m_segNoneBtn);
    tvTop->addWidget(m_copyPtrBtn);
    tvLay->addLayout(tvTop);

    m_vaultSegTable = new QTableWidget(0, 6);
    m_vaultSegTable->setHorizontalHeaderLabels({
        QStringLiteral("Flash"), QStringLiteral("Name"), QStringLiteral("Target Addr"),
        QStringLiteral("SPI Offset"), QStringLiteral("Size"), QStringLiteral("CRC32")
    });
    m_vaultSegTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_vaultSegTable->verticalHeader()->setVisible(false);
    m_vaultSegTable->horizontalHeader()->setStretchLastSection(true);
    m_vaultSegTable->setMinimumHeight(130);
    tvLay->addWidget(m_vaultSegTable);
    m_sourceTabs->addTab(tabVault, QStringLiteral("Saved Vault Tag & Segments"));

    auto *tabRaw = new QWidget();
    auto *rawForm = new QFormLayout(tabRaw);
    m_rawSpiAddrEdit    = new QLineEdit(QStringLiteral("0x90240000"));
    m_rawLengthEdit     = new QLineEdit(QStringLiteral("4096"));
    m_rawTargetAddrEdit = new QLineEdit(QStringLiteral("0x08000000"));
    rawForm->addRow(QStringLiteral("W25Q128 SPI Flash Addr Ptr:"), m_rawSpiAddrEdit);
    rawForm->addRow(QStringLiteral("Length (bytes or 0x hex):"),   m_rawLengthEdit);
    rawForm->addRow(QStringLiteral("External Target Flash Addr:"), m_rawTargetAddrEdit);
    rawForm->addRow(new QLabel(QStringLiteral("Directly streams bytes from saved W25Q128 SPI3 Flash pointer (0x90000000..0x90FFFFFF) into external target.")));
    m_sourceTabs->addTab(tabRaw, QStringLiteral("Raw SPI Flash Address Pointer"));

    rightLay->addWidget(m_sourceTabs, 3);

    /* Action Controls + Progress */
    auto *progBox = new QGroupBox(QStringLiteral("4. In-Firmware JTAG / SWD Target Programming & Mass Production"));
    auto *progLay = new QVBoxLayout(progBox);

    auto *optRow = new QHBoxLayout();
    m_optEraseChk    = new QCheckBox(QStringLiteral("Erase Target"));
    m_optVerifyChk   = new QCheckBox(QStringLiteral("Verify CRC32"));
    m_optResetRunChk = new QCheckBox(QStringLiteral("Reset && Run"));
    m_optSrstChk     = new QCheckBox(QStringLiteral("Pulse nSRST (PA3)"));
    m_optEraseChk->setChecked(true);
    m_optVerifyChk->setChecked(true);
    m_optResetRunChk->setChecked(true);
    optRow->addWidget(m_optEraseChk);
    optRow->addWidget(m_optVerifyChk);
    optRow->addWidget(m_optResetRunChk);
    optRow->addWidget(m_optSrstChk);
    optRow->addStretch();
    progLay->addLayout(optRow);

    auto *actRow = new QHBoxLayout();
    m_programBtn = new QPushButton(QStringLiteral("PROGRAM TARGET"));
    m_programBtn->setObjectName(QStringLiteral("programBtn"));
    m_programBtn->setMinimumHeight(38);
    m_verifyBtn  = new QPushButton(QStringLiteral("Verify Only"));
    m_eraseBtn   = new QPushButton(QStringLiteral("Erase Range"));
    m_resetBtn   = new QPushButton(QStringLiteral("Reset Target"));
    m_readMemBtn = new QPushButton(QStringLiteral("Read 256B Mem"));
    m_abortBtn   = new QPushButton(QStringLiteral("ABORT"));
    m_abortBtn->setObjectName(QStringLiteral("dangerBtn"));
    actRow->addWidget(m_programBtn, 2);
    actRow->addWidget(m_verifyBtn);
    actRow->addWidget(m_eraseBtn);
    actRow->addWidget(m_resetBtn);
    actRow->addWidget(m_readMemBtn);
    actRow->addWidget(m_abortBtn);
    progLay->addLayout(actRow);

    m_jobProgBar = new QProgressBar();
    m_jobProgBar->setRange(0, 100);
    m_jobProgBar->setValue(0);
    m_jobProgBar->setFormat(QStringLiteral("IDLE"));
    progLay->addWidget(m_jobProgBar);

    m_jobStatusLabel = new QLabel(QStringLiteral("Ready."));
    m_jobStatusLabel->setObjectName(QStringLiteral("monoLabel"));
    progLay->addWidget(m_jobStatusLabel);

    /* Mass Production Counter Strip */
    auto *prodRow = new QHBoxLayout();
    m_prodPassLabel  = new QLabel(QStringLiteral("PASS: 0"));
    m_prodPassLabel->setObjectName(QStringLiteral("badgePass"));
    m_prodFailLabel  = new QLabel(QStringLiteral("FAIL: 0"));
    m_prodFailLabel->setObjectName(QStringLiteral("badgeFail"));
    m_prodCycleLabel = new QLabel(QStringLiteral("Last Cycle: -- ms"));
    m_prodCycleLabel->setObjectName(QStringLiteral("badgeMuted"));
    m_autoProgAttachChk = new QCheckBox(QStringLiteral("Auto-Program on New Target Attach"));
    m_prodResetBtn = new QPushButton(QStringLiteral("Reset Counters"));
    prodRow->addWidget(m_prodPassLabel);
    prodRow->addWidget(m_prodFailLabel);
    prodRow->addWidget(m_prodCycleLabel);
    prodRow->addSpacing(12);
    prodRow->addWidget(m_autoProgAttachChk);
    prodRow->addStretch();
    prodRow->addWidget(m_prodResetBtn);
    progLay->addLayout(prodRow);

    rightLay->addWidget(progBox, 2);
    topHSplit->addWidget(rightWidget);
    topHSplit->setStretchFactor(0, 5);
    topHSplit->setStretchFactor(1, 6);

    mainVSplit->addWidget(topHSplit);

    /* =====================================================================
     * 3. Bottom Panel: Activity Log | Target Mem Hex Dump | Wiring Reference
     * ===================================================================== */
    m_bottomTabs = new QTabWidget();

    auto *logTab = new QWidget();
    auto *logLay = new QVBoxLayout(logTab);
    logLay->setContentsMargins(4, 4, 4, 4);
    m_logView = new QPlainTextEdit();
    m_logView->setReadOnly(true);
    m_logView->setMaximumBlockCount(1000);
    m_logView->setObjectName(QStringLiteral("monoBox"));
    logLay->addWidget(m_logView);
    auto *clearLogBtn = new QPushButton(QStringLiteral("Clear Log"));
    clearLogBtn->setMaximumWidth(100);
    connect(clearLogBtn, &QPushButton::clicked, m_logView, &QPlainTextEdit::clear);
    logLay->addWidget(clearLogBtn, 0, Qt::AlignRight);
    m_bottomTabs->addTab(logTab, QStringLiteral("Activity Log"));

    m_memDumpView = new QPlainTextEdit();
    m_memDumpView->setReadOnly(true);
    m_memDumpView->setObjectName(QStringLiteral("monoBox"));
    m_memDumpView->setPlainText(QStringLiteral("Click 'Read 256B Mem' to inspect external target flash/RAM contents."));
    m_bottomTabs->addTab(m_memDumpView, QStringLiteral("Target Memory Hex Dump"));

    auto *wiringView = new QPlainTextEdit();
    wiringView->setReadOnly(true);
    wiringView->setObjectName(QStringLiteral("monoBox"));
    wiringView->setPlainText(QStringLiteral(
        "OmniPy Gen3 External JTAG / SWD Programmer Wiring (50-ohm Protected Wiegand Port J4 / J3)\n"
        "===========================================================================================\n"
        "  OmniPy Pin        STM32F429 Pin    ARM SWD (2/3-wire)    IEEE 1149.1 JTAG (4/5-wire)\n"
        "  ----------------  ---------------  --------------------  ----------------------------\n"
        "  J4.2  (GND)       VSS              GND                   GND\n"
        "  J4.3  (WD0)       PE10             SWCLK                 TCK\n"
        "  J4.4  (WD1)       PE9              SWDIO (bidi)          TMS\n"
        "  J3.1  (RED)       PE8              (unused)              TDI\n"
        "  J3.2  (GRN)       PE7              (unused)              TDO\n"
        "  J3.3  (YEL)       PA3              nSRST (open-drain)    nSRST (open-drain)\n"
        "\n"
        "Standalone Offline Mass-Production Mode:\n"
        "  1. Mark any saved W25Q128 SPI Flash Vault image as 'SW2 Default ★'.\n"
        "  2. Disconnect PC! Attach external target to J4/J3 and hold OmniPy SW2 for ~0.6 sec.\n"
        "  3. LED2..LED5 chase during programming; LED5 + 1 beep = PASS, LED1 + 2 beeps = FAIL.\n"
        "  Note: Do NOT wire external targets to K8 (K8.6 is OmniPy NRST, K8.4 is SPI3_SCK).\n"));
    m_bottomTabs->addTab(wiringView, QStringLiteral("J4/J3 Wiring & Standalone SW2 Help"));

    mainVSplit->addWidget(m_bottomTabs);
    mainVSplit->setStretchFactor(0, 4);
    mainVSplit->setStretchFactor(1, 1);

    rootLay->addWidget(mainVSplit, 1);
    setCentralWidget(central);
    statusBar()->showMessage(QStringLiteral("Disconnected"));

    QMenu *viewMenu = menuBar()->addMenu(QStringLiteral("&View"));
    QAction *actLight = viewMenu->addAction(QStringLiteral("&Light Theme"));
    QAction *actDark  = viewMenu->addAction(QStringLiteral("&Dark Theme"));
    connect(actLight, &QAction::triggered, this, [this]() { applyTheme(false); });
    connect(actDark,  &QAction::triggered, this, [this]() { applyTheme(true); });

    /* Wire up UI signals */
    connect(m_transportCombo, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, &MainWindow::onTransportChanged);
    connect(m_scanUsbBtn,      &QPushButton::clicked, this, &MainWindow::onScanUsbPorts);
    connect(m_connectBtn,      &QPushButton::clicked, this, &MainWindow::onConnectToggle);
    connect(m_themeBtn,        &QPushButton::clicked, this, &MainWindow::onToggleTheme);

    connect(m_vaultTable,      &QTableWidget::itemSelectionChanged, this, &MainWindow::onVaultSelectionChanged);
    connect(m_vaultRefreshBtn, &QPushButton::clicked, this, [this]() {
        QMetaObject::invokeMethod(m_worker, "refreshVault", Qt::QueuedConnection);
    });
    connect(m_vaultVerifyBtn,  &QPushButton::clicked, this, &MainWindow::onVerifySelectedSlot);
    connect(m_vaultDefaultBtn, &QPushButton::clicked, this, &MainWindow::onSetDefaultSelectedSlot);
    connect(m_vaultDeleteBtn,  &QPushButton::clicked, this, &MainWindow::onDeleteSelectedSlot);
    connect(m_vaultFormatBtn,  &QPushButton::clicked, this, &MainWindow::onFormatVault);

    connect(m_browseFileBtn,   &QPushButton::clicked, this, &MainWindow::onBrowseFirmware);
    connect(m_binBaseEdit,     &QLineEdit::editingFinished, this, &MainWindow::onBinBaseAddrEdited);
    connect(m_saveVaultBtn,    &QPushButton::clicked, this, &MainWindow::onSaveToSpiFlash);

    connect(m_probeBtn,        &QPushButton::clicked, this, &MainWindow::onProbeTarget);
    connect(m_autoDetectChk,   &QCheckBox::toggled,   this, &MainWindow::onAutoDetectToggled);
    connect(m_segAllBtn,       &QPushButton::clicked, this, &MainWindow::onSelectAllSegments);
    connect(m_segNoneBtn,      &QPushButton::clicked, this, &MainWindow::onSelectNoSegments);
    connect(m_copyPtrBtn,      &QPushButton::clicked, this, &MainWindow::onCopyVaultPtrToRawTab);

    connect(m_programBtn,      &QPushButton::clicked, this, &MainWindow::onProgramTarget);
    connect(m_verifyBtn,       &QPushButton::clicked, this, &MainWindow::onVerifyTarget);
    connect(m_eraseBtn,        &QPushButton::clicked, this, &MainWindow::onEraseTarget);
    connect(m_resetBtn,        &QPushButton::clicked, this, &MainWindow::onResetTarget);
    connect(m_readMemBtn,      &QPushButton::clicked, this, &MainWindow::onReadTargetMem);
    connect(m_abortBtn,        &QPushButton::clicked, this, &MainWindow::onAbortJob);
    connect(m_prodResetBtn,    &QPushButton::clicked, this, &MainWindow::onResetProdCounters);
}

void MainWindow::onToggleTheme()
{
    applyTheme(!m_darkTheme);
}

void MainWindow::applyTheme(bool dark)
{
    m_darkTheme = dark;
    QSettings s;
    s.setValue(QStringLiteral("darkTheme"), dark);
    applyStyles();
}

void MainWindow::applyStyles()
{
    if (m_themeBtn) {
        m_themeBtn->setText(m_darkTheme ? QStringLiteral("Light Theme") : QStringLiteral("Dark Theme"));
    }

    if (m_darkTheme) {
        setStyleSheet(QStringLiteral(
            "QMainWindow { background: #141923; color: #e2e8f0; }"
            "QWidget { color: #e2e8f0; font-size: 12px; }"
            "QMenuBar { background: #0f141d; color: #e2e8f0; border-bottom: 1px solid #2b3648; }"
            "QMenuBar::item:selected { background: #1d4ed8; color: #ffffff; }"
            "QMenu { background: #1e293b; color: #e2e8f0; border: 1px solid #334155; }"
            "QMenu::item:selected { background: #2563eb; color: #ffffff; }"
            "QGroupBox { border: 1px solid #2b3648; border-radius: 6px; margin-top: 10px; padding-top: 6px; font-weight: bold; color: #93c5fd; }"
            "QGroupBox::title { subcontrol-origin: margin; left: 10px; padding: 0 4px; }"
            "QLineEdit, QComboBox, QTableWidget, QPlainTextEdit { background: #0f141d; border: 1px solid #2e3b50; border-radius: 4px; padding: 3px 6px; color: #f1f5f9; }"
            "QComboBox QAbstractItemView { background: #0f141d; color: #f1f5f9; selection-background-color: #2563eb; }"
            "QTableWidget { alternate-background-color: #161e2b; gridline-color: #233044; }"
            "QHeaderView::section { background: #1e293b; color: #cbd5e1; padding: 4px; border: 1px solid #2e3b50; font-weight: bold; }"
            "QPushButton { background: #243247; border: 1px solid #3a4d6a; border-radius: 4px; padding: 5px 10px; color: #f8fafc; font-weight: bold; }"
            "QPushButton:hover { background: #2f425e; }"
            "QPushButton:disabled { background: #1a212e; color: #64748b; border-color: #253042; }"
            "QPushButton#primaryBtn { background: #1d4ed8; border-color: #3b82f6; color: #ffffff; }"
            "QPushButton#primaryBtn:hover { background: #2563eb; }"
            "QPushButton#programBtn { background: #15803d; border-color: #22c55e; color: #ffffff; font-size: 13px; }"
            "QPushButton#programBtn:hover { background: #16a34a; }"
            "QPushButton#dangerBtn { background: #991b1b; border-color: #ef4444; color: #ffffff; }"
            "QPushButton#dangerBtn:hover { background: #b91c1c; }"
            "QProgressBar { border: 1px solid #2e3b50; border-radius: 4px; text-align: center; background: #0f141d; height: 20px; color: #f8fafc; }"
            "QProgressBar::chunk { background: #2563eb; border-radius: 3px; }"
            "QTabWidget::pane { border: 1px solid #2b3648; background: #141923; }"
            "QTabBar::tab { background: #1e293b; color: #cbd5e1; padding: 6px 12px; border: 1px solid #2b3648; border-bottom: none; border-top-left-radius: 4px; border-top-right-radius: 4px; }"
            "QTabBar::tab:selected { background: #2563eb; color: #ffffff; font-weight: bold; }"
            "QLabel#bannerIdle { background: #1e293b; border: 1px solid #475569; border-radius: 5px; color: #cbd5e1; font-weight: bold; font-size: 13px; padding: 4px; }"
            "QLabel#bannerAttached { background: #14532d; border: 2px solid #22c55e; border-radius: 5px; color: #dcfce7; font-weight: bold; font-size: 13px; padding: 4px; }"
            "QLabel#bannerDetached { background: #7f1d1d; border: 2px solid #ef4444; border-radius: 5px; color: #fee2e2; font-weight: bold; font-size: 13px; padding: 4px; }"
            "QLabel#badgePass { background: #14532d; color: #86efac; border: 1px solid #22c55e; border-radius: 4px; padding: 3px 10px; font-weight: bold; }"
            "QLabel#badgeFail { background: #7f1d1d; color: #fca5a5; border: 1px solid #ef4444; border-radius: 4px; padding: 3px 10px; font-weight: bold; }"
            "QLabel#badgeMuted { background: #1e293b; color: #cbd5e1; border: 1px solid #334155; border-radius: 4px; padding: 3px 8px; }"
            "QLabel#monoLabel { font-family: monospace; color: #cbd5e1; }"
            "QLabel#subtleLabel { color: #94a3b8; }"
            "QPlainTextEdit#monoBox { font-family: monospace; font-size: 11px; }"
            "QStatusBar { background: #0f141d; color: #cbd5e1; border-top: 1px solid #2b3648; }"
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
            "QGroupBox::title { subcontrol-origin: margin; left: 10px; padding: 0 4px; }"
            "QLineEdit, QComboBox, QTableWidget, QPlainTextEdit { background: #ffffff; border: 1px solid #94a3b8; border-radius: 4px; padding: 3px 6px; color: #0f172a; }"
            "QComboBox QAbstractItemView { background: #ffffff; color: #0f172a; selection-background-color: #2563eb; selection-color: #ffffff; }"
            "QTableWidget { alternate-background-color: #f8fafc; gridline-color: #e2e8f0; }"
            "QHeaderView::section { background: #e2e8f0; color: #1e293b; padding: 4px; border: 1px solid #cbd5e1; font-weight: bold; }"
            "QPushButton { background: #e2e8f0; border: 1px solid #94a3b8; border-radius: 4px; padding: 5px 10px; color: #0f172a; font-weight: bold; }"
            "QPushButton:hover { background: #cbd5e1; }"
            "QPushButton:disabled { background: #f1f5f9; color: #94a3b8; border-color: #cbd5e1; }"
            "QPushButton#primaryBtn { background: #2563eb; border-color: #1d4ed8; color: #ffffff; }"
            "QPushButton#primaryBtn:hover { background: #1d4ed8; }"
            "QPushButton#programBtn { background: #16a34a; border-color: #15803d; color: #ffffff; font-size: 13px; }"
            "QPushButton#programBtn:hover { background: #15803d; }"
            "QPushButton#dangerBtn { background: #dc2626; border-color: #b91c1c; color: #ffffff; }"
            "QPushButton#dangerBtn:hover { background: #b91c1c; }"
            "QProgressBar { border: 1px solid #94a3b8; border-radius: 4px; text-align: center; background: #e2e8f0; height: 20px; color: #0f172a; }"
            "QProgressBar::chunk { background: #2563eb; border-radius: 3px; }"
            "QTabWidget::pane { border: 1px solid #cbd5e1; background: #ffffff; }"
            "QTabBar::tab { background: #e2e8f0; color: #334155; padding: 6px 12px; border: 1px solid #cbd5e1; border-bottom: none; border-top-left-radius: 4px; border-top-right-radius: 4px; }"
            "QTabBar::tab:selected { background: #2563eb; color: #ffffff; font-weight: bold; }"
            "QLabel#bannerIdle { background: #e2e8f0; border: 1px solid #94a3b8; border-radius: 5px; color: #334155; font-weight: bold; font-size: 13px; padding: 4px; }"
            "QLabel#bannerAttached { background: #dcfce7; border: 2px solid #16a34a; border-radius: 5px; color: #14532d; font-weight: bold; font-size: 13px; padding: 4px; }"
            "QLabel#bannerDetached { background: #fee2e2; border: 2px solid #dc2626; border-radius: 5px; color: #7f1d1d; font-weight: bold; font-size: 13px; padding: 4px; }"
            "QLabel#badgePass { background: #dcfce7; color: #166534; border: 1px solid #22c55e; border-radius: 4px; padding: 3px 10px; font-weight: bold; }"
            "QLabel#badgeFail { background: #fee2e2; color: #991b1b; border: 1px solid #ef4444; border-radius: 4px; padding: 3px 10px; font-weight: bold; }"
            "QLabel#badgeMuted { background: #e2e8f0; color: #334155; border: 1px solid #cbd5e1; border-radius: 4px; padding: 3px 8px; }"
            "QLabel#monoLabel { font-family: monospace; color: #0f172a; }"
            "QLabel#subtleLabel { color: #475569; }"
            "QPlainTextEdit#monoBox { font-family: monospace; font-size: 11px; }"
            "QStatusBar { background: #e2e8f0; color: #334155; border-top: 1px solid #cbd5e1; }"
        ));
    }
}

void MainWindow::onScanUsbPorts()
{
    int transport = m_transportCombo->currentData().toInt();
    m_endpointCombo->clear();

    if (transport == 0) {
#if defined(_WIN32) || defined(WIN32)
        QVector<int> comNums;
        QByteArray devBuf(65536, '\0');
        DWORD nChars = ::QueryDosDeviceA(nullptr, devBuf.data(), static_cast<DWORD>(devBuf.size()));
        if (nChars > 0) {
            const char *p = devBuf.constData();
            const char *end = p + nChars;
            while (p < end && *p != '\0') {
                const QString name = QString::fromLatin1(p);
                if (name.startsWith(QStringLiteral("COM"), Qt::CaseInsensitive)) {
                    bool ok = false;
                    int num = name.mid(3).toInt(&ok);
                    if (ok && num > 0 && !comNums.contains(num)) {
                        comNums.append(num);
                    }
                }
                p += std::strlen(p) + 1;
            }
        }
        std::sort(comNums.begin(), comNums.end());
        for (int num : comNums) {
            QString portName = QStringLiteral("COM%1").arg(num);
            m_endpointCombo->addItem(portName, portName);
        }
        if (m_endpointCombo->count() == 0) {
            m_endpointCombo->addItem(QStringLiteral("COM3"), QStringLiteral("COM3"));
        }
#elif defined(__linux__) || defined(LINUX) || defined(__unix__) || defined(__APPLE__)
        QDir devDir(QStringLiteral("/dev"));
        QStringList entries = devDir.entryList(
            { QStringLiteral("ttyACM*"), QStringLiteral("ttyUSB*") },
            QDir::System | QDir::Readable | QDir::Writable,
            QDir::Name);

        int omnipyIdx = -1;
        for (const QString &name : entries) {
            QString devPath = QStringLiteral("/dev/") + name;
            QString sysDev = QStringLiteral("/sys/class/tty/%1/device").arg(name);
            QString vid = readSysfsTrim(sysDev + QStringLiteral("/../idVendor")).toLower();
            QString pid = readSysfsTrim(sysDev + QStringLiteral("/../idProduct")).toLower();
            QString prod = readSysfsTrim(sysDev + QStringLiteral("/../product"));

            bool isOmniPy = (vid == QStringLiteral("2429") && pid == QStringLiteral("0041"));
            QString label = devPath;
            if (isOmniPy) {
                label = QStringLiteral("★ OmniPy USB-CDC (%1) [2429:0041]").arg(devPath);
                if (omnipyIdx < 0) omnipyIdx = m_endpointCombo->count();
            } else if (!vid.isEmpty()) {
                label = QStringLiteral("%1 [%2:%3 %4]").arg(devPath, vid, pid, prod);
            }
            m_endpointCombo->addItem(label, devPath);
        }

        if (m_endpointCombo->count() == 0) {
            m_endpointCombo->addItem(QStringLiteral("/dev/ttyACM0"), QStringLiteral("/dev/ttyACM0"));
        } else if (omnipyIdx >= 0) {
            m_endpointCombo->setCurrentIndex(omnipyIdx);
        }
#endif
    } else {
        m_endpointCombo->addItem(QStringLiteral("127.0.0.1:15555 (QEMU / Local Emu)"), QStringLiteral("127.0.0.1:15555"));
        m_endpointCombo->addItem(QStringLiteral("192.168.4.1:15555 (OmniPy AP)"),      QStringLiteral("192.168.4.1:15555"));
        m_endpointCombo->addItem(QStringLiteral("192.168.1.100:15555"),                QStringLiteral("192.168.1.100:15555"));
    }
}

void MainWindow::onTransportChanged(int)
{
    onScanUsbPorts();
}

QString MainWindow::buildConnectUri() const
{
    QString raw = m_endpointCombo->currentText().trimmed();
    int idx = m_endpointCombo->currentIndex();
    if (idx >= 0 && m_endpointCombo->itemText(idx) == raw && !m_endpointCombo->itemData(idx).toString().isEmpty()) {
        raw = m_endpointCombo->itemData(idx).toString();
    }

    if (raw.contains(QStringLiteral("://"))) {
        return raw;
    }

    int transport = m_transportCombo->currentData().toInt();
    if (transport == 0) {
        return QStringLiteral("serial://") + raw;
    } else if (transport == 1) {
        if (!raw.contains(QLatin1Char(':'))) raw += QStringLiteral(":15555");
        return QStringLiteral("zudp://") + raw;
    } else {
        if (!raw.contains(QLatin1Char(':'))) raw += QStringLiteral(":15555");
        return QStringLiteral("ztcp://") + raw;
    }
}

void MainWindow::connectUri(const QString &uri)
{
    if (uri.startsWith(QStringLiteral("zudp://"))) {
        m_transportCombo->setCurrentIndex(1);
    } else if (uri.startsWith(QStringLiteral("ztcp://"))) {
        m_transportCombo->setCurrentIndex(2);
    } else if (uri.startsWith(QStringLiteral("serial://"), Qt::CaseInsensitive) ||
               uri.startsWith(QStringLiteral("uart://"), Qt::CaseInsensitive) ||
               uri.startsWith(QStringLiteral("/dev/")) ||
               uri.startsWith(QStringLiteral("COM"), Qt::CaseInsensitive) ||
               uri.startsWith(QStringLiteral("\\\\.\\COM"), Qt::CaseInsensitive)) {
        m_transportCombo->setCurrentIndex(0);
    }
    m_endpointCombo->setCurrentText(uri);
    m_busy = true;
    updateUiEnabledState();
    QMetaObject::invokeMethod(m_worker, "connectToBoard", Qt::QueuedConnection, Q_ARG(QString, uri));
}

void MainWindow::onConnectToggle()
{
    if (m_connected) {
        m_autoDetectChk->setChecked(false);
        m_autoDetectTimer.stop();
        QMetaObject::invokeMethod(m_worker, "disconnectBoard", Qt::QueuedConnection);
    } else {
        QString uri = buildConnectUri();
        m_busy = true;
        updateUiEnabledState();
        QMetaObject::invokeMethod(m_worker, "connectToBoard", Qt::QueuedConnection, Q_ARG(QString, uri));
    }
}

void MainWindow::onConnectionChanged(bool connected, const QString &uri, const QString &boardVer, const QString &proto)
{
    m_connected = connected;
    m_busy = false;
    m_probing = false;

    if (connected) {
        m_connectBtn->setText(QStringLiteral("Disconnect"));
        m_boardInfoLabel->setText(QStringLiteral("Connected [%1] %2 — %3").arg(proto, uri, boardVer));
        statusBar()->showMessage(QStringLiteral("Connected to %1 (%2)").arg(uri, proto));
    } else {
        m_autoDetectChk->setChecked(false);
        m_autoDetectTimer.stop();
        m_connectBtn->setText(QStringLiteral("Connect"));
        m_boardInfoLabel->setText(QStringLiteral("Board: Disconnected"));
        m_jedecLabel->setText(QStringLiteral("W25Q128 SPI3: --"));
        m_vaultCapBar->setValue(0);
        m_vaultCapBar->setFormat(QStringLiteral("SPI Vault: -- / 12.75 MB"));
        m_vaultEntries.clear();
        m_vaultTable->setRowCount(0);
        populateVaultSegmentsTable(nullptr);
        m_targetBanner->setText(QStringLiteral("TARGET STATUS: DISCONNECTED"));
        m_targetBanner->setObjectName(QStringLiteral("bannerIdle"));
        m_targetBanner->style()->unpolish(m_targetBanner);
        m_targetBanner->style()->polish(m_targetBanner);
        statusBar()->showMessage(QStringLiteral("Disconnected"));
    }

    updateUiEnabledState();
}

void MainWindow::onVaultRefreshed(bool ok, const omni_vault_info_t &info,
                                  const QVector<omni_vault_entry_t> &entries, const QString &err)
{
    m_vaultInfo = info;
    m_vaultEntries = entries;

    if (!ok) {
        m_jedecLabel->setText(QStringLiteral("W25Q128 SPI3: ERROR (%1)").arg(err));
        m_vaultTable->setRowCount(0);
        populateVaultSegmentsTable(nullptr);
        updateUiEnabledState();
        return;
    }

    m_jedecLabel->setText(
        QStringLiteral("W25Q128 JEDEC: 0x%1 (%2/%3 slots)")
            .arg(QString::number(info.jedec_id, 16).toUpper().rightJustified(6, QLatin1Char('0')))
            .arg(info.slot_count)
            .arg(OMNI_VAULT_MAX_SLOTS));

    int pct = (info.pool_total_bytes > 0)
                  ? static_cast<int>((100ULL * info.pool_used_bytes) / info.pool_total_bytes)
                  : 0;
    m_vaultCapBar->setValue(pct);
    m_vaultCapBar->setFormat(
        QStringLiteral("SPI Vault: %1 / %2 (%3% used)")
            .arg(fmtSize(info.pool_used_bytes), fmtSize(info.pool_total_bytes))
            .arg(pct));

    int prevSlot = -1;
    if (const auto *cur = selectedVaultEntry()) {
        prevSlot = cur->slot_index;
    }

    m_vaultTable->setRowCount(entries.size());
    int selectRow = -1;
    for (int i = 0; i < entries.size(); ++i) {
        const auto &e = entries[i];
        bool isDef = (e.flags & OMNI_VAULT_FLAG_DEFAULT_BTN) != 0;
        m_vaultTable->setItem(i, 0, new QTableWidgetItem(QString::number(e.slot_index)));
        m_vaultTable->setItem(i, 1, new QTableWidgetItem(isDef ? QStringLiteral("★") : QString()));
        m_vaultTable->setItem(i, 2, new QTableWidgetItem(QString::fromLatin1(e.tag)));
        m_vaultTable->setItem(i, 3, new QTableWidgetItem(QString::fromLatin1(omni_jp_vendor_name(e.vendor_id))));
        m_vaultTable->setItem(i, 4, new QTableWidgetItem(QString::fromLatin1(omni_jp_iface_name(e.iface))));
        m_vaultTable->setItem(i, 5, new QTableWidgetItem(fmtSize(e.total_size)));
        m_vaultTable->setItem(i, 6, new QTableWidgetItem(QString::number(e.num_segments)));
        m_vaultTable->setItem(i, 7, new QTableWidgetItem(fmtHex32(e.spi_addr)));
        m_vaultTable->setItem(i, 8, new QTableWidgetItem(fmtHex32(e.crc32)));
        if (e.slot_index == prevSlot) {
            selectRow = i;
        }
    }
    m_vaultTable->resizeColumnsToContents();
    if (selectRow >= 0) {
        m_vaultTable->selectRow(selectRow);
    } else if (!entries.isEmpty()) {
        m_vaultTable->selectRow(0);
    } else {
        populateVaultSegmentsTable(nullptr);
    }
    updateUiEnabledState();
}

const omni_vault_entry_t *MainWindow::selectedVaultEntry() const
{
    int row = m_vaultTable->currentRow();
    if (row < 0 || row >= m_vaultEntries.size()) {
        return nullptr;
    }
    return &m_vaultEntries[row];
}

void MainWindow::onVaultSelectionChanged()
{
    const auto *e = selectedVaultEntry();
    populateVaultSegmentsTable(e);
    updateUiEnabledState();
}

void MainWindow::populateVaultSegmentsTable(const omni_vault_entry_t *entry)
{
    m_vaultSegTable->setRowCount(0);
    if (!entry) {
        m_selVaultTagLabel->setText(QStringLiteral("Selected Vault Image: (none)"));
        return;
    }

    m_selVaultTagLabel->setText(
        QStringLiteral("Tag: '%1'  |  Slot %2  |  SPI Ptr %3  |  %4  |  CRC %5")
            .arg(QString::fromLatin1(entry->tag))
            .arg(entry->slot_index)
            .arg(fmtHex32(entry->spi_addr))
            .arg(fmtSize(entry->total_size))
            .arg(fmtHex32(entry->crc32)));

    m_vaultSegTable->setRowCount(entry->num_segments);
    for (int s = 0; s < entry->num_segments; ++s) {
        const auto &seg = entry->segs[s];
        auto *chkItem = new QTableWidgetItem(QStringLiteral("#%1").arg(s));
        chkItem->setFlags(Qt::ItemIsEnabled | Qt::ItemIsUserCheckable | Qt::ItemIsSelectable);
        chkItem->setCheckState(Qt::Checked);
        m_vaultSegTable->setItem(s, 0, chkItem);
        m_vaultSegTable->setItem(s, 1, new QTableWidgetItem(QString::fromLatin1(seg.name)));
        m_vaultSegTable->setItem(s, 2, new QTableWidgetItem(fmtHex32(seg.target_addr)));
        m_vaultSegTable->setItem(s, 3, new QTableWidgetItem(fmtHex32(entry->spi_addr + seg.data_offset)));
        m_vaultSegTable->setItem(s, 4, new QTableWidgetItem(fmtSize(seg.length)));
        m_vaultSegTable->setItem(s, 5, new QTableWidgetItem(fmtHex32(seg.crc32)));
    }
    m_vaultSegTable->resizeColumnsToContents();
}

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
    uint32_t binBase = 0x08000000U;
    parseHexOrDec(m_binBaseEdit->text(), &binBase);

    omni_fw_image_t nextImg;
    std::memset(&nextImg, 0, sizeof(nextImg));
    char errBuf[256];
    std::memset(errBuf, 0, sizeof(errBuf));

    QByteArray pathU8 = filePath.toUtf8();
    omni_status_t st = omni_fw_image_load_file(pathU8.constData(), binBase, &nextImg, errBuf, sizeof(errBuf));
    if (st != OMNI_OK) {
        QString err = QString::fromLatin1(errBuf[0] ? errBuf : omni_status_str(st));
        appendLog(QStringLiteral("ERR"), QStringLiteral("Failed to load '%1': %2").arg(filePath, err));
        m_fileSummaryLabel->setText(QStringLiteral("Load failed: %1").arg(err));
        return false;
    }

    if (m_hasLoadedImage) {
        omni_fw_image_free(&m_loadedImage);
    }
    m_loadedImage = nextImg;
    m_hasLoadedImage = true;
    m_loadedFilePath = filePath;
    m_filePathEdit->setText(filePath);

    QFileInfo fi(filePath);
    if (m_tagNameEdit->text().trimmed().isEmpty()) {
        QString base = fi.completeBaseName();
        base.replace(QLatin1Char(' '), QLatin1Char('_'));
        m_tagNameEdit->setText(base.left(OMNI_VAULT_TAG_LEN - 1));
    }

    m_fileSummaryLabel->setText(
        QStringLiteral("Format: %1  |  Total: %2 (%3 bytes)  |  Segments: %4  |  Base: %5  |  CRC32: %6")
            .arg(QString::fromLatin1(m_loadedImage.format_name))
            .arg(fmtSize(m_loadedImage.total_size))
            .arg(m_loadedImage.total_size)
            .arg(m_loadedImage.num_segments)
            .arg(fmtHex32(m_loadedImage.target_base_addr))
            .arg(fmtHex32(m_loadedImage.crc32)));

    populateLoadedSegmentsTable();
    appendLog(QStringLiteral("OK"),
              QStringLiteral("Loaded %1 '%2' (%3 B, %4 segment(s), CRC32=%5)")
                  .arg(QString::fromLatin1(m_loadedImage.format_name),
                       fi.fileName())
                  .arg(m_loadedImage.total_size)
                  .arg(m_loadedImage.num_segments)
                  .arg(fmtHex32(m_loadedImage.crc32)));
    updateUiEnabledState();
    return true;
}

void MainWindow::populateLoadedSegmentsTable()
{
    m_loadedSegTable->setRowCount(0);
    if (!m_hasLoadedImage) return;

    m_loadedSegTable->setRowCount(m_loadedImage.num_segments);
    for (int s = 0; s < m_loadedImage.num_segments; ++s) {
        const auto &seg = m_loadedImage.segs[s];
        m_loadedSegTable->setItem(s, 0, new QTableWidgetItem(QString::number(s)));
        m_loadedSegTable->setItem(s, 1, new QTableWidgetItem(QString::fromLatin1(seg.name)));
        m_loadedSegTable->setItem(s, 2, new QTableWidgetItem(fmtHex32(seg.target_addr)));
        m_loadedSegTable->setItem(s, 3, new QTableWidgetItem(fmtSize(seg.length)));
        m_loadedSegTable->setItem(s, 4, new QTableWidgetItem(fmtHex32(seg.crc32)));
    }
    m_loadedSegTable->resizeColumnsToContents();
}

void MainWindow::onBrowseFirmware()
{
    QString path = QFileDialog::getOpenFileName(
        this,
        QStringLiteral("Select Firmware Image"),
        QString(),
        QStringLiteral("Firmware Images (*.hex *.ihex *.bin *.elf *.srec *.s19 *.mot);;All Files (*)"));
    if (path.isEmpty()) return;

    m_tagNameEdit->clear();
    loadFirmwareFile(path);
}

void MainWindow::onBinBaseAddrEdited()
{
    if (m_hasLoadedImage && std::strcmp(m_loadedImage.format_name, "BIN") == 0 && !m_loadedFilePath.isEmpty()) {
        loadFirmwareFile(m_loadedFilePath);
    }
}

static uint32_t parseFreqCombo(const QComboBox *cb)
{
    QString txt = cb->currentText().trimmed();
    int idx = cb->currentIndex();
    if (idx >= 0 && cb->itemText(idx) == txt && cb->itemData(idx).isValid()) {
        return cb->itemData(idx).toUInt();
    }
    QString digits;
    for (QChar c : txt) {
        if (c.isDigit()) digits.append(c);
    }
    uint32_t hz = digits.toUInt();
    if (txt.contains(QStringLiteral("MHz"), Qt::CaseInsensitive) && hz < 100U) hz *= 1000000U;
    else if (txt.contains(QStringLiteral("kHz"), Qt::CaseInsensitive) && hz < 10000U) hz *= 1000U;
    if (hz < OMNI_JP_MIN_FREQ_HZ) hz = OMNI_JP_DEFAULT_FREQ_HZ;
    if (hz > OMNI_JP_MAX_FREQ_HZ) hz = OMNI_JP_MAX_FREQ_HZ;
    return hz;
}

uint32_t MainWindow::currentFreqHz() const
{
    return parseFreqCombo(m_freqCombo);
}

uint8_t MainWindow::currentProgFlags() const
{
    uint8_t f = 0;
    if (m_optEraseChk->isChecked())    f |= OMNI_JP_FLAG_ERASE;
    if (m_optVerifyChk->isChecked())   f |= OMNI_JP_FLAG_VERIFY;
    if (m_optResetRunChk->isChecked()) f |= OMNI_JP_FLAG_RESET_RUN;
    if (m_optSrstChk->isChecked())     f |= OMNI_JP_FLAG_USE_SRST;
    return f;
}

uint8_t MainWindow::selectedSegmentMask() const
{
    uint8_t mask = 0;
    for (int r = 0; r < m_vaultSegTable->rowCount() && r < static_cast<int>(OMNI_VAULT_MAX_SEGS); ++r) {
        QTableWidgetItem *it = m_vaultSegTable->item(r, 0);
        if (it && it->checkState() == Qt::Checked) {
            mask |= static_cast<uint8_t>(1U << r);
        }
    }
    return mask;
}

void MainWindow::onSaveToSpiFlash()
{
    if (!m_connected || !m_hasLoadedImage) return;

    QString tag = m_tagNameEdit->text().trimmed();
    if (tag.isEmpty()) {
        QMessageBox::warning(this, QStringLiteral("Tag Required"),
                             QStringLiteral("Please enter a tag name to identify this firmware in SPI Flash."));
        return;
    }

    VaultUploadRequest req;
    std::memset(&req.meta, 0, sizeof(req.meta));
    req.meta.vendor_id        = static_cast<uint8_t>(m_uploadVendorCombo->currentData().toInt());
    req.meta.iface            = static_cast<uint8_t>(m_uploadIfaceCombo->currentData().toInt());
    req.meta.default_freq_hz  = parseFreqCombo(m_uploadFreqCombo);
    req.meta.total_size       = m_loadedImage.total_size;
    req.meta.target_base_addr = m_loadedImage.target_base_addr;
    req.meta.crc32            = m_loadedImage.crc32;
    req.meta.num_segments     = m_loadedImage.num_segments;
    if (m_uploadDefaultChk->isChecked()) {
        req.meta.flags |= OMNI_VAULT_FLAG_DEFAULT_BTN;
    }
    std::memcpy(req.meta.segs, m_loadedImage.segs, sizeof(req.meta.segs));
    QByteArray tagU8 = tag.toUtf8();
    std::strncpy(req.meta.tag, tagU8.constData(), OMNI_VAULT_TAG_LEN - 1);

    req.payload = QByteArray(reinterpret_cast<const char *>(m_loadedImage.data),
                             static_cast<int>(m_loadedImage.total_size));

    m_busy = true;
    m_uploadProgBar->setValue(0);
    m_uploadProgBar->setFormat(QStringLiteral("Uploading... 0%"));
    updateUiEnabledState();

    QMetaObject::invokeMethod(m_worker, "uploadToVault", Qt::QueuedConnection,
                              Q_ARG(VaultUploadRequest, req));
}

void MainWindow::onUploadProgress(quint32 done, quint32 total, double kbps)
{
    int pct = (total > 0) ? static_cast<int>((100ULL * done) / total) : 0;
    m_uploadProgBar->setValue(pct);
    m_uploadProgBar->setFormat(
        QStringLiteral("%1% (%2 / %3 @ %4 KB/s)")
            .arg(pct).arg(fmtSize(done), fmtSize(total)).arg(kbps, 0, 'f', 1));
}

void MainWindow::onUploadFinished(bool ok, const QString &msg, const omni_vault_entry_t &)
{
    m_busy = false;
    m_uploadProgBar->setValue(ok ? 100 : 0);
    m_uploadProgBar->setFormat(ok ? QStringLiteral("Saved & Verified PASS") : QStringLiteral("Upload Failed"));
    statusBar()->showMessage(msg, 6000);
    updateUiEnabledState();
}

void MainWindow::onVerifySelectedSlot()
{
    const auto *e = selectedVaultEntry();
    if (!m_connected || !e) return;
    m_busy = true;
    updateUiEnabledState();
    QMetaObject::invokeMethod(m_worker, "verifyVaultSlot", Qt::QueuedConnection,
                              Q_ARG(quint8, e->slot_index));
}

void MainWindow::onSetDefaultSelectedSlot()
{
    const auto *e = selectedVaultEntry();
    if (!m_connected || !e) return;
    m_busy = true;
    updateUiEnabledState();
    QMetaObject::invokeMethod(m_worker, "setDefaultVaultSlot", Qt::QueuedConnection,
                              Q_ARG(quint8, e->slot_index));
}

void MainWindow::onDeleteSelectedSlot()
{
    const auto *e = selectedVaultEntry();
    if (!m_connected || !e) return;
    auto btn = QMessageBox::question(
        this, QStringLiteral("Delete Vault Image"),
        QStringLiteral("Delete saved SPI Flash image '%1' (Slot %2)?")
            .arg(QString::fromLatin1(e->tag)).arg(e->slot_index));
    if (btn != QMessageBox::Yes) return;

    m_busy = true;
    updateUiEnabledState();
    QMetaObject::invokeMethod(m_worker, "deleteVaultSlot", Qt::QueuedConnection,
                              Q_ARG(quint8, e->slot_index));
}

void MainWindow::onFormatVault()
{
    if (!m_connected) return;
    auto btn = QMessageBox::warning(
        this, QStringLiteral("Format SPI Flash Vault"),
        QStringLiteral("Erase all saved image slots in W25Q128 SPI3 Flash Vault?"),
        QMessageBox::Yes | QMessageBox::No, QMessageBox::No);
    if (btn != QMessageBox::Yes) return;

    m_busy = true;
    updateUiEnabledState();
    QMetaObject::invokeMethod(m_worker, "formatVault", Qt::QueuedConnection);
}

void MainWindow::onVaultOpFinished(bool, const QString &msg)
{
    m_busy = false;
    statusBar()->showMessage(msg, 5000);
    updateUiEnabledState();
}

void MainWindow::onProbeTarget()
{
    if (!m_connected || m_busy || m_probing) return;
    m_probing = true;
    updateUiEnabledState();

    uint8_t flags = m_optSrstChk->isChecked() ? OMNI_JP_FLAG_USE_SRST : 0U;
    QMetaObject::invokeMethod(
        m_worker, "probeTarget", Qt::QueuedConnection,
        Q_ARG(int, m_ifaceCombo->currentData().toInt()),
        Q_ARG(int, m_vendorCombo->currentData().toInt()),
        Q_ARG(quint32, currentFreqHz()),
        Q_ARG(quint8, flags));
}

void MainWindow::onAutoDetectToggled(bool checked)
{
    if (checked && m_connected) {
        m_autoDetectTimer.start();
        onProbeTarget();
    } else {
        m_autoDetectTimer.stop();
    }
}

void MainWindow::onAutoDetectTick()
{
    if (m_connected && !m_busy && !m_probing) {
        onProbeTarget();
    }
}

void MainWindow::onProbeFinished(bool ok, const omni_wire_jtag_prog_t &probe, const QString &err)
{
    m_probing = false;
    bool wasAttached = m_lastTargetAttached;
    bool nowAttached = ok && (probe.target_attached != 0);
    m_lastTargetAttached = nowAttached;

    if (nowAttached) {
        QString name = QString::fromLatin1(probe.target_name);
        m_targetBanner->setText(
            QStringLiteral("EXTERNAL TARGET ATTACHED (%1): %2  [%3 ms]")
                .arg(QString::fromLatin1(omni_jp_iface_name(probe.iface)), name)
                .arg(probe.elapsed_ms));
        m_targetBanner->setObjectName(QStringLiteral("bannerAttached"));
        m_targetDetails->setText(
            QStringLiteral("DPIDR/ID: %1 | AP_IDR: %2 | CPUID: %3 | DevID: %4 | %5KB/%6KB | TAPs: %7")
                .arg(fmtHex32(probe.dpidr_or_idcode),
                     fmtHex32(probe.ap_idr),
                     fmtHex32(probe.cpuid),
                     fmtHex32(probe.dev_id))
                .arg(probe.flash_kb).arg(probe.ram_kb).arg(probe.num_taps));
        if (!wasAttached) {
            appendLog(QStringLiteral("OK"),
                      QStringLiteral("Target attached: %1 (ID=%2, Vendor=%3)")
                          .arg(name, fmtHex32(probe.dpidr_or_idcode),
                               QString::fromLatin1(omni_jp_vendor_name(probe.detected_vendor))));
        }
    } else {
        m_targetBanner->setText(QStringLiteral("NO EXTERNAL TARGET ATTACHED (%1)").arg(err));
        m_targetBanner->setObjectName(QStringLiteral("bannerDetached"));
        m_targetDetails->setText(QStringLiteral("DPIDR/IDCODE: --   |   Check J4/J3 SWD/JTAG wiring & target power"));
        if (wasAttached) {
            appendLog(QStringLiteral("WARN"), QStringLiteral("External target detached."));
        }
    }

    m_targetBanner->style()->unpolish(m_targetBanner);
    m_targetBanner->style()->polish(m_targetBanner);
    updateUiEnabledState();

    /* Hands-free Mass Production: trigger automatically on detached -> attached edge */
    if (!wasAttached && nowAttached && m_autoProgAttachChk->isChecked() && !m_busy) {
        appendLog(QStringLiteral("INFO"), QStringLiteral("Auto-Program triggered on new target attach!"));
        onProgramTarget();
    }
}

void MainWindow::onSelectAllSegments()
{
    for (int r = 0; r < m_vaultSegTable->rowCount(); ++r) {
        if (auto *it = m_vaultSegTable->item(r, 0)) it->setCheckState(Qt::Checked);
    }
}

void MainWindow::onSelectNoSegments()
{
    for (int r = 0; r < m_vaultSegTable->rowCount(); ++r) {
        if (auto *it = m_vaultSegTable->item(r, 0)) it->setCheckState(Qt::Unchecked);
    }
}

void MainWindow::onCopyVaultPtrToRawTab()
{
    const auto *e = selectedVaultEntry();
    if (!e) return;
    m_rawSpiAddrEdit->setText(fmtHex32(e->spi_addr));
    m_rawLengthEdit->setText(QString::number(e->total_size));
    m_rawTargetAddrEdit->setText(fmtHex32(e->target_base_addr));
    m_sourceTabs->setCurrentIndex(1);
}

void MainWindow::onProgramTarget()
{
    if (!m_connected || m_busy) return;

    TargetProgramRequest req;
    req.verify_only = false;
    req.iface       = static_cast<omni_jp_iface_t>(m_ifaceCombo->currentData().toInt());
    req.vendor      = static_cast<omni_jp_vendor_t>(m_vendorCombo->currentData().toInt());
    req.freq_hz     = currentFreqHz();
    req.flags       = currentProgFlags();

    if (m_sourceTabs->currentIndex() == 1) {
        req.use_raw_spi_ptr = true;
        if (!parseHexOrDec(m_rawSpiAddrEdit->text(), &req.spi_addr) ||
            !parseHexOrDec(m_rawLengthEdit->text(), &req.length) ||
            !parseHexOrDec(m_rawTargetAddrEdit->text(), &req.target_addr) ||
            req.length == 0) {
            QMessageBox::warning(this, QStringLiteral("Invalid Raw SPI Pointer"),
                                 QStringLiteral("Enter valid SPI Flash Addr (0x90240000..), non-zero Length, and Target Addr."));
            return;
        }
    } else {
        const auto *e = selectedVaultEntry();
        if (!e) {
            QMessageBox::warning(this, QStringLiteral("No Vault Image Selected"),
                                 QStringLiteral("Select a saved firmware image from the SPI Flash Vault table first."));
            return;
        }
        uint8_t mask = selectedSegmentMask();
        if (mask == 0) {
            QMessageBox::warning(this, QStringLiteral("No Segments Selected"),
                                 QStringLiteral("Check at least one segment to program."));
            return;
        }
        req.use_raw_spi_ptr = false;
        req.tag             = QString::fromLatin1(e->tag);
        req.slot_index      = e->slot_index;
        req.seg_mask        = mask;
    }

    m_busy = true;
    m_jobProgBar->setValue(0);
    m_jobProgBar->setFormat(QStringLiteral("Starting..."));
    m_jobStatusLabel->setText(QStringLiteral("Launching in-firmware programming job..."));
    updateUiEnabledState();

    QMetaObject::invokeMethod(m_worker, "runTargetProgram", Qt::QueuedConnection,
                              Q_ARG(TargetProgramRequest, req));
}

void MainWindow::onVerifyTarget()
{
    const auto *e = selectedVaultEntry();
    if (!m_connected || m_busy || !e) return;

    uint8_t mask = selectedSegmentMask();
    if (mask == 0) {
        QMessageBox::warning(this, QStringLiteral("No Segments Selected"),
                             QStringLiteral("Check at least one segment to verify."));
        return;
    }

    TargetProgramRequest req;
    req.use_raw_spi_ptr = false;
    req.verify_only     = true;
    req.tag             = QString::fromLatin1(e->tag);
    req.slot_index      = e->slot_index;
    req.iface           = static_cast<omni_jp_iface_t>(m_ifaceCombo->currentData().toInt());
    req.vendor          = static_cast<omni_jp_vendor_t>(m_vendorCombo->currentData().toInt());
    req.freq_hz         = currentFreqHz();
    req.seg_mask        = mask;
    req.flags           = static_cast<uint8_t>(OMNI_JP_FLAG_VERIFY | (m_optSrstChk->isChecked() ? OMNI_JP_FLAG_USE_SRST : 0U));

    m_busy = true;
    m_jobProgBar->setValue(0);
    m_jobProgBar->setFormat(QStringLiteral("Verifying..."));
    updateUiEnabledState();

    QMetaObject::invokeMethod(m_worker, "runTargetProgram", Qt::QueuedConnection,
                              Q_ARG(TargetProgramRequest, req));
}

void MainWindow::onEraseTarget()
{
    if (!m_connected || m_busy) return;
    uint32_t addr = 0x08000000U, len = 16384U;
    if (m_sourceTabs->currentIndex() == 1) {
        parseHexOrDec(m_rawTargetAddrEdit->text(), &addr);
        parseHexOrDec(m_rawLengthEdit->text(), &len);
    } else if (const auto *e = selectedVaultEntry()) {
        addr = e->target_base_addr;
        len  = e->total_size;
    }
    if (len == 0) len = 16384U;

    m_busy = true;
    updateUiEnabledState();
    QMetaObject::invokeMethod(
        m_worker, "eraseTarget", Qt::QueuedConnection,
        Q_ARG(int, m_ifaceCombo->currentData().toInt()),
        Q_ARG(int, m_vendorCombo->currentData().toInt()),
        Q_ARG(quint32, currentFreqHz()),
        Q_ARG(quint32, addr),
        Q_ARG(quint32, len),
        Q_ARG(quint8, m_optSrstChk->isChecked() ? OMNI_JP_FLAG_USE_SRST : 0U));
}

void MainWindow::onResetTarget()
{
    if (!m_connected || m_busy) return;
    m_busy = true;
    updateUiEnabledState();
    QMetaObject::invokeMethod(
        m_worker, "resetTarget", Qt::QueuedConnection,
        Q_ARG(int, m_ifaceCombo->currentData().toInt()),
        Q_ARG(quint32, currentFreqHz()),
        Q_ARG(quint8, m_optSrstChk->isChecked() ? OMNI_JP_FLAG_USE_SRST : 0U));
}

void MainWindow::onReadTargetMem()
{
    if (!m_connected || m_busy) return;
    uint32_t addr = 0x08000000U;
    if (m_sourceTabs->currentIndex() == 1) {
        parseHexOrDec(m_rawTargetAddrEdit->text(), &addr);
    } else if (const auto *e = selectedVaultEntry()) {
        addr = e->target_base_addr;
    }

    m_busy = true;
    updateUiEnabledState();
    QMetaObject::invokeMethod(
        m_worker, "readTargetMem", Qt::QueuedConnection,
        Q_ARG(int, m_ifaceCombo->currentData().toInt()),
        Q_ARG(int, m_vendorCombo->currentData().toInt()),
        Q_ARG(quint32, currentFreqHz()),
        Q_ARG(quint32, addr),
        Q_ARG(quint16, static_cast<quint16>(256)),
        Q_ARG(quint8, m_optSrstChk->isChecked() ? OMNI_JP_FLAG_USE_SRST : 0U));
}

void MainWindow::onAbortJob()
{
    if (m_worker) {
        m_worker->requestAbort();
    }
}

void MainWindow::onJobProgress(const omni_wire_jtag_prog_t &st)
{
    int pct = (st.bytes_total > 0)
                  ? static_cast<int>((100ULL * st.bytes_done) / st.bytes_total)
                  : 0;
    if (pct > 100) pct = 100;
    m_jobProgBar->setValue(pct);
    m_jobProgBar->setFormat(
        QStringLiteral("%1 — %2% (%3 / %4)")
            .arg(QString::fromLatin1(omni_jp_state_name(st.state)))
            .arg(pct)
            .arg(fmtSize(st.bytes_done), fmtSize(st.bytes_total)));
    m_jobStatusLabel->setText(
        QStringLiteral("State: %1 | Seg %2/%3 | %4")
            .arg(QString::fromLatin1(omni_jp_state_name(st.state)))
            .arg(st.current_seg + 1)
            .arg(st.total_segs > 0 ? st.total_segs : 1)
            .arg(QString::fromLatin1(st.status_msg)));
}

void MainWindow::onJobFinished(bool ok, const omni_wire_jtag_prog_t &st, const QString &err)
{
    m_busy = false;

    if (ok) {
        m_passCount++;
        m_jobProgBar->setValue(100);
        m_jobProgBar->setFormat(QStringLiteral("PASS (%1 ms)").arg(st.elapsed_ms));
        m_jobStatusLabel->setText(
            QStringLiteral("PASS | %1 B | CRC32 exp=%2 act=%3 | %4 ms")
                .arg(st.bytes_done)
                .arg(fmtHex32(st.crc32_expected), fmtHex32(st.crc32_actual))
                .arg(st.elapsed_ms));
    } else {
        m_failCount++;
        m_jobProgBar->setFormat(QStringLiteral("FAIL: %1").arg(err));
        m_jobStatusLabel->setText(
            QStringLiteral("FAIL (%1) | CRC32 exp=%2 act=%3")
                .arg(err, fmtHex32(st.crc32_expected), fmtHex32(st.crc32_actual)));
    }

    m_prodPassLabel->setText(QStringLiteral("PASS: %1").arg(m_passCount));
    m_prodFailLabel->setText(QStringLiteral("FAIL: %1").arg(m_failCount));
    m_prodCycleLabel->setText(QStringLiteral("Last Cycle: %1 ms").arg(st.elapsed_ms));
    statusBar()->showMessage(ok ? QStringLiteral("Target programming PASS") : QStringLiteral("Target programming FAIL: %1").arg(err), 6000);
    updateUiEnabledState();
}

void MainWindow::onTargetOpFinished(bool, const QString &msg)
{
    m_busy = false;
    m_jobStatusLabel->setText(msg);
    statusBar()->showMessage(msg, 5000);
    updateUiEnabledState();
}

void MainWindow::onMemReadFinished(bool ok, quint32 addr, const QByteArray &data, const QString &err)
{
    m_busy = false;
    if (!ok) {
        m_memDumpView->setPlainText(QStringLiteral("Memory read failed: %1").arg(err));
    } else {
        QString out;
        for (int off = 0; off < data.size(); off += 16) {
            out += fmtHex32(addr + static_cast<uint32_t>(off)) + QStringLiteral(": ");
            QString ascii;
            for (int c = 0; c < 16; ++c) {
                if (off + c < data.size()) {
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
        m_memDumpView->setPlainText(out);
        m_bottomTabs->setCurrentIndex(1);
    }
    updateUiEnabledState();
}

void MainWindow::onResetProdCounters()
{
    m_passCount = 0;
    m_failCount = 0;
    m_prodPassLabel->setText(QStringLiteral("PASS: 0"));
    m_prodFailLabel->setText(QStringLiteral("FAIL: 0"));
    m_prodCycleLabel->setText(QStringLiteral("Last Cycle: -- ms"));
}

void MainWindow::appendLog(const QString &level, const QString &text)
{
    QString ts = QDateTime::currentDateTime().toString(QStringLiteral("HH:mm:ss.zzz"));
    m_logView->appendPlainText(QStringLiteral("[%1] [%2] %3").arg(ts, level.leftJustified(4), text));
}

void MainWindow::updateUiEnabledState()
{
    bool idleConn = m_connected && !m_busy;
    bool hasSel   = (selectedVaultEntry() != nullptr);

    m_transportCombo->setEnabled(!m_connected && !m_busy);
    m_endpointCombo->setEnabled(!m_connected && !m_busy);
    m_scanUsbBtn->setEnabled(!m_connected && !m_busy);
    m_connectBtn->setEnabled(!m_busy || m_connected);

    m_vaultRefreshBtn->setEnabled(idleConn);
    m_vaultVerifyBtn->setEnabled(idleConn && hasSel);
    m_vaultDefaultBtn->setEnabled(idleConn && hasSel);
    m_vaultDeleteBtn->setEnabled(idleConn && hasSel);
    m_vaultFormatBtn->setEnabled(idleConn);

    m_saveVaultBtn->setEnabled(idleConn && m_hasLoadedImage);

    m_probeBtn->setEnabled(idleConn && !m_probing);
    m_autoDetectChk->setEnabled(m_connected);
    m_segAllBtn->setEnabled(hasSel);
    m_segNoneBtn->setEnabled(hasSel);
    m_copyPtrBtn->setEnabled(hasSel);

    m_programBtn->setEnabled(idleConn);
    m_verifyBtn->setEnabled(idleConn && hasSel);
    m_eraseBtn->setEnabled(idleConn);
    m_resetBtn->setEnabled(idleConn);
    m_readMemBtn->setEnabled(idleConn);
    m_abortBtn->setEnabled(m_connected && m_busy);
}
