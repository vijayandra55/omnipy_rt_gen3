#ifndef OMNI_FLIR_MAINWINDOW_HPP
#define OMNI_FLIR_MAINWINDOW_HPP

#include "thermal_canvas.hpp"
#include "thermal_worker.hpp"

#include <QMainWindow>
#include <QString>

class QCheckBox;
class QComboBox;
class QLabel;
class QLineEdit;
class QPlainTextEdit;
class QPushButton;

class MainWindow : public QMainWindow {
    Q_OBJECT
public:
    explicit MainWindow(QWidget *parent = nullptr);
    ~MainWindow() override;

    void setInitialOptions(const QString &uri,
                           flir_capture_mode_t mode,
                           thermal_palette_t palette,
                           bool autoConnect);

private slots:
    void onConnectClicked();
    void onStreamToggled(bool checked);
    void onSingleFrameClicked();
    void onFfcClicked();
    void onScanI2cClicked();
    void onSaveSnapshotClicked();
    void onPaletteChanged(int index);
    void onCaptureModeChanged(int index);
    void onSpiClockChanged(int index);
    void onToggleTheme();

    void onConnectedChanged(bool connected, const QString &boardVersion, const QString &i2cSummary);
    void onFrameReady(const ThermalFramePacket &frame);
    void onHoverTempChanged(bool valid, int px, int py, float tempC);
    void onLogMessage(const QString &msg);
    void onErrorOccurred(const QString &err);

private:
    void buildUi();
    void applyTheme(bool dark);
    void updateControlStates();
    void appendLog(const QString &line);
    uint32_t selectedSpiClockHz() const;
    flir_capture_mode_t selectedCaptureMode() const;
    thermal_palette_t selectedPalette() const;

    ThermalWorker *m_worker = nullptr;
    ThermalCanvas *m_canvas = nullptr;

    /* Connection & control bar */
    QLineEdit   *m_uriEdit       = nullptr;
    QComboBox   *m_modeCombo     = nullptr;
    QComboBox   *m_spiClockCombo = nullptr;
    QComboBox   *m_paletteCombo  = nullptr;
    QPushButton *m_connectBtn    = nullptr;
    QPushButton *m_streamBtn     = nullptr;
    QPushButton *m_singleBtn     = nullptr;
    QPushButton *m_ffcBtn        = nullptr;
    QPushButton *m_scanI2cBtn    = nullptr;
    QPushButton *m_saveBtn       = nullptr;
    QPushButton *m_themeBtn      = nullptr;
    QCheckBox   *m_smoothCheck   = nullptr;
    QCheckBox   *m_overlayCheck  = nullptr;

    /* Telemetry labels */
    QLabel *m_lblBoard    = nullptr;
    QLabel *m_lblI2cBus   = nullptr;
    QLabel *m_lblSource   = nullptr;
    QLabel *m_lblFps      = nullptr;
    QLabel *m_lblSpiInfo  = nullptr;
    QLabel *m_lblVospi    = nullptr;
    QLabel *m_lblCciTemps = nullptr;
    QLabel *m_lblMinMax   = nullptr;
    QLabel *m_lblAvgCtr   = nullptr;
    QLabel *m_lblHover    = nullptr;

    QPlainTextEdit *m_logBox = nullptr;

    bool               m_connected = false;
    bool               m_darkTheme = false;
    ThermalFramePacket m_lastFrame;
};

#endif /* OMNI_FLIR_MAINWINDOW_HPP */
