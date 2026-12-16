#ifndef MAINWINDOW_HPP
#define MAINWINDOW_HPP

#include "scope_widget.hpp"
#include "siggen_worker.hpp"

#include <QMainWindow>
#include <QThread>
#include <QTimer>
#include <QVector>

class QAction;
class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QGroupBox;
class QLabel;
class QPlainTextEdit;
class QPushButton;
class QSlider;
class QSpinBox;

struct ChannelUiControls {
    QGroupBox      *box          = nullptr;
    QPushButton    *enableBtn    = nullptr;
    QPushButton    *applyBtn     = nullptr;
    QLabel         *statusBadge  = nullptr;
    QComboBox      *shapeCombo   = nullptr;
    QComboBox      *lutPresetCmb = nullptr;
    QPushButton    *editLutBtn   = nullptr;
    QDoubleSpinBox *freqSpin     = nullptr;
    QSlider        *freqSlider   = nullptr;
    QDoubleSpinBox *ampSpin      = nullptr;
    QSlider        *ampSlider    = nullptr;
    QDoubleSpinBox *offsetSpin   = nullptr;
    QSlider        *offsetSlider = nullptr;
    QDoubleSpinBox *dutySpin     = nullptr;
    QDoubleSpinBox *phaseSpin    = nullptr;
    QSpinBox       *durationSpin = nullptr;
    QLabel         *clipWarnLbl  = nullptr;

    QVector<uint16_t> customLut;
    bool              activeOnHw = false;
};

class MainWindow : public QMainWindow
{
    Q_OBJECT

public:
    explicit MainWindow(bool persistSettings = true, QWidget *parent = nullptr);
    ~MainWindow() override;

    void connectUri(const QString &uri);
    void setInitialPreset(const QString &presetName);
    void setAutoLoopbackTest(bool enable, bool exitOnDone);
    void setScreenshotPath(const QString &path);
    void setThemeOverride(bool dark);
    int  lastExitCode() const { return m_exitCode; }

private slots:
    void onTransportChanged(int index);
    void onConnectClicked();
    void onStopAllClicked();
    void onRunLoopbackClicked();
    void onToggleTheme();
    void onJ5MapToggled(bool checked);

    void onScopeViewChanged(int index);
    void onScopeRunToggled(bool checked);
    void onScopeSingleClicked();
    void onScopeSettingsChanged();
    void onTriggerSettingsChanged();
    void onTriggerLevelDragged(float levelV);
    void onExportCsv();
    void onSaveScopePng();

    void onPresetDualSineQuad();
    void onPresetSineSquare();
    void onPresetEcgTriangle();
    void onPresetLissajous32();
    void onPresetDcDual();
    void onShowPinoutHelp();

    void onSaveLog();
    void onClearLog();

    /* Worker feedback slots */
    void onConnectionChanged(bool connected, const QString &boardInfo, const QString &uri);
    void onChannelApplied(int boardChannel, bool active, const QString &detail);
    void onScopeFrameReady(const ScopeCaptureFrame &frame);
    void onLoopbackTestFinished(const LoopbackTestReport &report);
    void onLogMessage(int level, const QString &message);

private:
    struct LogEntry {
        QString timestamp;
        int     level;
        QString text;
    };

    void             setupMenuBar();
    void             setupUi();
    QGroupBox       *buildChannelPanel(int chIdx);
    void             connectChannelSignals(int chIdx);
    ChannelGenConfig readChannelConfig(int chIdx) const;
    void             applyChannelToControls(int chIdx, const ChannelGenConfig &cfg);
    void             updateChannelControlStates(int chIdx);
    void             scheduleAutoApply(int chIdx);
    void             sendChannelToWorker(int chIdx);
    void             sendBothChannelsToWorker();
    void             syncAutoSampleRate();
    uint32_t         computeDesiredSampleRateHz() const;

    void             applyStyles();
    void             setBadgeStyle(QLabel *lbl, const QString &objName, const QString &text);
    void             updateUiEnabledState();
    void             updateChannelLabels();
    QString          buildConnectUri() const;
    void             scanEndpoints();
    void             renderLogEntry(const LogEntry &entry);
    void             rebuildLogView();
    void             loadSettings();
    void             saveSettings();

    static int       freqHzToLogSlider(double hz);
    static double    logSliderToFreqHz(int sliderVal);

    bool               m_persistSettings  = true;
    bool               m_darkTheme        = false; /* Light theme default */
    bool               m_connected        = false;
    bool               m_syncingUi        = false;
    bool               m_autoLoopback     = false;
    bool               m_exitOnDone       = false;
    bool               m_screenshotTaken  = false;
    int                m_exitCode         = 0;
    QString            m_initialPreset;
    QString            m_screenshotPath;
    QString            m_lastDir;

    QThread            m_workerThread;
    SigGenWorker      *m_worker           = nullptr;
    QTimer             m_debounceTimer[2];
    ScopeCaptureFrame  m_lastFrame;
    QVector<LogEntry>  m_logEntries;

    /* Menu actions */
    QAction           *m_actDarkTheme     = nullptr;
    QAction           *m_actJ5Map         = nullptr;

    /* Connection bar */
    QComboBox         *m_transportCombo   = nullptr;
    QComboBox         *m_endpointCombo    = nullptr;
    QPushButton       *m_connectBtn       = nullptr;
    QLabel            *m_connBadge        = nullptr;
    QPushButton       *m_loopbackBtn      = nullptr;
    QPushButton       *m_stopAllBtn       = nullptr;
    QPushButton       *m_themeBtn         = nullptr;
    QCheckBox         *m_autoApplyChk     = nullptr;

    /* Dual-channel controls */
    ChannelUiControls  m_ch[2];

    /* Scope controls & display */
    QComboBox         *m_viewModeCombo    = nullptr;
    QPushButton       *m_scopeRunBtn      = nullptr;
    QPushButton       *m_scopeSingleBtn   = nullptr;
    QComboBox         *m_capModeCombo     = nullptr;
    QComboBox         *m_sampleRateCombo  = nullptr;
    QPushButton       *m_exportCsvBtn     = nullptr;
    QPushButton       *m_savePngBtn       = nullptr;

    QCheckBox         *m_showCh0Chk       = nullptr;
    QCheckBox         *m_showCh1Chk       = nullptr;
    QCheckBox         *m_autoYChk         = nullptr;
    QCheckBox         *m_showDotsChk      = nullptr;
    QComboBox         *m_trigModeCombo    = nullptr;
    QComboBox         *m_trigSrcCombo     = nullptr;
    QDoubleSpinBox    *m_trigLevelSpin    = nullptr;
    QCheckBox         *m_j5MapChk         = nullptr;

    ScopeWidget       *m_scope            = nullptr;

    /* Live measurements */
    QLabel            *m_measCh0Title     = nullptr;
    QLabel            *m_measCh0Line      = nullptr;
    QLabel            *m_measCh1Title     = nullptr;
    QLabel            *m_measCh1Line      = nullptr;
    QLabel            *m_sysTelemetryLbl  = nullptr;

    /* Activity Log */
    QPlainTextEdit    *m_logView          = nullptr;
};

#endif /* MAINWINDOW_HPP */
