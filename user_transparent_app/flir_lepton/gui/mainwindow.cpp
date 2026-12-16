#include "mainwindow.hpp"

#include <QCheckBox>
#include <QComboBox>
#include <QDateTime>
#include <QFileDialog>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSettings>
#include <QStatusBar>
#include <QVBoxLayout>
#include <QWidget>

MainWindow::MainWindow(QWidget *parent)
    : QMainWindow(parent)
    , m_worker(new ThermalWorker(this))
{
    setWindowTitle(QStringLiteral("OmniPy RT Gen3 — FLIR Lepton Thermal Camera (SPI3 + I2C1)"));
    resize(1080, 680);

    buildUi();

    QSettings settings(QStringLiteral("OmniPy"), QStringLiteral("flir_thermal_gui"));
    m_darkTheme = settings.value(QStringLiteral("darkTheme"), false).toBool();
    applyTheme(m_darkTheme);

    connect(m_worker, &ThermalWorker::connectedChanged, this, &MainWindow::onConnectedChanged);
    connect(m_worker, &ThermalWorker::frameReady,       this, &MainWindow::onFrameReady);
    connect(m_worker, &ThermalWorker::logMessage,       this, &MainWindow::onLogMessage);
    connect(m_worker, &ThermalWorker::errorOccurred,    this, &MainWindow::onErrorOccurred);

    updateControlStates();
}

MainWindow::~MainWindow()
{
    m_worker->stopAndDisconnect();
}

void MainWindow::buildUi()
{
    auto *central = new QWidget(this);
    auto *rootLayout = new QVBoxLayout(central);
    rootLayout->setSpacing(8);
    rootLayout->setContentsMargins(10, 10, 10, 10);

    /* ---- Top Connection & Action Bar ---- */
    auto *topBox = new QGroupBox(QStringLiteral("Connection & Capture Controls (Z-Protocol -> STM32 I2C1 + SPI3)"), central);
    auto *topVBox = new QVBoxLayout(topBox);

    auto *row1 = new QHBoxLayout();
    row1->addWidget(new QLabel(QStringLiteral("Board URI / IP:"), topBox));
    m_uriEdit = new QLineEdit(QStringLiteral("zudp://192.168.0.213:15555"), topBox);
    m_uriEdit->setToolTip(QStringLiteral("Examples: zudp://192.168.0.213:15555, ztcp://192.168.0.7:15555, /dev/ttyACM0, COM3"));
    m_uriEdit->setMinimumWidth(220);
    row1->addWidget(m_uriEdit, 2);

    row1->addWidget(new QLabel(QStringLiteral("Capture Mode:"), topBox));
    m_modeCombo = new QComboBox(topBox);
    m_modeCombo->addItem(QStringLiteral("Auto (SPI3 VoSPI -> FW Fallback)"), static_cast<int>(FLIR_CAPTURE_AUTO));
    m_modeCombo->addItem(QStringLiteral("Strict Raw SPI3 VoSPI + I2C1"),     static_cast<int>(FLIR_CAPTURE_SPI3_ONLY));
    m_modeCombo->addItem(QStringLiteral("Firmware Frame Pull + I2C1"),       static_cast<int>(FLIR_CAPTURE_FW_FRAME));
    row1->addWidget(m_modeCombo);

    row1->addWidget(new QLabel(QStringLiteral("SPI3 SCK:"), topBox));
    m_spiClockCombo = new QComboBox(topBox);
    m_spiClockCombo->addItem(QStringLiteral("5.25 MHz (Default)"), 5250000U);
    m_spiClockCombo->addItem(QStringLiteral("10.5 MHz"),           10500000U);
    m_spiClockCombo->addItem(QStringLiteral("2.625 MHz"),          2625000U);
    m_spiClockCombo->addItem(QStringLiteral("1.3125 MHz"),         1312500U);
    row1->addWidget(m_spiClockCombo);

    m_connectBtn = new QPushButton(QStringLiteral("Connect"), topBox);
    m_connectBtn->setMinimumWidth(110);
    row1->addWidget(m_connectBtn);

    m_themeBtn = new QPushButton(QStringLiteral("Dark Theme"), topBox);
    m_themeBtn->setToolTip(QStringLiteral("Switch between Light and Dark application themes"));
    row1->addWidget(m_themeBtn);
    topVBox->addLayout(row1);

    auto *row2 = new QHBoxLayout();
    m_streamBtn = new QPushButton(QStringLiteral("Pause Live"), topBox);
    m_streamBtn->setCheckable(true);
    m_streamBtn->setChecked(true);
    row2->addWidget(m_streamBtn);

    m_singleBtn = new QPushButton(QStringLiteral("Single Frame"), topBox);
    row2->addWidget(m_singleBtn);

    m_ffcBtn = new QPushButton(QStringLiteral("Trigger FFC (I2C1)"), topBox);
    row2->addWidget(m_ffcBtn);

    m_scanI2cBtn = new QPushButton(QStringLiteral("Scan I2C1 Bus"), topBox);
    row2->addWidget(m_scanI2cBtn);

    m_saveBtn = new QPushButton(QStringLiteral("Save Snapshot (PNG/BMP/CSV)"), topBox);
    row2->addWidget(m_saveBtn);

    row2->addStretch(1);

    row2->addWidget(new QLabel(QStringLiteral("Palette:"), topBox));
    m_paletteCombo = new QComboBox(topBox);
    m_paletteCombo->addItem(QStringLiteral("Calibrated (0 - 102.3 C)"), static_cast<int>(THERMAL_PALETTE_CALIBRATED));
    m_paletteCombo->addItem(QStringLiteral("Dynamic Auto-Range"),       static_cast<int>(THERMAL_PALETTE_DYNAMIC));
    m_paletteCombo->addItem(QStringLiteral("Ironbow"),                  static_cast<int>(THERMAL_PALETTE_IRONBOW));
    m_paletteCombo->addItem(QStringLiteral("Grayscale"),                static_cast<int>(THERMAL_PALETTE_GRAYSCALE));
    row2->addWidget(m_paletteCombo);

    m_smoothCheck = new QCheckBox(QStringLiteral("Smooth"), topBox);
    m_smoothCheck->setChecked(true);
    row2->addWidget(m_smoothCheck);

    m_overlayCheck = new QCheckBox(QStringLiteral("Markers"), topBox);
    m_overlayCheck->setChecked(true);
    row2->addWidget(m_overlayCheck);

    topVBox->addLayout(row2);
    rootLayout->addWidget(topBox);

    /* ---- Main Split: Live Thermal Canvas + Telemetry Sidebar ---- */
    auto *midLayout = new QHBoxLayout();

    m_canvas = new ThermalCanvas(central);
    midLayout->addWidget(m_canvas, 3);

    auto *sideWidget = new QWidget(central);
    sideWidget->setMinimumWidth(310);
    sideWidget->setMaximumWidth(380);
    auto *sideLayout = new QVBoxLayout(sideWidget);
    sideLayout->setContentsMargins(0, 0, 0, 0);

    auto *telemBox = new QGroupBox(QStringLiteral("Live Sensor & Bus Telemetry"), sideWidget);
    auto *form = new QFormLayout(telemBox);
    form->setLabelAlignment(Qt::AlignLeft);

    m_lblBoard    = new QLabel(QStringLiteral("Disconnected"), telemBox);
    m_lblI2cBus   = new QLabel(QStringLiteral("-"), telemBox);
    m_lblSource   = new QLabel(QStringLiteral("-"), telemBox);
    m_lblFps      = new QLabel(QStringLiteral("0.0 fps (Frame #0)"), telemBox);
    m_lblSpiInfo  = new QLabel(QStringLiteral("SPI3 Mode 3 (-)"), telemBox);
    m_lblVospi    = new QLabel(QStringLiteral("Rows: - | CRC err: 0 | Discards: 0"), telemBox);
    m_lblCciTemps = new QLabel(QStringLiteral("FPA: - | AUX: -"), telemBox);
    m_lblMinMax   = new QLabel(QStringLiteral("Min: - | Max: -"), telemBox);
    m_lblAvgCtr   = new QLabel(QStringLiteral("Avg: - | Center: -"), telemBox);
    m_lblHover    = new QLabel(QStringLiteral("Move cursor over thermal image"), telemBox);

    m_lblBoard->setWordWrap(true);
    m_lblI2cBus->setWordWrap(true);

    form->addRow(QStringLiteral("Board:"),       m_lblBoard);
    form->addRow(QStringLiteral("I2C1 Bus:"),    m_lblI2cBus);
    form->addRow(QStringLiteral("Source:"),      m_lblSource);
    form->addRow(QStringLiteral("Rate / Seq:"),  m_lblFps);
    form->addRow(QStringLiteral("SPI3 Config:"), m_lblSpiInfo);
    form->addRow(QStringLiteral("VoSPI Bus:"),   m_lblVospi);
    form->addRow(QStringLiteral("I2C1 CCI:"),    m_lblCciTemps);
    form->addRow(QStringLiteral("Min / Max:"),   m_lblMinMax);
    form->addRow(QStringLiteral("Avg / Ctr:"),   m_lblAvgCtr);
    form->addRow(QStringLiteral("Cursor:"),      m_lblHover);
    sideLayout->addWidget(telemBox);

    auto *logBoxGroup = new QGroupBox(QStringLiteral("Driver & Bus Log"), sideWidget);
    auto *logLayout = new QVBoxLayout(logBoxGroup);
    m_logBox = new QPlainTextEdit(logBoxGroup);
    m_logBox->setReadOnly(true);
    m_logBox->setMaximumBlockCount(300);
    logLayout->addWidget(m_logBox);
    sideLayout->addWidget(logBoxGroup, 1);

    midLayout->addWidget(sideWidget, 1);
    rootLayout->addLayout(midLayout, 1);

    setCentralWidget(central);
    statusBar()->showMessage(QStringLiteral("Ready — enter OmniPy IP/URI and click Connect."));

    QMenu *viewMenu = menuBar()->addMenu(QStringLiteral("&View"));
    QAction *actLight = viewMenu->addAction(QStringLiteral("&Light Theme"));
    QAction *actDark  = viewMenu->addAction(QStringLiteral("&Dark Theme"));
    connect(actLight, &QAction::triggered, this, [this]() { applyTheme(false); });
    connect(actDark,  &QAction::triggered, this, [this]() { applyTheme(true); });

    /* Signals */
    connect(m_connectBtn,   &QPushButton::clicked,  this, &MainWindow::onConnectClicked);
    connect(m_themeBtn,     &QPushButton::clicked,  this, &MainWindow::onToggleTheme);
    connect(m_streamBtn,    &QPushButton::toggled,  this, &MainWindow::onStreamToggled);
    connect(m_singleBtn,    &QPushButton::clicked,  this, &MainWindow::onSingleFrameClicked);
    connect(m_ffcBtn,       &QPushButton::clicked,  this, &MainWindow::onFfcClicked);
    connect(m_scanI2cBtn,   &QPushButton::clicked,  this, &MainWindow::onScanI2cClicked);
    connect(m_saveBtn,      &QPushButton::clicked,  this, &MainWindow::onSaveSnapshotClicked);
    connect(m_paletteCombo, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, &MainWindow::onPaletteChanged);
    connect(m_modeCombo,    QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, &MainWindow::onCaptureModeChanged);
    connect(m_spiClockCombo, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, &MainWindow::onSpiClockChanged);
    connect(m_smoothCheck,  &QCheckBox::toggled, m_canvas, &ThermalCanvas::setSmoothScaling);
    connect(m_overlayCheck, &QCheckBox::toggled, m_canvas, &ThermalCanvas::setShowOverlays);
    connect(m_canvas, &ThermalCanvas::hoverTemperatureChanged, this, &MainWindow::onHoverTempChanged);
}

void MainWindow::onToggleTheme()
{
    applyTheme(!m_darkTheme);
}

void MainWindow::applyTheme(bool dark)
{
    m_darkTheme = dark;
    QSettings settings(QStringLiteral("OmniPy"), QStringLiteral("flir_thermal_gui"));
    settings.setValue(QStringLiteral("darkTheme"), dark);

    if (m_themeBtn) {
        m_themeBtn->setText(dark ? QStringLiteral("Light Theme") : QStringLiteral("Dark Theme"));
    }

    if (dark) {
        setStyleSheet(QStringLiteral(
            "QMainWindow, QWidget { background: #111827; color: #e5e7eb; font-size: 12px; }"
            "QMenuBar { background: #0f172a; color: #e5e7eb; border-bottom: 1px solid #263449; }"
            "QMenuBar::item:selected { background: #1e3a8a; }"
            "QMenu { background: #1e293b; color: #e5e7eb; border: 1px solid #334155; }"
            "QMenu::item:selected { background: #2563eb; color: #ffffff; }"
            "QGroupBox { border: 1px solid #2b3a4f; border-radius: 6px; margin-top: 10px; padding-top: 6px; font-weight: bold; color: #93c5fd; background: #162033; }"
            "QGroupBox::title { subcontrol-origin: margin; left: 10px; padding: 0 5px; }"
            "QLabel { background: transparent; color: #e5e7eb; }"
            "QCheckBox { background: transparent; color: #e5e7eb; }"
            "QLineEdit, QComboBox, QPlainTextEdit { background: #0b1220; border: 1px solid #334155; border-radius: 4px; padding: 4px 6px; color: #f8fafc; }"
            "QComboBox QAbstractItemView { background: #0f172a; color: #f8fafc; selection-background-color: #2563eb; }"
            "QPushButton { background: #1f304a; border: 1px solid #3b5377; border-radius: 4px; padding: 5px 10px; color: #f8fafc; font-weight: bold; }"
            "QPushButton:hover { background: #294061; }"
            "QPushButton:checked { background: #1d4ed8; border-color: #60a5fa; }"
            "QPushButton:disabled { background: #1a2234; color: #64748b; border-color: #253042; }"
            "QStatusBar { background: #0f172a; color: #cbd5e1; border-top: 1px solid #263449; }"
        ));
    } else {
        setStyleSheet(QStringLiteral(
            "QMainWindow, QWidget { background: #f4f6f9; color: #1e293b; font-size: 12px; }"
            "QMenuBar { background: #ffffff; color: #1e293b; border-bottom: 1px solid #cbd5e1; }"
            "QMenuBar::item:selected { background: #dbeafe; color: #1e3a8a; }"
            "QMenu { background: #ffffff; color: #1e293b; border: 1px solid #cbd5e1; }"
            "QMenu::item:selected { background: #2563eb; color: #ffffff; }"
            "QGroupBox { border: 1px solid #cbd5e1; border-radius: 6px; margin-top: 10px; padding-top: 6px; font-weight: bold; color: #1d4ed8; background: #ffffff; }"
            "QGroupBox::title { subcontrol-origin: margin; left: 10px; padding: 0 5px; }"
            "QLabel { background: transparent; color: #1e293b; }"
            "QCheckBox { background: transparent; color: #1e293b; }"
            "QLineEdit, QComboBox, QPlainTextEdit { background: #ffffff; border: 1px solid #94a3b8; border-radius: 4px; padding: 4px 6px; color: #0f172a; }"
            "QComboBox QAbstractItemView { background: #ffffff; color: #0f172a; selection-background-color: #2563eb; selection-color: #ffffff; }"
            "QPushButton { background: #e2e8f0; border: 1px solid #94a3b8; border-radius: 4px; padding: 5px 10px; color: #0f172a; font-weight: bold; }"
            "QPushButton:hover { background: #cbd5e1; }"
            "QPushButton:checked { background: #2563eb; border-color: #1d4ed8; color: #ffffff; }"
            "QPushButton:disabled { background: #f1f5f9; color: #94a3b8; border-color: #cbd5e1; }"
            "QStatusBar { background: #e2e8f0; color: #334155; border-top: 1px solid #cbd5e1; }"
        ));
    }
}

void MainWindow::setInitialOptions(const QString &uri,
                                   flir_capture_mode_t mode,
                                   thermal_palette_t palette,
                                   bool autoConnect)
{
    if (!uri.isEmpty()) {
        m_uriEdit->setText(uri);
    }
    for (int i = 0; i < m_modeCombo->count(); ++i) {
        if (m_modeCombo->itemData(i).toInt() == static_cast<int>(mode)) {
            m_modeCombo->setCurrentIndex(i);
            break;
        }
    }
    for (int i = 0; i < m_paletteCombo->count(); ++i) {
        if (m_paletteCombo->itemData(i).toInt() == static_cast<int>(palette)) {
            m_paletteCombo->setCurrentIndex(i);
            break;
        }
    }
    if (autoConnect) {
        onConnectClicked();
    }
}

uint32_t MainWindow::selectedSpiClockHz() const
{
    return m_spiClockCombo->currentData().toUInt();
}

flir_capture_mode_t MainWindow::selectedCaptureMode() const
{
    return static_cast<flir_capture_mode_t>(m_modeCombo->currentData().toInt());
}

thermal_palette_t MainWindow::selectedPalette() const
{
    return static_cast<thermal_palette_t>(m_paletteCombo->currentData().toInt());
}

void MainWindow::updateControlStates()
{
    m_uriEdit->setEnabled(!m_connected);
    m_connectBtn->setText(m_connected ? QStringLiteral("Disconnect") : QStringLiteral("Connect"));
    m_streamBtn->setEnabled(m_connected);
    m_singleBtn->setEnabled(m_connected);
    m_ffcBtn->setEnabled(m_connected);
    m_scanI2cBtn->setEnabled(m_connected);
    m_saveBtn->setEnabled(m_canvas->hasFrame());
}

void MainWindow::appendLog(const QString &line)
{
    const QString ts = QDateTime::currentDateTime().toString(QStringLiteral("HH:mm:ss"));
    m_logBox->appendPlainText(QStringLiteral("[%1] %2").arg(ts, line));
}

void MainWindow::onConnectClicked()
{
    if (m_connected || m_worker->isRunning()) {
        m_connectBtn->setEnabled(false);
        statusBar()->showMessage(QStringLiteral("Disconnecting..."));
        m_worker->stopAndDisconnect();
        m_connectBtn->setEnabled(true);
        return;
    }

    const QString uri = m_uriEdit->text().trimmed();
    if (uri.isEmpty()) {
        QMessageBox::warning(this, QStringLiteral("Missing Target"),
                             QStringLiteral("Enter an OmniPy IP address, Z-Protocol URI, or serial port."));
        return;
    }

    m_connectBtn->setEnabled(false);
    statusBar()->showMessage(QStringLiteral("Connecting to %1 ...").arg(uri));
    m_worker->connectAndStart(uri,
                              selectedCaptureMode(),
                              selectedSpiClockHz(),
                              m_streamBtn->isChecked());
}

void MainWindow::onStreamToggled(bool checked)
{
    m_streamBtn->setText(checked ? QStringLiteral("Pause Live") : QStringLiteral("Resume Live"));
    m_worker->setStreaming(checked);
}

void MainWindow::onSingleFrameClicked()
{
    if (m_streamBtn->isChecked()) {
        m_streamBtn->setChecked(false);
    }
    m_worker->requestSingleFrame();
}

void MainWindow::onFfcClicked()
{
    m_worker->requestFfc();
}

void MainWindow::onScanI2cClicked()
{
    m_worker->requestI2cScan();
}

void MainWindow::onSaveSnapshotClicked()
{
    if (!m_canvas->hasFrame()) return;

    const QString defName = QStringLiteral("flir_%1")
                                .arg(QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd_HHmmss")));
    const QString base = QFileDialog::getSaveFileName(
        this,
        QStringLiteral("Save Thermal Snapshot (saves .png, .bmp, and .csv)"),
        defName,
        QStringLiteral("PNG Image (*.png);;All Files (*)"));
    if (base.isEmpty()) return;

    QString prefix = base;
    if (prefix.endsWith(QStringLiteral(".png"), Qt::CaseInsensitive)) {
        prefix.chop(4);
    }

    const QString pngPath = prefix + QStringLiteral(".png");
    const QString bmpPath = prefix + QStringLiteral(".bmp");
    const QString csvPath = prefix + QStringLiteral(".csv");

    const QImage exportImg = m_canvas->renderExportImage(6);
    const bool okPng = exportImg.save(pngPath, "PNG");
    const bool okBmp = thermal_save_bmp(bmpPath.toUtf8().constData(),
                                        m_lastFrame.tempsC.constData(),
                                        static_cast<uint16_t>(m_lastFrame.width),
                                        static_cast<uint16_t>(m_lastFrame.height),
                                        selectedPalette(), 4U);
    const bool okCsv = thermal_save_csv(csvPath.toUtf8().constData(),
                                        m_lastFrame.tempsC.constData(),
                                        static_cast<uint16_t>(m_lastFrame.width),
                                        static_cast<uint16_t>(m_lastFrame.height));

    appendLog(QStringLiteral("Snapshot saved: PNG=%1, BMP=%2, CSV=%3 -> %4.*")
                  .arg(okPng ? QStringLiteral("OK") : QStringLiteral("FAIL"),
                       okBmp ? QStringLiteral("OK") : QStringLiteral("FAIL"),
                       okCsv ? QStringLiteral("OK") : QStringLiteral("FAIL"),
                       prefix));
    statusBar()->showMessage(QStringLiteral("Saved snapshot: %1 (.png/.bmp/.csv)").arg(prefix), 5000);
}

void MainWindow::onPaletteChanged(int /*index*/)
{
    m_canvas->setPalette(selectedPalette());
}

void MainWindow::onCaptureModeChanged(int /*index*/)
{
    m_worker->setCaptureMode(selectedCaptureMode());
    appendLog(QStringLiteral("Capture mode changed: %1").arg(m_modeCombo->currentText()));
}

void MainWindow::onSpiClockChanged(int /*index*/)
{
    m_worker->requestSpiClock(selectedSpiClockHz());
}

void MainWindow::onConnectedChanged(bool connected, const QString &boardVersion, const QString &i2cSummary)
{
    m_connected = connected;
    m_connectBtn->setEnabled(true);
    if (connected) {
        m_lblBoard->setText(boardVersion);
        m_lblI2cBus->setText(i2cSummary);
        statusBar()->showMessage(QStringLiteral("Connected: %1").arg(boardVersion));
    } else {
        m_lblBoard->setText(QStringLiteral("Disconnected"));
        statusBar()->showMessage(QStringLiteral("Disconnected."));
    }
    updateControlStates();
}

void MainWindow::onFrameReady(const ThermalFramePacket &frame)
{
    m_lastFrame = frame;
    m_canvas->setFrame(frame);
    m_saveBtn->setEnabled(true);

    m_lblSource->setText(QStringLiteral("%1%2")
                             .arg(frame.sourceLabel)
                             .arg(frame.radiometric ? QStringLiteral(" [Radiometric]") : QStringLiteral(" [Relative]")));
    m_lblFps->setText(QStringLiteral("%1 fps (Frame #%2)")
                          .arg(frame.fps, 0, 'f', 1)
                          .arg(frame.frameSeq));
    m_lblSpiInfo->setText(frame.actualSpiHz > 0U
                              ? QStringLiteral("SPI3 Mode 3 @ %1 MHz")
                                    .arg(static_cast<double>(frame.actualSpiHz) / 1e6, 0, 'f', 2)
                              : QStringLiteral("SPI3 inactive"));
    m_lblVospi->setText(QStringLiteral("Rows: %1/%2 | CRC err: %3 | Skipped: %4")
                            .arg(frame.vospiRows)
                            .arg(frame.height)
                            .arg(frame.vospiCrcErrs)
                            .arg(frame.vospiDiscards));
    m_lblCciTemps->setText(frame.cciOnline
                               ? QStringLiteral("Online | FPA: %1 C | AUX: %2 C")
                                     .arg(frame.fpaTempC, 0, 'f', 2)
                                     .arg(frame.auxTempC, 0, 'f', 2)
                               : QStringLiteral("Offline | Est FPA: %1 C")
                                     .arg(frame.fpaTempC, 0, 'f', 2));
    m_lblMinMax->setText(QStringLiteral("%1 C @(%2,%3)  /  %4 C @(%5,%6)")
                             .arg(frame.stats.min_c, 0, 'f', 2)
                             .arg(frame.stats.min_x)
                             .arg(frame.stats.min_y)
                             .arg(frame.stats.max_c, 0, 'f', 2)
                             .arg(frame.stats.max_x)
                             .arg(frame.stats.max_y));
    m_lblAvgCtr->setText(QStringLiteral("Avg: %1 C  |  Ctr: %2 C")
                             .arg(frame.stats.avg_c, 0, 'f', 2)
                             .arg(frame.stats.center_c, 0, 'f', 2));
}

void MainWindow::onHoverTempChanged(bool valid, int px, int py, float tempC)
{
    if (!valid) {
        m_lblHover->setText(QStringLiteral("Move cursor over thermal image"));
        return;
    }
    const float tempF = tempC * 1.8f + 32.0f;
    m_lblHover->setText(QStringLiteral("(%1, %2): %3 C (%4 F)")
                            .arg(px)
                            .arg(py)
                            .arg(tempC, 0, 'f', 2)
                            .arg(tempF, 0, 'f', 1));
}

void MainWindow::onLogMessage(const QString &msg)
{
    appendLog(msg);
}

void MainWindow::onErrorOccurred(const QString &err)
{
    m_connectBtn->setEnabled(true);
    appendLog(QStringLiteral("[ERROR] %1").arg(err));
    statusBar()->showMessage(err, 6000);
}
