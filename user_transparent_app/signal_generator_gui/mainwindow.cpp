#include "mainwindow.hpp"
#include "lut_editor_dialog.hpp"

#include <QAction>
#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDateTime>
#include <QDir>
#include <QDoubleSpinBox>
#include <QFile>
#include <QFileDialog>
#include <QGridLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QScrollArea>
#include <QScrollBar>
#include <QSettings>
#include <QSlider>
#include <QSpinBox>
#include <QSplitter>
#include <QStatusBar>
#include <QStyle>
#include <QTextStream>
#include <QVBoxLayout>
#include <algorithm>
#include <cmath>

static QString htmlEscape(const QString &s)
{
    QString out = s;
    out.replace(QLatin1Char('&'), QStringLiteral("&amp;"));
    out.replace(QLatin1Char('<'), QStringLiteral("&lt;"));
    out.replace(QLatin1Char('>'), QStringLiteral("&gt;"));
    return out;
}

/* Logarithmic slider mapping: 0..1000 <-> 0.5 Hz .. 15,000 Hz */
int MainWindow::freqHzToLogSlider(double hz)
{
    const double lo = std::log10(0.5);
    const double hi = std::log10(15000.0);
    const double cl = std::clamp(hz, 0.5, 15000.0);
    const double norm = (std::log10(cl) - lo) / (hi - lo);
    return static_cast<int>(std::round(norm * 1000.0));
}

double MainWindow::logSliderToFreqHz(int sliderVal)
{
    const double lo = std::log10(0.5);
    const double hi = std::log10(15000.0);
    const double norm = std::clamp(static_cast<double>(sliderVal) / 1000.0, 0.0, 1.0);
    double hz = std::pow(10.0, lo + norm * (hi - lo));
    if (hz >= 100.0) hz = std::round(hz);
    else if (hz >= 10.0) hz = std::round(hz * 10.0) / 10.0;
    else hz = std::round(hz * 100.0) / 100.0;
    return hz;
}

MainWindow::MainWindow(bool persistSettings, QWidget *parent)
    : QMainWindow(parent)
    , m_persistSettings(persistSettings)
{
    m_ch[0].customLut = generateLutPreset(QStringLiteral("ecg"), 256);
    m_ch[1].customLut = generateLutPreset(QStringLiteral("harmonic"), 256);

    setupMenuBar();
    setupUi();

    m_worker = new SigGenWorker();
    m_worker->moveToThread(&m_workerThread);
    connect(&m_workerThread, &QThread::finished, m_worker, &QObject::deleteLater);

    connect(m_worker, &SigGenWorker::connectionChanged,    this, &MainWindow::onConnectionChanged);
    connect(m_worker, &SigGenWorker::channelApplied,       this, &MainWindow::onChannelApplied);
    connect(m_worker, &SigGenWorker::scopeFrameReady,      this, &MainWindow::onScopeFrameReady);
    connect(m_worker, &SigGenWorker::loopbackTestFinished, this, &MainWindow::onLoopbackTestFinished);
    connect(m_worker, &SigGenWorker::logMessage,           this, &MainWindow::onLogMessage);

    m_workerThread.start();

    for (int i = 0; i < 2; ++i) {
        m_debounceTimer[i].setSingleShot(true);
        m_debounceTimer[i].setInterval(120);
        connect(&m_debounceTimer[i], &QTimer::timeout, this, [this, i]() {
            if (m_connected && m_ch[i].enableBtn->isChecked()) {
                sendChannelToWorker(i);
            }
        });
    }

    scanEndpoints();
    if (m_persistSettings) {
        loadSettings();
    }
    applyStyles();
    updateChannelLabels();
    updateChannelControlStates(0);
    updateChannelControlStates(1);
    updateUiEnabledState();

    onLogMessage(SIGGEN_LOG_INFO,
                 QStringLiteral("OmniPy Dual-Channel Signal Generator & ADC Oscilloscope ready. "
                                "J5 2x4 Loopback: DAC0(PA5) <-> ADC0(PC0) and DAC1(PA4) <-> ADC1(PC1)."));
}

MainWindow::~MainWindow()
{
    m_debounceTimer[0].stop();
    m_debounceTimer[1].stop();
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
    fileMenu->addAction(QStringLiteral("Export Captured Scope Data (CSV)..."), this, &MainWindow::onExportCsv);
    fileMenu->addAction(QStringLiteral("Save Scope Screenshot (PNG)..."),      this, &MainWindow::onSaveScopePng);
    fileMenu->addAction(QStringLiteral("Save Activity Log..."),                this, &MainWindow::onSaveLog);
    fileMenu->addSeparator();
    fileMenu->addAction(QStringLiteral("E&xit"), this, &QWidget::close);

    QMenu *presetMenu = menuBar()->addMenu(QStringLiteral("&Presets"));
    presetMenu->addAction(QStringLiteral("Sine + Square Demo (1 kHz / 2 kHz)"),       this, &MainWindow::onPresetSineSquare);
    presetMenu->addAction(QStringLiteral("Dual Sine 90 deg Quadrature (XY Circle)"),  this, &MainWindow::onPresetDualSineQuad);
    presetMenu->addAction(QStringLiteral("Lissajous 3:2 Knot (1.5 kHz / 1 kHz)"),     this, &MainWindow::onPresetLissajous32);
    presetMenu->addAction(QStringLiteral("ECG Custom LUT + Triangle (500 Hz / 1 kHz)"), this, &MainWindow::onPresetEcgTriangle);
    presetMenu->addAction(QStringLiteral("Precision Dual DC (1.00 V & 2.50 V)"),      this, &MainWindow::onPresetDcDual);
    presetMenu->addSeparator();
    presetMenu->addAction(QStringLiteral("ALL DAC Outputs OFF"),                      this, &MainWindow::onStopAllClicked);

    QMenu *toolsMenu = menuBar()->addMenu(QStringLiteral("&Tools"));
    toolsMenu->addAction(QStringLiteral("Run Dual-Channel Loopback Self-Test"), this, &MainWindow::onRunLoopbackClicked);
    m_actJ5Map = toolsMenu->addAction(QStringLiteral("Use J5 2x4 Silkscreen Mapping (DAC0=PA5, DAC1=PA4)"));
    m_actJ5Map->setCheckable(true);
    m_actJ5Map->setChecked(true);
    connect(m_actJ5Map, &QAction::toggled, this, [this](bool on) {
        if (m_j5MapChk && m_j5MapChk->isChecked() != on) m_j5MapChk->setChecked(on);
        onJ5MapToggled(on);
    });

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

    QMenu *helpMenu = menuBar()->addMenu(QStringLiteral("&Help"));
    helpMenu->addAction(QStringLiteral("J5 2x4 Connector Pinout & Loopback Guide"), this, &MainWindow::onShowPinoutHelp);
}

void MainWindow::setupUi()
{
    setWindowTitle(QStringLiteral("OmniPy Dual-Channel Signal Generator & Live ADC Oscilloscope"));
    resize(1460, 860);

    auto *central = new QWidget(this);
    auto *rootLay = new QVBoxLayout(central);
    rootLay->setContentsMargins(10, 8, 10, 8);
    rootLay->setSpacing(8);

    /* =====================================================================
     * 1. Top Connection & Master Control Bar
     * ===================================================================== */
    auto *connBox = new QGroupBox(QStringLiteral("Board Connection && Master Controls (STM32F429 12-bit TIM6 DDS DAC + 200 kHz ADC)"));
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

    m_loopbackBtn = new QPushButton(QStringLiteral("Loopback Self-Test"));
    m_loopbackBtn->setToolTip(QStringLiteral("Verify DC linearity & AC DDS frequency/Vpp across DAC0->ADC0 and DAC1->ADC1"));

    m_stopAllBtn = new QPushButton(QStringLiteral("ALL OUTPUTS OFF"));
    m_stopAllBtn->setObjectName(QStringLiteral("dangerBtn"));
    m_stopAllBtn->setToolTip(QStringLiteral("Immediately stop both DAC0 and DAC1 waveform generators"));

    m_themeBtn = new QPushButton(QStringLiteral("Dark Theme"));
    m_themeBtn->setToolTip(QStringLiteral("Switch between Light (default) and Dark themes"));

    connRow->addWidget(new QLabel(QStringLiteral("Transport:")));
    connRow->addWidget(m_transportCombo);
    connRow->addWidget(new QLabel(QStringLiteral("Board:")));
    connRow->addWidget(m_endpointCombo, 1);
    connRow->addWidget(m_connectBtn);
    connRow->addWidget(m_connBadge);
    connRow->addSpacing(6);
    connRow->addWidget(m_loopbackBtn);
    connRow->addWidget(m_stopAllBtn);
    connRow->addWidget(m_themeBtn);

    rootLay->addWidget(connBox);

    /* =====================================================================
     * 2. Main Horizontal Splitter: Left Signal Gen Controls | Right Scope
     * ===================================================================== */
    auto *mainSplit = new QSplitter(Qt::Horizontal, central);
    mainSplit->setChildrenCollapsible(false);

    /* ---- Left Column: Presets + CH0 + CH1 inside a clean ScrollArea ---- */
    auto *leftScroll = new QScrollArea(mainSplit);
    leftScroll->setWidgetResizable(true);
    leftScroll->setFrameShape(QFrame::NoFrame);
    leftScroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    leftScroll->setMinimumWidth(495);
    leftScroll->setMaximumWidth(560);

    auto *leftContainer = new QWidget();
    leftContainer->setObjectName(QStringLiteral("leftPane"));
    auto *leftLay = new QVBoxLayout(leftContainer);
    leftLay->setContentsMargins(0, 0, 6, 0);
    leftLay->setSpacing(8);

    /* Quick Dual-Channel Presets Box */
    auto *presetBox = new QGroupBox(QStringLiteral("Quick Dual-Channel Presets"));
    auto *presetV = new QVBoxLayout(presetBox);
    presetV->setContentsMargins(8, 6, 8, 6);
    presetV->setSpacing(6);

    auto *pRow1 = new QHBoxLayout();
    auto *pSinSq = new QPushButton(QStringLiteral("Sine + Square"));
    auto *pQuad  = new QPushButton(QStringLiteral("90° Quad (XY)"));
    auto *pLiss  = new QPushButton(QStringLiteral("3:2 Lissajous"));
    pRow1->addWidget(pSinSq);
    pRow1->addWidget(pQuad);
    pRow1->addWidget(pLiss);
    presetV->addLayout(pRow1);

    auto *pRow2 = new QHBoxLayout();
    auto *pEcg  = new QPushButton(QStringLiteral("ECG + Triangle"));
    auto *pDc   = new QPushButton(QStringLiteral("Dual DC"));
    m_autoApplyChk = new QCheckBox(QStringLiteral("Live Auto-Apply"));
    m_autoApplyChk->setChecked(true);
    m_autoApplyChk->setToolTip(QStringLiteral("Automatically push slider/value edits to the STM32 DAC while output is ON"));
    pRow2->addWidget(pEcg);
    pRow2->addWidget(pDc);
    pRow2->addStretch(1);
    pRow2->addWidget(m_autoApplyChk);
    presetV->addLayout(pRow2);

    connect(pSinSq, &QPushButton::clicked, this, &MainWindow::onPresetSineSquare);
    connect(pQuad,  &QPushButton::clicked, this, &MainWindow::onPresetDualSineQuad);
    connect(pLiss,  &QPushButton::clicked, this, &MainWindow::onPresetLissajous32);
    connect(pEcg,   &QPushButton::clicked, this, &MainWindow::onPresetEcgTriangle);
    connect(pDc,    &QPushButton::clicked, this, &MainWindow::onPresetDcDual);

    leftLay->addWidget(presetBox);

    /* CH0 and CH1 Function Generator Cards */
    leftLay->addWidget(buildChannelPanel(0));
    leftLay->addWidget(buildChannelPanel(1));
    leftLay->addStretch(1);

    leftScroll->setWidget(leftContainer);
    mainSplit->addWidget(leftScroll);

    /* ---- Right Column: Vertical Splitter (Scope + Measurements | Log) ---- */
    auto *rightSplit = new QSplitter(Qt::Vertical, mainSplit);
    rightSplit->setChildrenCollapsible(false);

    auto *scopePane = new QWidget(rightSplit);
    auto *scopeLay  = new QVBoxLayout(scopePane);
    scopeLay->setContentsMargins(4, 0, 0, 0);
    scopeLay->setSpacing(6);

    auto *scopeBox = new QGroupBox(QStringLiteral("Live Dual-Channel ADC Oscilloscope / FFT / X-Y Analyzer"));
    auto *scopeBoxLay = new QVBoxLayout(scopeBox);
    scopeBoxLay->setContentsMargins(8, 6, 8, 6);
    scopeBoxLay->setSpacing(6);

    /* Scope Toolbar Row 1 */
    auto *scRow1 = new QHBoxLayout();
    scRow1->setSpacing(6);

    m_viewModeCombo = new QComboBox();
    m_viewModeCombo->addItem(QStringLiteral("Time Domain (Scope)"), SCOPE_VIEW_TIME);
    m_viewModeCombo->addItem(QStringLiteral("FFT Spectrum (dBV)"),  SCOPE_VIEW_FFT);
    m_viewModeCombo->addItem(QStringLiteral("X-Y Lissajous"),       SCOPE_VIEW_XY);

    m_scopeRunBtn = new QPushButton(QStringLiteral("Live: ON"));
    m_scopeRunBtn->setCheckable(true);
    m_scopeRunBtn->setChecked(true);
    m_scopeRunBtn->setObjectName(QStringLiteral("activeBtn"));

    m_scopeSingleBtn = new QPushButton(QStringLiteral("Single"));

    m_capModeCombo = new QComboBox();
    m_capModeCombo->addItem(QStringLiteral("Dual ADC0+ADC1 (256/ch)"), 0);
    m_capModeCombo->addItem(QStringLiteral("ADC0 Only (512 pts)"),     1);
    m_capModeCombo->addItem(QStringLiteral("ADC1 Only (512 pts)"),     2);

    m_sampleRateCombo = new QComboBox();
    m_sampleRateCombo->addItem(QStringLiteral("Auto Rate"), 0U);
    m_sampleRateCombo->addItem(QStringLiteral("2 kHz"),     2000U);
    m_sampleRateCombo->addItem(QStringLiteral("5 kHz"),     5000U);
    m_sampleRateCombo->addItem(QStringLiteral("10 kHz"),    10000U);
    m_sampleRateCombo->addItem(QStringLiteral("20 kHz"),    20000U);
    m_sampleRateCombo->addItem(QStringLiteral("50 kHz"),    50000U);
    m_sampleRateCombo->addItem(QStringLiteral("100 kHz"),   100000U);

    m_exportCsvBtn = new QPushButton(QStringLiteral("CSV"));
    m_exportCsvBtn->setToolTip(QStringLiteral("Export current captured ADC samples to CSV"));
    m_savePngBtn   = new QPushButton(QStringLiteral("PNG"));
    m_savePngBtn->setToolTip(QStringLiteral("Save oscilloscope plot as PNG image"));

    scRow1->addWidget(new QLabel(QStringLiteral("View:")));
    scRow1->addWidget(m_viewModeCombo);
    scRow1->addWidget(m_scopeRunBtn);
    scRow1->addWidget(m_scopeSingleBtn);
    scRow1->addWidget(m_capModeCombo);
    scRow1->addWidget(new QLabel(QStringLiteral("Fs:")));
    scRow1->addWidget(m_sampleRateCombo);
    scRow1->addStretch(1);
    scRow1->addWidget(m_exportCsvBtn);
    scRow1->addWidget(m_savePngBtn);
    scopeBoxLay->addLayout(scRow1);

    /* Scope Toolbar Row 2: Trace toggles, Trigger, Pin Mapping */
    auto *scRow2 = new QHBoxLayout();
    scRow2->setSpacing(8);

    m_showCh0Chk  = new QCheckBox(QStringLiteral("ADC0"));
    m_showCh0Chk->setChecked(true);
    m_showCh0Chk->setObjectName(QStringLiteral("ch0Chk"));

    m_showCh1Chk  = new QCheckBox(QStringLiteral("ADC1"));
    m_showCh1Chk->setChecked(true);
    m_showCh1Chk->setObjectName(QStringLiteral("ch1Chk"));

    m_autoYChk    = new QCheckBox(QStringLiteral("Auto-Y"));
    m_showDotsChk = new QCheckBox(QStringLiteral("Points"));

    m_trigModeCombo = new QComboBox();
    m_trigModeCombo->addItem(QStringLiteral("Rising"),  SCOPE_TRIG_RISING);
    m_trigModeCombo->addItem(QStringLiteral("Falling"), SCOPE_TRIG_FALLING);
    m_trigModeCombo->addItem(QStringLiteral("Free"),    SCOPE_TRIG_NONE);

    m_trigSrcCombo = new QComboBox();
    m_trigSrcCombo->addItem(QStringLiteral("ADC0"), 0);
    m_trigSrcCombo->addItem(QStringLiteral("ADC1"), 1);

    m_trigLevelSpin = new QDoubleSpinBox();
    m_trigLevelSpin->setRange(0.0, 3.30);
    m_trigLevelSpin->setSingleStep(0.05);
    m_trigLevelSpin->setDecimals(2);
    m_trigLevelSpin->setValue(1.65);
    m_trigLevelSpin->setSuffix(QStringLiteral(" V"));
    m_trigLevelSpin->setToolTip(QStringLiteral("Software trigger threshold (Tip: Shift+Click inside plot to set)"));

    m_j5MapChk = new QCheckBox(QStringLiteral("J5 2x4 Map (DAC0=PA5↔ADC0)"));
    m_j5MapChk->setChecked(true);
    m_j5MapChk->setToolTip(QStringLiteral("Checked: OmniPy J5 2x4 header silkscreen (DAC0=PA5<->ADC0=PC0, DAC1=PA4<->ADC1=PC1).\n"
                                          "Unchecked: STM32 peripheral numbering (DAC1=PA4<->ADC1=PC0, DAC2=PA5<->ADC2=PC1)."));

    scRow2->addWidget(m_showCh0Chk);
    scRow2->addWidget(m_showCh1Chk);
    scRow2->addWidget(m_autoYChk);
    scRow2->addWidget(m_showDotsChk);
    scRow2->addSpacing(6);
    scRow2->addWidget(new QLabel(QStringLiteral("Trig:")));
    scRow2->addWidget(m_trigModeCombo);
    scRow2->addWidget(m_trigSrcCombo);
    scRow2->addWidget(m_trigLevelSpin);
    scRow2->addStretch(1);
    scRow2->addWidget(m_j5MapChk);
    scopeBoxLay->addLayout(scRow2);

    /* Oscilloscope Canvas */
    m_scope = new ScopeWidget(scopeBox);
    scopeBoxLay->addWidget(m_scope, 1);

    /* Live Measurement Strip */
    auto *measGrid = new QGridLayout();
    measGrid->setHorizontalSpacing(10);
    measGrid->setVerticalSpacing(4);

    m_measCh0Title = new QLabel(QStringLiteral("ADC0 (PC0 ← DAC0):"));
    m_measCh0Title->setObjectName(QStringLiteral("ch0Title"));
    m_measCh0Line  = new QLabel(QStringLiteral("Vpp: ---  |  Mean: ---  |  Vrms: ---  |  Min/Max: ---  |  Freq: ---"));
    m_measCh0Line->setObjectName(QStringLiteral("monoLabel"));

    m_measCh1Title = new QLabel(QStringLiteral("ADC1 (PC1 ← DAC1):"));
    m_measCh1Title->setObjectName(QStringLiteral("ch1Title"));
    m_measCh1Line  = new QLabel(QStringLiteral("Vpp: ---  |  Mean: ---  |  Vrms: ---  |  Min/Max: ---  |  Freq: ---"));
    m_measCh1Line->setObjectName(QStringLiteral("monoLabel"));

    m_sysTelemetryLbl = new QLabel(QStringLiteral("Fs: ---  |  FPS: ---  |  TIM6 DDS: 50 kHz  |  MCU Die Temp: ---"));
    m_sysTelemetryLbl->setObjectName(QStringLiteral("subtleLabel"));

    measGrid->addWidget(m_measCh0Title, 0, 0);
    measGrid->addWidget(m_measCh0Line,  0, 1);
    measGrid->addWidget(m_measCh1Title, 1, 0);
    measGrid->addWidget(m_measCh1Line,  1, 1);
    measGrid->addWidget(m_sysTelemetryLbl, 2, 0, 1, 2);
    measGrid->setColumnStretch(1, 1);
    scopeBoxLay->addLayout(measGrid);

    scopeLay->addWidget(scopeBox, 1);
    rightSplit->addWidget(scopePane);

    /* ---- Bottom Right: Activity Log ---- */
    auto *logBox = new QGroupBox(QStringLiteral("Activity && Hardware Verification Log"));
    auto *logLay = new QVBoxLayout(logBox);
    logLay->setContentsMargins(8, 6, 8, 6);
    logLay->setSpacing(4);

    auto *logBtnRow = new QHBoxLayout();
    auto *clearLogBtn = new QPushButton(QStringLiteral("Clear"));
    auto *saveLogBtn  = new QPushButton(QStringLiteral("Save Log"));
    logBtnRow->addWidget(new QLabel(QStringLiteral("Tip: Shift+Click inside the oscilloscope plot to set trigger voltage.")));
    logBtnRow->addStretch(1);
    logBtnRow->addWidget(saveLogBtn);
    logBtnRow->addWidget(clearLogBtn);
    logLay->addLayout(logBtnRow);

    m_logView = new QPlainTextEdit();
    m_logView->setObjectName(QStringLiteral("monoBox"));
    m_logView->setReadOnly(true);
    m_logView->setMaximumBlockCount(1500);
    m_logView->setMinimumHeight(105);
    logLay->addWidget(m_logView, 1);

    rightSplit->addWidget(logBox);
    rightSplit->setStretchFactor(0, 4);
    rightSplit->setStretchFactor(1, 1);

    mainSplit->addWidget(rightSplit);
    mainSplit->setStretchFactor(0, 0);
    mainSplit->setStretchFactor(1, 1);
    mainSplit->setSizes({ 505, 935 });

    rootLay->addWidget(mainSplit, 1);
    setCentralWidget(central);

    /* Wire top-level & scope signals */
    connect(m_transportCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &MainWindow::onTransportChanged);
    connect(m_connectBtn,     &QPushButton::clicked, this, &MainWindow::onConnectClicked);
    connect(m_stopAllBtn,     &QPushButton::clicked, this, &MainWindow::onStopAllClicked);
    connect(m_loopbackBtn,    &QPushButton::clicked, this, &MainWindow::onRunLoopbackClicked);
    connect(m_themeBtn,       &QPushButton::clicked, this, &MainWindow::onToggleTheme);

    connect(m_viewModeCombo,  QOverload<int>::of(&QComboBox::currentIndexChanged), this, &MainWindow::onScopeViewChanged);
    connect(m_scopeRunBtn,    &QPushButton::toggled, this, &MainWindow::onScopeRunToggled);
    connect(m_scopeSingleBtn, &QPushButton::clicked, this, &MainWindow::onScopeSingleClicked);
    connect(m_capModeCombo,   QOverload<int>::of(&QComboBox::currentIndexChanged), this, &MainWindow::onScopeSettingsChanged);
    connect(m_sampleRateCombo,QOverload<int>::of(&QComboBox::currentIndexChanged), this, &MainWindow::onScopeSettingsChanged);
    connect(m_exportCsvBtn,   &QPushButton::clicked, this, &MainWindow::onExportCsv);
    connect(m_savePngBtn,     &QPushButton::clicked, this, &MainWindow::onSaveScopePng);

    connect(m_showCh0Chk,     &QCheckBox::toggled, this, [this](bool on) { m_scope->setShowChannel(0, on); });
    connect(m_showCh1Chk,     &QCheckBox::toggled, this, [this](bool on) { m_scope->setShowChannel(1, on); });
    connect(m_autoYChk,       &QCheckBox::toggled, this, [this](bool on) { m_scope->setAutoScaleY(on); });
    connect(m_showDotsChk,    &QCheckBox::toggled, this, [this](bool on) { m_scope->setShowSampleDots(on); });
    connect(m_trigModeCombo,  QOverload<int>::of(&QComboBox::currentIndexChanged), this, &MainWindow::onTriggerSettingsChanged);
    connect(m_trigSrcCombo,   QOverload<int>::of(&QComboBox::currentIndexChanged), this, &MainWindow::onTriggerSettingsChanged);
    connect(m_trigLevelSpin,  QOverload<double>::of(&QDoubleSpinBox::valueChanged), this, &MainWindow::onTriggerSettingsChanged);
    connect(m_scope,          &ScopeWidget::triggerLevelDragged, this, &MainWindow::onTriggerLevelDragged);
    connect(m_j5MapChk,       &QCheckBox::toggled, this, [this](bool on) {
        if (m_actJ5Map && m_actJ5Map->isChecked() != on) m_actJ5Map->setChecked(on);
        onJ5MapToggled(on);
    });

    connect(clearLogBtn, &QPushButton::clicked, this, &MainWindow::onClearLog);
    connect(saveLogBtn,  &QPushButton::clicked, this, &MainWindow::onSaveLog);

    statusBar()->showMessage(QStringLiteral("Ready — select board IP (e.g. 192.168.0.8) and click Connect."));
}

QGroupBox *MainWindow::buildChannelPanel(int chIdx)
{
    ChannelUiControls &c = m_ch[chIdx];
    const bool isCh0 = (chIdx == 0);

    c.box = new QGroupBox(isCh0
                              ? QStringLiteral("CH0 — DAC0 (J5.2 / PA5)  →  ADC0 (PC0)")
                              : QStringLiteral("CH1 — DAC1 (J5.4,7 / PA4)  →  ADC1 (PC1)"));
    c.box->setObjectName(isCh0 ? QStringLiteral("ch0Box") : QStringLiteral("ch1Box"));

    auto *lay = new QVBoxLayout(c.box);
    lay->setContentsMargins(10, 8, 10, 8);
    lay->setSpacing(6);

    /* Row 1: Output Enable + Status Badge + Apply */
    auto *topRow = new QHBoxLayout();
    c.enableBtn = new QPushButton(QStringLiteral("OUTPUT OFF"));
    c.enableBtn->setCheckable(true);
    c.enableBtn->setMinimumWidth(98);

    c.statusBadge = new QLabel(QStringLiteral("IDLE"));
    c.statusBadge->setObjectName(QStringLiteral("badgeMuted"));
    c.statusBadge->setAlignment(Qt::AlignCenter);
    c.statusBadge->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);

    c.applyBtn = new QPushButton(QStringLiteral("Apply"));
    c.applyBtn->setObjectName(QStringLiteral("primaryBtn"));
    c.applyBtn->setMinimumWidth(64);

    topRow->addWidget(c.enableBtn);
    topRow->addWidget(c.statusBadge, 1);
    topRow->addWidget(c.applyBtn);
    lay->addLayout(topRow);

    /* Grid for Waveform, Frequency, Amplitude, Offset */
    auto *grid = new QGridLayout();
    grid->setHorizontalSpacing(6);
    grid->setVerticalSpacing(5);

    /* Waveform shape */
    c.shapeCombo = new QComboBox();
    c.shapeCombo->addItem(QStringLiteral("Sine"),             OMNI_DAC_WAVE_SINE);
    c.shapeCombo->addItem(QStringLiteral("Square / PWM"),     OMNI_DAC_WAVE_SQUARE);
    c.shapeCombo->addItem(QStringLiteral("Triangle"),         OMNI_DAC_WAVE_TRIANGLE);
    c.shapeCombo->addItem(QStringLiteral("Sawtooth (Rise)"),  OMNI_DAC_WAVE_SAWTOOTH);
    c.shapeCombo->addItem(QStringLiteral("Rev-Saw (Fall)"),   OMNI_DAC_WAVE_REV_SAWTOOTH);
    c.shapeCombo->addItem(QStringLiteral("DC Constant"),      OMNI_DAC_WAVE_DC);
    c.shapeCombo->addItem(QStringLiteral("Custom 256-pt LUT"),OMNI_DAC_WAVE_CUSTOM);
    if (!isCh0) c.shapeCombo->setCurrentIndex(1); /* Square default on CH1 */

    c.lutPresetCmb = new QComboBox();
    c.lutPresetCmb->addItem(QStringLiteral("ECG"),       QStringLiteral("ecg"));
    c.lutPresetCmb->addItem(QStringLiteral("Harmonic"),  QStringLiteral("harmonic"));
    c.lutPresetCmb->addItem(QStringLiteral("Sinc"),      QStringLiteral("sinc"));
    c.lutPresetCmb->addItem(QStringLiteral("Exp Decay"), QStringLiteral("exp"));
    c.lutPresetCmb->addItem(QStringLiteral("AM Burst"),  QStringLiteral("am"));
    c.lutPresetCmb->addItem(QStringLiteral("Chirp"),     QStringLiteral("chirp"));
    c.lutPresetCmb->addItem(QStringLiteral("Gaussian"),  QStringLiteral("gaussian"));
    c.lutPresetCmb->addItem(QStringLiteral("Staircase"), QStringLiteral("staircase"));
    if (!isCh0) c.lutPresetCmb->setCurrentIndex(1);

    c.editLutBtn = new QPushButton(QStringLiteral("Edit LUT..."));

    auto *shapeRow = new QHBoxLayout();
    shapeRow->addWidget(c.shapeCombo, 1);
    shapeRow->addWidget(c.lutPresetCmb);
    shapeRow->addWidget(c.editLutBtn);

    grid->addWidget(new QLabel(QStringLiteral("Shape:")), 0, 0);
    grid->addLayout(shapeRow, 0, 1, 1, 2);

    /* Frequency */
    c.freqSpin = new QDoubleSpinBox();
    c.freqSpin->setRange(0.1, 15000.0);
    c.freqSpin->setDecimals(1);
    c.freqSpin->setSingleStep(50.0);
    c.freqSpin->setSuffix(QStringLiteral(" Hz"));
    c.freqSpin->setValue(isCh0 ? 1000.0 : 2000.0);
    c.freqSpin->setMinimumWidth(92);

    c.freqSlider = new QSlider(Qt::Horizontal);
    c.freqSlider->setRange(0, 1000);
    c.freqSlider->setValue(freqHzToLogSlider(c.freqSpin->value()));

    grid->addWidget(new QLabel(QStringLiteral("Freq:")), 1, 0);
    grid->addWidget(c.freqSlider, 1, 1);
    grid->addWidget(c.freqSpin,   1, 2);

    /* Quick frequency chips */
    auto *freqChipRow = new QHBoxLayout();
    freqChipRow->setSpacing(4);
    const QList<QPair<QString, double>> chips = {
        { QStringLiteral("50"),   50.0 },
        { QStringLiteral("100"),  100.0 },
        { QStringLiteral("250"),  250.0 },
        { QStringLiteral("500"),  500.0 },
        { QStringLiteral("1k"),   1000.0 },
        { QStringLiteral("2k"),   2000.0 },
        { QStringLiteral("5k"),   5000.0 }
    };
    for (const auto &ch : chips) {
        auto *b = new QPushButton(ch.first);
        b->setMaximumHeight(22);
        b->setStyleSheet(QStringLiteral("padding: 1px 6px; font-size: 11px;"));
        connect(b, &QPushButton::clicked, this, [this, chIdx, hz = ch.second]() {
            m_ch[chIdx].freqSpin->setValue(hz);
        });
        freqChipRow->addWidget(b);
    }
    grid->addLayout(freqChipRow, 2, 1, 1, 2);

    /* Amplitude Vpp */
    c.ampSpin = new QDoubleSpinBox();
    c.ampSpin->setRange(0.0, 3.30);
    c.ampSpin->setDecimals(2);
    c.ampSpin->setSingleStep(0.10);
    c.ampSpin->setSuffix(QStringLiteral(" Vpp"));
    c.ampSpin->setValue(isCh0 ? 2.40 : 2.20);
    c.ampSpin->setMinimumWidth(92);

    c.ampSlider = new QSlider(Qt::Horizontal);
    c.ampSlider->setRange(0, 330);
    c.ampSlider->setValue(static_cast<int>(std::round(c.ampSpin->value() * 100.0)));

    grid->addWidget(new QLabel(QStringLiteral("Amp:")), 3, 0);
    grid->addWidget(c.ampSlider, 3, 1);
    grid->addWidget(c.ampSpin,   3, 2);

    /* DC Offset */
    c.offsetSpin = new QDoubleSpinBox();
    c.offsetSpin->setRange(0.0, 3.30);
    c.offsetSpin->setDecimals(2);
    c.offsetSpin->setSingleStep(0.05);
    c.offsetSpin->setSuffix(QStringLiteral(" V"));
    c.offsetSpin->setValue(1.65);
    c.offsetSpin->setMinimumWidth(92);

    c.offsetSlider = new QSlider(Qt::Horizontal);
    c.offsetSlider->setRange(0, 330);
    c.offsetSlider->setValue(165);

    grid->addWidget(new QLabel(QStringLiteral("Offset:")), 4, 0);
    grid->addWidget(c.offsetSlider, 4, 1);
    grid->addWidget(c.offsetSpin,   4, 2);

    lay->addLayout(grid);

    /* Bottom row: Duty, Phase, Duration */
    auto *extraRow = new QHBoxLayout();
    extraRow->setSpacing(6);

    c.dutySpin = new QDoubleSpinBox();
    c.dutySpin->setRange(0.1, 99.9);
    c.dutySpin->setDecimals(1);
    c.dutySpin->setSingleStep(5.0);
    c.dutySpin->setSuffix(QStringLiteral("%"));
    c.dutySpin->setValue(50.0);

    c.phaseSpin = new QDoubleSpinBox();
    c.phaseSpin->setRange(0.0, 359.9);
    c.phaseSpin->setDecimals(1);
    c.phaseSpin->setSingleStep(15.0);
    c.phaseSpin->setSuffix(QStringLiteral("°"));
    c.phaseSpin->setValue(0.0);

    c.durationSpin = new QSpinBox();
    c.durationSpin->setRange(0, 60000);
    c.durationSpin->setSingleStep(500);
    c.durationSpin->setSpecialValueText(QStringLiteral("Cont"));
    c.durationSpin->setSuffix(QStringLiteral(" ms"));
    c.durationSpin->setValue(0);

    extraRow->addWidget(new QLabel(QStringLiteral("Duty:")));
    extraRow->addWidget(c.dutySpin);
    extraRow->addWidget(new QLabel(QStringLiteral("Phase:")));
    extraRow->addWidget(c.phaseSpin);
    extraRow->addWidget(new QLabel(QStringLiteral("Dur:")));
    extraRow->addWidget(c.durationSpin);
    lay->addLayout(extraRow);

    c.clipWarnLbl = new QLabel();
    c.clipWarnLbl->setObjectName(QStringLiteral("subtleLabel"));
    lay->addWidget(c.clipWarnLbl);

    connectChannelSignals(chIdx);
    return c.box;
}

void MainWindow::connectChannelSignals(int chIdx)
{
    ChannelUiControls &c = m_ch[chIdx];

    connect(c.enableBtn, &QPushButton::toggled, this, [this, chIdx](bool checked) {
        m_ch[chIdx].enableBtn->setText(checked ? QStringLiteral("OUTPUT ON") : QStringLiteral("OUTPUT OFF"));
        m_ch[chIdx].enableBtn->setObjectName(checked ? QStringLiteral("activeBtn") : QString());
        m_ch[chIdx].enableBtn->style()->unpolish(m_ch[chIdx].enableBtn);
        m_ch[chIdx].enableBtn->style()->polish(m_ch[chIdx].enableBtn);
        if (!m_syncingUi && m_connected) {
            sendChannelToWorker(chIdx);
        }
    });

    connect(c.applyBtn, &QPushButton::clicked, this, [this, chIdx]() {
        if (!m_ch[chIdx].enableBtn->isChecked()) {
            m_syncingUi = true;
            m_ch[chIdx].enableBtn->setChecked(true);
            m_syncingUi = false;
        }
        sendChannelToWorker(chIdx);
    });

    connect(c.shapeCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this, chIdx](int) {
        updateChannelControlStates(chIdx);
        scheduleAutoApply(chIdx);
    });

    connect(c.lutPresetCmb, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this, chIdx](int) {
        const QString key = m_ch[chIdx].lutPresetCmb->currentData().toString();
        m_ch[chIdx].customLut = generateLutPreset(key, 256);
        scheduleAutoApply(chIdx);
    });

    connect(c.editLutBtn, &QPushButton::clicked, this, [this, chIdx]() {
        const QString title = (chIdx == 0) ? QStringLiteral("CH0 / DAC0") : QStringLiteral("CH1 / DAC1");
        LutEditorDialog dlg(m_ch[chIdx].customLut, m_darkTheme, title, this);
        if (dlg.exec() == QDialog::Accepted) {
            m_ch[chIdx].customLut = dlg.lutSamples();
            int customIdx = m_ch[chIdx].shapeCombo->findData(OMNI_DAC_WAVE_CUSTOM);
            if (customIdx >= 0) m_ch[chIdx].shapeCombo->setCurrentIndex(customIdx);
            if (m_connected && m_ch[chIdx].enableBtn->isChecked()) {
                sendChannelToWorker(chIdx);
            }
        }
    });

    /* Freq spin <-> log slider sync */
    connect(c.freqSpin, QOverload<double>::of(&QDoubleSpinBox::valueChanged), this, [this, chIdx](double hz) {
        if (!m_syncingUi) {
            m_syncingUi = true;
            m_ch[chIdx].freqSlider->setValue(freqHzToLogSlider(hz));
            m_syncingUi = false;
        }
        updateChannelControlStates(chIdx);
        syncAutoSampleRate();
        scheduleAutoApply(chIdx);
    });
    connect(c.freqSlider, &QSlider::valueChanged, this, [this, chIdx](int sv) {
        if (!m_syncingUi) {
            m_syncingUi = true;
            m_ch[chIdx].freqSpin->setValue(logSliderToFreqHz(sv));
            m_syncingUi = false;
            updateChannelControlStates(chIdx);
            syncAutoSampleRate();
            scheduleAutoApply(chIdx);
        }
    });

    /* Amp spin <-> slider sync */
    connect(c.ampSpin, QOverload<double>::of(&QDoubleSpinBox::valueChanged), this, [this, chIdx](double v) {
        if (!m_syncingUi) {
            m_syncingUi = true;
            m_ch[chIdx].ampSlider->setValue(static_cast<int>(std::round(v * 100.0)));
            m_syncingUi = false;
        }
        updateChannelControlStates(chIdx);
        scheduleAutoApply(chIdx);
    });
    connect(c.ampSlider, &QSlider::valueChanged, this, [this, chIdx](int sv) {
        if (!m_syncingUi) {
            m_syncingUi = true;
            m_ch[chIdx].ampSpin->setValue(static_cast<double>(sv) / 100.0);
            m_syncingUi = false;
            updateChannelControlStates(chIdx);
            scheduleAutoApply(chIdx);
        }
    });

    /* Offset spin <-> slider sync */
    connect(c.offsetSpin, QOverload<double>::of(&QDoubleSpinBox::valueChanged), this, [this, chIdx](double v) {
        if (!m_syncingUi) {
            m_syncingUi = true;
            m_ch[chIdx].offsetSlider->setValue(static_cast<int>(std::round(v * 100.0)));
            m_syncingUi = false;
        }
        updateChannelControlStates(chIdx);
        scheduleAutoApply(chIdx);
    });
    connect(c.offsetSlider, &QSlider::valueChanged, this, [this, chIdx](int sv) {
        if (!m_syncingUi) {
            m_syncingUi = true;
            m_ch[chIdx].offsetSpin->setValue(static_cast<double>(sv) / 100.0);
            m_syncingUi = false;
            updateChannelControlStates(chIdx);
            scheduleAutoApply(chIdx);
        }
    });

    connect(c.dutySpin,     QOverload<double>::of(&QDoubleSpinBox::valueChanged), this, [this, chIdx](double) { scheduleAutoApply(chIdx); });
    connect(c.phaseSpin,    QOverload<double>::of(&QDoubleSpinBox::valueChanged), this, [this, chIdx](double) { scheduleAutoApply(chIdx); });
    connect(c.durationSpin, QOverload<int>::of(&QSpinBox::valueChanged),          this, [this, chIdx](int)    { scheduleAutoApply(chIdx); });
}

ChannelGenConfig MainWindow::readChannelConfig(int chIdx) const
{
    const ChannelUiControls &c = m_ch[chIdx];
    ChannelGenConfig cfg;
    cfg.boardChannel = chIdx;
    cfg.enabled      = c.enableBtn->isChecked();
    cfg.shape        = c.shapeCombo->currentData().toInt();
    cfg.freqHz       = c.freqSpin->value();
    cfg.ampVpp       = c.ampSpin->value();
    cfg.offsetV      = c.offsetSpin->value();
    cfg.dutyPct      = c.dutySpin->value();
    cfg.phaseDeg     = c.phaseSpin->value();
    cfg.durationMs   = static_cast<uint32_t>(std::max(0, c.durationSpin->value()));
    cfg.customLut    = c.customLut;
    return cfg;
}

void MainWindow::applyChannelToControls(int chIdx, const ChannelGenConfig &cfg)
{
    ChannelUiControls &c = m_ch[chIdx];
    m_syncingUi = true;
    int sIdx = c.shapeCombo->findData(cfg.shape);
    if (sIdx >= 0) c.shapeCombo->setCurrentIndex(sIdx);
    c.freqSpin->setValue(cfg.freqHz);
    c.freqSlider->setValue(freqHzToLogSlider(cfg.freqHz));
    c.ampSpin->setValue(cfg.ampVpp);
    c.ampSlider->setValue(static_cast<int>(std::round(cfg.ampVpp * 100.0)));
    c.offsetSpin->setValue(cfg.offsetV);
    c.offsetSlider->setValue(static_cast<int>(std::round(cfg.offsetV * 100.0)));
    c.dutySpin->setValue(cfg.dutyPct);
    c.phaseSpin->setValue(cfg.phaseDeg);
    c.durationSpin->setValue(static_cast<int>(cfg.durationMs));
    if (cfg.customLut.size() >= 2) c.customLut = cfg.customLut;
    c.enableBtn->setChecked(cfg.enabled);
    m_syncingUi = false;

    updateChannelControlStates(chIdx);
    syncAutoSampleRate();
}

void MainWindow::updateChannelControlStates(int chIdx)
{
    ChannelUiControls &c = m_ch[chIdx];
    const int shape = c.shapeCombo->currentData().toInt();
    const bool isDc     = (shape == OMNI_DAC_WAVE_DC);
    const bool isSquare = (shape == OMNI_DAC_WAVE_SQUARE);
    const bool isCustom = (shape == OMNI_DAC_WAVE_CUSTOM);

    c.freqSpin->setEnabled(!isDc);
    c.freqSlider->setEnabled(!isDc);
    c.ampSpin->setEnabled(!isDc && !isCustom);
    c.ampSlider->setEnabled(!isDc && !isCustom);
    c.offsetSpin->setEnabled(!isCustom);
    c.offsetSlider->setEnabled(!isCustom);
    c.dutySpin->setEnabled(isSquare);
    c.phaseSpin->setEnabled(!isDc);
    c.durationSpin->setEnabled(!isDc);
    c.lutPresetCmb->setVisible(isCustom);
    c.editLutBtn->setVisible(isCustom);

    if (isDc) {
        c.clipWarnLbl->setText(QStringLiteral("Static DC: %1 V (12-bit code %2 / 4095)")
                                   .arg(c.offsetSpin->value(), 0, 'f', 3)
                                   .arg(omni_dac_volts_to_raw(static_cast<float>(c.offsetSpin->value()))));
    } else if (isCustom) {
        c.clipWarnLbl->setText(QStringLiteral("Custom 256-pt LUT @ %1 Hz (%2 DDS pts/cycle)")
                                   .arg(c.freqSpin->value(), 0, 'f', 1)
                                   .arg(50000.0 / std::max(0.1, c.freqSpin->value()), 0, 'f', 1));
    } else {
        const double vLo = c.offsetSpin->value() - 0.5 * c.ampSpin->value();
        const double vHi = c.offsetSpin->value() + 0.5 * c.ampSpin->value();
        const double ptsPerCycle = 50000.0 / std::max(0.1, c.freqSpin->value());
        QString msg = QStringLiteral("Swing: %1 V .. %2 V  |  TIM6 DDS: %3 pts/cycle")
                          .arg(std::clamp(vLo, 0.0, 3.3), 0, 'f', 2)
                          .arg(std::clamp(vHi, 0.0, 3.3), 0, 'f', 2)
                          .arg(ptsPerCycle, 0, 'f', 1);
        if (vLo < -0.005 || vHi > 3.305) {
            msg += QStringLiteral("  [CLIPPED to 0..3.3V]");
        }
        c.clipWarnLbl->setText(msg);
    }
}

void MainWindow::scheduleAutoApply(int chIdx)
{
    if (!m_syncingUi && m_connected && m_autoApplyChk->isChecked() && m_ch[chIdx].enableBtn->isChecked()) {
        m_debounceTimer[chIdx].start();
    }
}

void MainWindow::sendChannelToWorker(int chIdx)
{
    if (!m_connected) return;
    ChannelGenConfig cfg = readChannelConfig(chIdx);
    QMetaObject::invokeMethod(m_worker, "applyChannel", Qt::QueuedConnection,
                              Q_ARG(ChannelGenConfig, cfg));
}

void MainWindow::sendBothChannelsToWorker()
{
    if (!m_connected) return;
    ChannelGenConfig c0 = readChannelConfig(0);
    ChannelGenConfig c1 = readChannelConfig(1);
    QMetaObject::invokeMethod(m_worker, "applyDualChannels", Qt::QueuedConnection,
                              Q_ARG(ChannelGenConfig, c0),
                              Q_ARG(ChannelGenConfig, c1));
}

uint32_t MainWindow::computeDesiredSampleRateHz() const
{
    const uint32_t sel = m_sampleRateCombo->currentData().toUInt();
    if (sel > 0U) return sel;

    /* Auto Rate: choose rate to display ~3-5 cycles cleanly in 180-256 samples */
    double refFreq = 0.0;
    for (int i = 0; i < 2; ++i) {
        if (m_ch[i].enableBtn->isChecked() && m_ch[i].shapeCombo->currentData().toInt() != OMNI_DAC_WAVE_DC) {
            refFreq = (refFreq <= 0.0) ? m_ch[i].freqSpin->value() : std::min(refFreq, m_ch[i].freqSpin->value());
        }
    }
    if (refFreq <= 0.0) refFreq = 250.0;

    /* Want ~4 cycles across 190 displayed points => rate ~= refFreq * 48 */
    const double ideal = refFreq * 45.0;
    const int capMode  = m_capModeCombo->currentData().toInt();
    const uint32_t maxRate = (capMode == 0) ? 100000U : 200000U;
    return static_cast<uint32_t>(std::clamp(ideal, 1000.0, static_cast<double>(maxRate)));
}

void MainWindow::syncAutoSampleRate()
{
    if (m_sampleRateCombo->currentData().toUInt() == 0U) {
        onScopeSettingsChanged();
    }
}

/* ============================================================================
 * Connection & Presets
 * ============================================================================ */

void MainWindow::scanEndpoints()
{
    const int transport = m_transportCombo->currentData().toInt();
    m_endpointCombo->clear();

    if (transport == 2) {
#if defined(_WIN32) || defined(WIN32)
        for (int i = 1; i <= 16; ++i) {
            m_endpointCombo->addItem(QStringLiteral("COM%1").arg(i));
        }
#else
        QDir devDir(QStringLiteral("/dev"));
        const QStringList acms = devDir.entryList({ QStringLiteral("ttyACM*"), QStringLiteral("ttyUSB*") }, QDir::System);
        for (const QString &name : acms) {
            m_endpointCombo->addItem(QStringLiteral("/dev/") + name);
        }
        if (m_endpointCombo->count() == 0) {
            m_endpointCombo->addItem(QStringLiteral("/dev/ttyACM0"));
        }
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
    if (transport == 2) return ep; /* /dev/ttyACM0 or COM3 handled directly by omni_connect */
    if (!ep.contains(QLatin1Char(':'))) ep += QStringLiteral(":15555");
    return (transport == 1 ? QStringLiteral("ztcp://") : QStringLiteral("zudp://")) + ep;
}

void MainWindow::connectUri(const QString &uri)
{
    QString u = uri.trimmed();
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

void MainWindow::setInitialPreset(const QString &presetName)
{
    m_initialPreset = presetName.trimmed().toLower();
}

void MainWindow::setAutoLoopbackTest(bool enable, bool exitOnDone)
{
    m_autoLoopback = enable;
    m_exitOnDone   = exitOnDone;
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

    const QString uri = buildConnectUri();
    m_connectBtn->setEnabled(false);
    setBadgeStyle(m_connBadge, QStringLiteral("badgeRunning"), QStringLiteral("CONNECTING..."));
    onScopeSettingsChanged();
    QMetaObject::invokeMethod(m_worker, "setJ5SilkscreenMapping", Qt::QueuedConnection,
                              Q_ARG(bool, m_j5MapChk->isChecked()));
    QMetaObject::invokeMethod(m_worker, "connectBoard", Qt::QueuedConnection,
                              Q_ARG(QString, uri));
}

void MainWindow::onStopAllClicked()
{
    m_syncingUi = true;
    m_ch[0].enableBtn->setChecked(false);
    m_ch[1].enableBtn->setChecked(false);
    m_syncingUi = false;
    if (m_connected) {
        QMetaObject::invokeMethod(m_worker, "stopAllOutputs", Qt::QueuedConnection);
    }
}

void MainWindow::onRunLoopbackClicked()
{
    if (!m_connected) return;
    m_loopbackBtn->setEnabled(false);
    statusBar()->showMessage(QStringLiteral("Running Dual-Channel DAC0->ADC0 & DAC1->ADC1 Loopback Self-Test..."));
    QMetaObject::invokeMethod(m_worker, "runLoopbackTest", Qt::QueuedConnection);
}

void MainWindow::onToggleTheme()
{
    m_darkTheme = !m_darkTheme;
    applyStyles();
}

void MainWindow::onJ5MapToggled(bool checked)
{
    updateChannelLabels();
    if (m_worker) {
        QMetaObject::invokeMethod(m_worker, "setJ5SilkscreenMapping", Qt::QueuedConnection,
                                  Q_ARG(bool, checked));
    }
}

void MainWindow::onScopeViewChanged(int)
{
    const auto mode = static_cast<ScopeViewMode>(m_viewModeCombo->currentData().toInt());
    m_scope->setViewMode(mode);
    if (mode == SCOPE_VIEW_XY && m_capModeCombo->currentData().toInt() != 0) {
        m_capModeCombo->setCurrentIndex(0); /* Force Dual ADC0+ADC1 for XY Lissajous */
    }
}

void MainWindow::onScopeRunToggled(bool checked)
{
    m_scopeRunBtn->setText(checked ? QStringLiteral("Live: ON") : QStringLiteral("Paused"));
    m_scopeRunBtn->setObjectName(checked ? QStringLiteral("activeBtn") : QString());
    m_scopeRunBtn->style()->unpolish(m_scopeRunBtn);
    m_scopeRunBtn->style()->polish(m_scopeRunBtn);
    QMetaObject::invokeMethod(m_worker, "setScopeRunning", Qt::QueuedConnection,
                              Q_ARG(bool, checked));
}

void MainWindow::onScopeSingleClicked()
{
    if (!m_connected) return;
    QMetaObject::invokeMethod(m_worker, "captureSingle", Qt::QueuedConnection);
}

void MainWindow::onScopeSettingsChanged()
{
    const int capMode = m_capModeCombo->currentData().toInt();
    const int count   = (capMode == 0) ? 256 : 512;
    const uint32_t fs = computeDesiredSampleRateHz();
    QMetaObject::invokeMethod(m_worker, "setScopeSettings", Qt::QueuedConnection,
                              Q_ARG(int, capMode),
                              Q_ARG(uint32_t, fs),
                              Q_ARG(int, count),
                              Q_ARG(int, 130));
}

void MainWindow::onTriggerSettingsChanged()
{
    const auto mode = static_cast<ScopeTriggerMode>(m_trigModeCombo->currentData().toInt());
    const int  src  = m_trigSrcCombo->currentData().toInt();
    const float lvl = static_cast<float>(m_trigLevelSpin->value());
    m_scope->setTriggerSettings(mode, src, lvl);
}

void MainWindow::onTriggerLevelDragged(float levelV)
{
    m_trigLevelSpin->blockSignals(true);
    m_trigLevelSpin->setValue(static_cast<double>(levelV));
    m_trigLevelSpin->blockSignals(false);
}

/* ============================================================================
 * Quick Dual-Channel Presets
 * ============================================================================ */

void MainWindow::onPresetSineSquare()
{
    ChannelGenConfig c0;
    c0.boardChannel = 0; c0.enabled = true; c0.shape = OMNI_DAC_WAVE_SINE;
    c0.freqHz = 1000.0; c0.ampVpp = 2.40; c0.offsetV = 1.65; c0.phaseDeg = 0.0;

    ChannelGenConfig c1;
    c1.boardChannel = 1; c1.enabled = true; c1.shape = OMNI_DAC_WAVE_SQUARE;
    c1.freqHz = 2000.0; c1.ampVpp = 2.20; c1.offsetV = 1.65; c1.dutyPct = 50.0;

    applyChannelToControls(0, c0);
    applyChannelToControls(1, c1);
    m_viewModeCombo->setCurrentIndex(0);
    sendBothChannelsToWorker();
}

void MainWindow::onPresetDualSineQuad()
{
    ChannelGenConfig c0;
    c0.boardChannel = 0; c0.enabled = true; c0.shape = OMNI_DAC_WAVE_SINE;
    c0.freqHz = 1000.0; c0.ampVpp = 2.40; c0.offsetV = 1.65; c0.phaseDeg = 0.0;

    ChannelGenConfig c1;
    c1.boardChannel = 1; c1.enabled = true; c1.shape = OMNI_DAC_WAVE_SINE;
    c1.freqHz = 1000.0; c1.ampVpp = 2.40; c1.offsetV = 1.65; c1.phaseDeg = 90.0;

    applyChannelToControls(0, c0);
    applyChannelToControls(1, c1);
    m_viewModeCombo->setCurrentIndex(2); /* X-Y Lissajous Circle! */
    sendBothChannelsToWorker();
}

void MainWindow::onPresetLissajous32()
{
    ChannelGenConfig c0;
    c0.boardChannel = 0; c0.enabled = true; c0.shape = OMNI_DAC_WAVE_SINE;
    c0.freqHz = 1500.0; c0.ampVpp = 2.40; c0.offsetV = 1.65; c0.phaseDeg = 0.0;

    ChannelGenConfig c1;
    c1.boardChannel = 1; c1.enabled = true; c1.shape = OMNI_DAC_WAVE_SINE;
    c1.freqHz = 1000.0; c1.ampVpp = 2.40; c1.offsetV = 1.65; c1.phaseDeg = 45.0;

    applyChannelToControls(0, c0);
    applyChannelToControls(1, c1);
    m_viewModeCombo->setCurrentIndex(2);
    sendBothChannelsToWorker();
}

void MainWindow::onPresetEcgTriangle()
{
    ChannelGenConfig c0;
    c0.boardChannel = 0; c0.enabled = true; c0.shape = OMNI_DAC_WAVE_CUSTOM;
    c0.freqHz = 500.0; c0.customLut = generateLutPreset(QStringLiteral("ecg"), 256);

    ChannelGenConfig c1;
    c1.boardChannel = 1; c1.enabled = true; c1.shape = OMNI_DAC_WAVE_TRIANGLE;
    c1.freqHz = 1000.0; c1.ampVpp = 2.20; c1.offsetV = 1.65;

    applyChannelToControls(0, c0);
    applyChannelToControls(1, c1);
    m_viewModeCombo->setCurrentIndex(0);
    sendBothChannelsToWorker();
}

void MainWindow::onPresetDcDual()
{
    ChannelGenConfig c0;
    c0.boardChannel = 0; c0.enabled = true; c0.shape = OMNI_DAC_WAVE_DC; c0.offsetV = 1.00;

    ChannelGenConfig c1;
    c1.boardChannel = 1; c1.enabled = true; c1.shape = OMNI_DAC_WAVE_DC; c1.offsetV = 2.50;

    applyChannelToControls(0, c0);
    applyChannelToControls(1, c1);
    m_viewModeCombo->setCurrentIndex(0);
    sendBothChannelsToWorker();
}

void MainWindow::onShowPinoutHelp()
{
    QMessageBox::information(
        this,
        QStringLiteral("OmniPy J5 2x4 Analog Connector Pinout"),
        QStringLiteral(
            "<b>OmniPy STM32F429 Gen3 (wifi_omnipy_v105C) — J5 2x4 Analog Header</b><br><br>"
            "• <b>DAC0</b> (J5 Pin 2 · STM32 PA5 / DAC_OUT2) &lt;--jumper--&gt; <b>ADC0</b> (J5 Pins 5-6 · STM32 PC0 / ADC1_IN10)<br>"
            "• <b>DAC1</b> (J5 Pins 4 &amp; 7 · STM32 PA4 / DAC_OUT1) &lt;--jumper--&gt; <b>ADC1</b> (J5 Pin 8 · STM32 PC1 / ADC2_IN11)<br><br>"
            "<b>Capabilities:</b><br>"
            "• Dual independent 12-bit DAC outputs (0.000 V – 3.300 V) driven by 50 kHz STM32 TIM6 DDS.<br>"
            "• Supports Sine, Square/PWM, Triangle, Sawtooth, Reverse Sawtooth, Precision DC, and 256-pt Custom LUT.<br>"
            "• Synchronized Dual-Channel ADC Burst Capture up to 100 kHz/ch (200 kHz single channel) with live Time, FFT, and X-Y Lissajous views."));
}

/* ============================================================================
 * Export CSV / PNG / Log
 * ============================================================================ */

void MainWindow::onExportCsv()
{
    if (m_lastFrame.adc0Volts.isEmpty() && m_lastFrame.adc1Volts.isEmpty()) {
        QMessageBox::information(this, QStringLiteral("No Data"), QStringLiteral("Capture a waveform before exporting CSV."));
        return;
    }

    const QString path = QFileDialog::getSaveFileName(
        this, QStringLiteral("Export Captured Waveform CSV"),
        m_lastDir + QStringLiteral("/omnipy_scope_capture.csv"),
        QStringLiteral("CSV Files (*.csv);;All Files (*)"));
    if (path.isEmpty()) return;
    m_lastDir = QFileInfo(path).absolutePath();

    QFile f(path);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Text)) {
        QMessageBox::warning(this, QStringLiteral("Export Failed"), f.errorString());
        return;
    }

    QTextStream ts(&f);
    ts << "index,time_us,adc0_raw,adc0_volts,adc1_raw,adc1_volts\n";
    const int n = std::max(m_lastFrame.adc0Volts.size(), m_lastFrame.adc1Volts.size());
    const double fs = (m_lastFrame.actualRateHz > 0U) ? static_cast<double>(m_lastFrame.actualRateHz) : 10000.0;
    for (int i = 0; i < n; ++i) {
        const double tUs = static_cast<double>(i) * 1e6 / fs;
        const uint16_t r0 = (i < m_lastFrame.adc0Raw.size()) ? m_lastFrame.adc0Raw[i] : 0;
        const float    v0 = (i < m_lastFrame.adc0Volts.size()) ? m_lastFrame.adc0Volts[i] : 0.0f;
        const uint16_t r1 = (i < m_lastFrame.adc1Raw.size()) ? m_lastFrame.adc1Raw[i] : 0;
        const float    v1 = (i < m_lastFrame.adc1Volts.size()) ? m_lastFrame.adc1Volts[i] : 0.0f;
        ts << i << ',' << QString::number(tUs, 'f', 2) << ','
           << r0 << ',' << QString::number(static_cast<double>(v0), 'f', 5) << ','
           << r1 << ',' << QString::number(static_cast<double>(v1), 'f', 5) << '\n';
    }
    f.close();
    onLogMessage(SIGGEN_LOG_OK, QStringLiteral("Exported %1 samples to %2").arg(n).arg(path));
}

void MainWindow::onSaveScopePng()
{
    const QString path = QFileDialog::getSaveFileName(
        this, QStringLiteral("Save Scope Screenshot"),
        m_lastDir + QStringLiteral("/omnipy_scope.png"),
        QStringLiteral("PNG Image (*.png);;All Files (*)"));
    if (path.isEmpty()) return;
    m_lastDir = QFileInfo(path).absolutePath();

    if (m_scope->grab().save(path, "PNG")) {
        onLogMessage(SIGGEN_LOG_OK, QStringLiteral("Saved scope PNG to %1").arg(path));
    } else {
        QMessageBox::warning(this, QStringLiteral("Save Failed"), QStringLiteral("Could not save PNG to %1").arg(path));
    }
}

void MainWindow::onSaveLog()
{
    const QString path = QFileDialog::getSaveFileName(
        this, QStringLiteral("Save Activity Log"),
        m_lastDir + QStringLiteral("/signal_generator.log"),
        QStringLiteral("Log Files (*.log *.txt);;All Files (*)"));
    if (path.isEmpty()) return;
    m_lastDir = QFileInfo(path).absolutePath();

    QFile f(path);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Text)) return;
    QTextStream ts(&f);
    for (const auto &e : m_logEntries) {
        ts << '[' << e.timestamp << "] " << e.text << '\n';
    }
    f.close();
}

void MainWindow::onClearLog()
{
    m_logEntries.clear();
    m_logView->clear();
}

/* ============================================================================
 * Worker Callbacks
 * ============================================================================ */

void MainWindow::onConnectionChanged(bool connected, const QString &boardInfo, const QString &uri)
{
    m_connected = connected;
    m_connectBtn->setEnabled(true);

    if (connected) {
        m_connectBtn->setText(QStringLiteral("Disconnect"));
        QString shortVer = boardInfo.section(QLatin1Char(' '), 0, 0);
        if (shortVer.isEmpty()) shortVer = QStringLiteral("ONLINE");
        setBadgeStyle(m_connBadge, QStringLiteral("badgePass"), QStringLiteral("CONNECTED · %1").arg(shortVer));
        statusBar()->showMessage(QStringLiteral("Connected to %1 (%2)").arg(uri, boardInfo));

        if (m_autoLoopback) {
            m_autoLoopback = false;
            onRunLoopbackClicked();
        } else if (!m_initialPreset.isEmpty()) {
            const QString p = m_initialPreset;
            m_initialPreset.clear();
            if (p == QStringLiteral("quad")) onPresetDualSineQuad();
            else if (p == QStringLiteral("ecg")) onPresetEcgTriangle();
            else if (p == QStringLiteral("lissajous")) onPresetLissajous32();
            else if (p == QStringLiteral("dc")) onPresetDcDual();
            else onPresetSineSquare();
        }
    } else {
        m_connectBtn->setText(QStringLiteral("Connect"));
        setBadgeStyle(m_connBadge, QStringLiteral("badgeMuted"), QStringLiteral("DISCONNECTED"));
        setBadgeStyle(m_ch[0].statusBadge, QStringLiteral("badgeMuted"), QStringLiteral("IDLE"));
        setBadgeStyle(m_ch[1].statusBadge, QStringLiteral("badgeMuted"), QStringLiteral("IDLE"));
        statusBar()->showMessage(QStringLiteral("Disconnected."));
        if (m_exitOnDone) {
            m_exitCode = 1;
            QApplication::quit();
        }
    }
    updateUiEnabledState();
}

void MainWindow::onChannelApplied(int boardChannel, bool active, const QString &detail)
{
    if (boardChannel < 0 || boardChannel > 1) return;
    ChannelUiControls &c = m_ch[boardChannel];
    c.activeOnHw = active;
    if (c.enableBtn->isChecked() != active) {
        m_syncingUi = true;
        c.enableBtn->setChecked(active);
        m_syncingUi = false;
    }
    if (active) {
        setBadgeStyle(c.statusBadge, QStringLiteral("badgePass"), detail);
    } else {
        setBadgeStyle(c.statusBadge, QStringLiteral("badgeMuted"), detail.isEmpty() ? QStringLiteral("OFF") : detail);
    }
}

void MainWindow::onScopeFrameReady(const ScopeCaptureFrame &frame)
{
    m_lastFrame = frame;
    m_scope->setFrame(frame);

    auto fmtStats = [](const ChannelStats &s) -> QString {
        if (!s.valid) return QStringLiteral("(channel inactive)");
        QString freqStr = (s.estFreqHz > 0.5f)
                              ? QStringLiteral("%1 Hz").arg(static_cast<double>(s.estFreqHz), 0, 'f', 1)
                              : QStringLiteral("DC");
        QString fftStr = (s.peakFftHz > 0.5f)
                             ? QStringLiteral(" (FFT %1 Hz)").arg(static_cast<double>(s.peakFftHz), 0, 'f', 1)
                             : QString();
        return QStringLiteral("Vpp: %1 V  |  Mean: %2 V  |  Vrms(AC): %3 V  |  Min/Max: %4 / %5 V  |  Freq: %6%7")
            .arg(static_cast<double>(s.vppV), 0, 'f', 3)
            .arg(static_cast<double>(s.meanV), 0, 'f', 3)
            .arg(static_cast<double>(s.vrmsAcV), 0, 'f', 3)
            .arg(static_cast<double>(s.minV), 0, 'f', 3)
            .arg(static_cast<double>(s.maxV), 0, 'f', 3)
            .arg(freqStr, fftStr);
    };

    m_measCh0Line->setText(fmtStats(frame.stats0));
    m_measCh1Line->setText(fmtStats(frame.stats1));

    m_sysTelemetryLbl->setText(
        QStringLiteral("Actual Fs: %1 Hz/ch (%2 us burst)  |  Capture: %3 FPS (frame #%4)  |  TIM6 DDS: %5 Hz  |  STM32 Die Temp: %6 °C")
            .arg(frame.actualRateHz)
            .arg(frame.durationUs)
            .arg(static_cast<double>(frame.captureFps), 0, 'f', 1)
            .arg(frame.seq)
            .arg(frame.ddsRateHz)
            .arg(static_cast<double>(frame.chipTempC), 0, 'f', 1));

    if (!m_screenshotPath.isEmpty() && !m_screenshotTaken && frame.seq >= 2) {
        m_screenshotTaken = true;
        QTimer::singleShot(150, this, [this]() {
            this->grab().save(m_screenshotPath, "PNG");
            onLogMessage(SIGGEN_LOG_OK, QStringLiteral("Saved GUI screenshot to %1").arg(m_screenshotPath));
        });
    }
}

void MainWindow::onLoopbackTestFinished(const LoopbackTestReport &report)
{
    m_loopbackBtn->setEnabled(m_connected);
    statusBar()->showMessage(report.summary, 10000);

    if (m_exitOnDone) {
        m_exitCode = report.passed ? 0 : 1;
        if (!m_screenshotPath.isEmpty()) {
            this->grab().save(m_screenshotPath, "PNG");
        }
        QTimer::singleShot(300, qApp, &QApplication::quit);
    }
}

/* ============================================================================
 * Theme, Labels, Settings, Activity Log
 * ============================================================================ */

void MainWindow::updateChannelLabels()
{
    const bool j5 = m_j5MapChk->isChecked();
    if (j5) {
        m_ch[0].box->setTitle(QStringLiteral("CH0 — DAC0 (J5.2 / PA5)  →  ADC0 (PC0)"));
        m_ch[1].box->setTitle(QStringLiteral("CH1 — DAC1 (J5.4,7 / PA4)  →  ADC1 (PC1)"));
        m_measCh0Title->setText(QStringLiteral("ADC0 (PC0 ← DAC0):"));
        m_measCh1Title->setText(QStringLiteral("ADC1 (PC1 ← DAC1):"));
        m_scope->setChannelLabels(QStringLiteral("ADC0 (PC0 ← DAC0)"), QStringLiteral("ADC1 (PC1 ← DAC1)"));
    } else {
        m_ch[0].box->setTitle(QStringLiteral("CH0 — STM32 DAC1 (PA4)  →  ADC1 (PC0)"));
        m_ch[1].box->setTitle(QStringLiteral("CH1 — STM32 DAC2 (PA5)  →  ADC2 (PC1)"));
        m_measCh0Title->setText(QStringLiteral("ADC1 (PC0 ← DAC1):"));
        m_measCh1Title->setText(QStringLiteral("ADC2 (PC1 ← DAC2):"));
        m_scope->setChannelLabels(QStringLiteral("ADC1 (PC0 ← DAC1)"), QStringLiteral("ADC2 (PC1 ← DAC2)"));
    }
}

void MainWindow::updateUiEnabledState()
{
    m_transportCombo->setEnabled(!m_connected);
    m_endpointCombo->setEnabled(!m_connected);
    m_loopbackBtn->setEnabled(m_connected);
    m_stopAllBtn->setEnabled(m_connected);
    m_scopeSingleBtn->setEnabled(m_connected);
    for (int i = 0; i < 2; ++i) {
        m_ch[i].applyBtn->setEnabled(m_connected);
        m_ch[i].enableBtn->setEnabled(m_connected);
    }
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
    if (m_scope) {
        m_scope->setDarkTheme(m_darkTheme);
    }

    if (m_darkTheme) {
        setStyleSheet(QStringLiteral(
            "QMainWindow { background: #0f172a; color: #e2e8f0; }"
            "QWidget { color: #e2e8f0; font-size: 12px; }"
            "QScrollArea, QWidget#leftPane { background: #0f172a; }"
            "QMenuBar { background: #1e293b; color: #e2e8f0; border-bottom: 1px solid #334155; }"
            "QMenuBar::item:selected { background: #2563eb; color: #ffffff; }"
            "QMenu { background: #1e293b; color: #e2e8f0; border: 1px solid #334155; }"
            "QMenu::item:selected { background: #2563eb; color: #ffffff; }"
            "QGroupBox { border: 1px solid #334155; border-radius: 6px; margin-top: 10px; padding-top: 6px; font-weight: bold; color: #38bdf8; background: #111827; }"
            "QGroupBox::title { subcontrol-origin: margin; left: 10px; padding: 0 5px; }"
            "QGroupBox#ch0Box { border-color: #0284c7; color: #38bdf8; }"
            "QGroupBox#ch1Box { border-color: #c2410c; color: #fb923c; }"
            "QLineEdit, QComboBox, QSpinBox, QDoubleSpinBox, QPlainTextEdit { background: #1e293b; border: 1px solid #475569; border-radius: 4px; padding: 3px 6px; color: #f8fafc; }"
            "QComboBox QAbstractItemView { background: #1e293b; color: #f8fafc; selection-background-color: #2563eb; }"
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
            "QLabel#ch0Title { color: #38bdf8; font-weight: bold; }"
            "QLabel#ch1Title { color: #fb923c; font-weight: bold; }"
            "QCheckBox#ch0Chk { color: #38bdf8; font-weight: bold; }"
            "QCheckBox#ch1Chk { color: #fb923c; font-weight: bold; }"
            "QLabel#monoLabel { font-family: monospace; color: #f1f5f9; }"
            "QLabel#subtleLabel { color: #94a3b8; font-size: 11px; }"
            "QPlainTextEdit#monoBox { font-family: monospace; font-size: 11px; background: #090e1a; }"
            "QStatusBar { background: #1e293b; color: #cbd5e1; border-top: 1px solid #334155; }"
        ));
    } else {
        setStyleSheet(QStringLiteral(
            "QMainWindow { background: #f1f5f9; color: #0f172a; }"
            "QWidget { color: #0f172a; font-size: 12px; }"
            "QScrollArea, QWidget#leftPane { background: #f1f5f9; }"
            "QMenuBar { background: #ffffff; color: #0f172a; border-bottom: 1px solid #cbd5e1; }"
            "QMenuBar::item:selected { background: #dbeafe; color: #1e3a8a; }"
            "QMenu { background: #ffffff; color: #0f172a; border: 1px solid #cbd5e1; }"
            "QMenu::item:selected { background: #2563eb; color: #ffffff; }"
            "QGroupBox { border: 1px solid #cbd5e1; border-radius: 6px; margin-top: 10px; padding-top: 6px; font-weight: bold; color: #1d4ed8; background: #ffffff; }"
            "QGroupBox::title { subcontrol-origin: margin; left: 10px; padding: 0 5px; }"
            "QGroupBox#ch0Box { border-color: #93c5fd; color: #1d4ed8; }"
            "QGroupBox#ch1Box { border-color: #fdba74; color: #c2410c; }"
            "QLineEdit, QComboBox, QSpinBox, QDoubleSpinBox, QPlainTextEdit { background: #ffffff; border: 1px solid #94a3b8; border-radius: 4px; padding: 3px 6px; color: #0f172a; }"
            "QComboBox QAbstractItemView { background: #ffffff; color: #0f172a; selection-background-color: #2563eb; selection-color: #ffffff; }"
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
            "QLabel#ch0Title { color: #1d4ed8; font-weight: bold; }"
            "QLabel#ch1Title { color: #c2410c; font-weight: bold; }"
            "QCheckBox#ch0Chk { color: #1d4ed8; font-weight: bold; }"
            "QCheckBox#ch1Chk { color: #c2410c; font-weight: bold; }"
            "QLabel#monoLabel { font-family: monospace; color: #0f172a; }"
            "QLabel#subtleLabel { color: #475569; font-size: 11px; }"
            "QPlainTextEdit#monoBox { font-family: monospace; font-size: 11px; background: #f8fafc; }"
            "QStatusBar { background: #e2e8f0; color: #334155; border-top: 1px solid #cbd5e1; }"
        ));
    }
    rebuildLogView();
}

void MainWindow::renderLogEntry(const LogEntry &entry)
{
    const char *tsCol = "#64748b";
    const char *txCol = m_darkTheme ? "#e2e8f0" : "#0f172a";
    const char *lvlCol = m_darkTheme ? "#cbd5e1" : "#334155";
    const char *lvlStr = "INFO";

    switch (entry.level) {
    case SIGGEN_LOG_DEBUG: lvlCol = "#64748b"; lvlStr = "DBG "; break;
    case SIGGEN_LOG_INFO:  lvlCol = m_darkTheme ? "#38bdf8" : "#0284c7"; lvlStr = "INFO"; break;
    case SIGGEN_LOG_OK:    lvlCol = m_darkTheme ? "#4ade80" : "#15803d"; lvlStr = "OK  "; break;
    case SIGGEN_LOG_WARN:  lvlCol = m_darkTheme ? "#facc15" : "#b45309"; lvlStr = "WARN"; break;
    case SIGGEN_LOG_ERROR: lvlCol = m_darkTheme ? "#f87171" : "#dc2626"; lvlStr = "ERR "; break;
    default: break;
    }

    QString html = QStringLiteral("<span style='color:%1;'>[%2]</span> "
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
    if (m_logEntries.size() >= 1500) m_logEntries.removeFirst();
    m_logEntries.push_back(e);
    renderLogEntry(e);
}

void MainWindow::loadSettings()
{
    QSettings s(QStringLiteral("OmniPy"), QStringLiteral("signal_generator_gui"));
    int tIdx = s.value(QStringLiteral("transport"), 0).toInt();
    if (tIdx >= 0 && tIdx < m_transportCombo->count()) m_transportCombo->setCurrentIndex(tIdx);
    scanEndpoints();
    QString ep = s.value(QStringLiteral("endpoint")).toString();
    if (!ep.isEmpty()) m_endpointCombo->setCurrentText(ep);
    m_j5MapChk->setChecked(s.value(QStringLiteral("j5SilkscreenMap"), true).toBool());
    m_darkTheme = s.value(QStringLiteral("darkTheme"), false).toBool();
    m_lastDir   = s.value(QStringLiteral("lastDir")).toString();
}

void MainWindow::saveSettings()
{
    QSettings s(QStringLiteral("OmniPy"), QStringLiteral("signal_generator_gui"));
    s.setValue(QStringLiteral("transport"),       m_transportCombo->currentIndex());
    s.setValue(QStringLiteral("endpoint"),        m_endpointCombo->currentText());
    s.setValue(QStringLiteral("j5SilkscreenMap"), m_j5MapChk->isChecked());
    s.setValue(QStringLiteral("darkTheme"),       m_darkTheme);
    s.setValue(QStringLiteral("lastDir"),         m_lastDir);
}
