#ifndef MAINWINDOW_HPP
#define MAINWINDOW_HPP

#include "board_visualizer.hpp"
#include "dance_worker.hpp"

#include <QMainWindow>
#include <QThread>
#include <QVector>

class QAction;
class QCheckBox;
class QComboBox;
class QLabel;
class QPlainTextEdit;
class QPushButton;
class QSlider;

class MainWindow : public QMainWindow
{
    Q_OBJECT

public:
    explicit MainWindow(bool persistSettings = true, QWidget *parent = nullptr);
    ~MainWindow() override;

    void connectUri(const QString &uri);
    void setAutoDance(int pattern, int maxSteps, bool exitOnDone);
    void setScreenshotPath(const QString &path);
    void setThemeOverride(bool dark);
    int  lastExitCode() const { return m_exitCode; }

private slots:
    void onTransportChanged(int index);
    void onConnectClicked();
    void onAllOffClicked();
    void onToggleTheme();

    void onDanceToggleClicked();
    void onDanceOptionChanged();

    void onConnectionChanged(bool connected, const QString &boardInfo, const QString &uri);
    void onStateUpdated(const BoardIoState &state);
    void onDanceRunningChanged(bool running, const QString &patternName);
    void onDemoCompleted();
    void onLogMessage(int level, const QString &message);

private:
    struct LogEntry {
        QString timestamp;
        int     level;
        QString text;
    };

    void    setupMenuBar();
    void    setupUi();
    void    applyStyles();
    void    updateUiEnabledState();
    void    setBadgeStyle(QLabel *lbl, const QString &objName, const QString &text);
    void    scanEndpoints();
    QString buildConnectUri() const;
    void    renderLogEntry(const LogEntry &entry);
    void    rebuildLogView();
    void    loadSettings();
    void    saveSettings();

    bool              m_persistSettings = true;
    bool              m_darkTheme       = false; /* Light Theme default */
    bool              m_connected       = false;
    bool              m_dancing         = false;
    bool              m_autoDance       = false;
    int               m_autoPattern     = DANCE_GRAND_SYMPHONY;
    int               m_autoMaxSteps    = 0;
    bool              m_exitOnDone      = false;
    bool              m_shotSaved       = false;
    int               m_exitCode        = 0;
    QString           m_screenshotPath;

    QThread           m_workerThread;
    DanceWorker      *m_worker          = nullptr;
    QVector<LogEntry> m_logEntries;

    QAction          *m_actDarkTheme    = nullptr;

    /* Connection bar */
    QComboBox        *m_transportCombo  = nullptr;
    QComboBox        *m_endpointCombo   = nullptr;
    QPushButton      *m_connectBtn      = nullptr;
    QLabel           *m_connBadge       = nullptr;
    QPushButton      *m_allOffBtn       = nullptr;
    QPushButton      *m_themeBtn        = nullptr;

    /* Visual board */
    BoardVisualizerWidget *m_boardVis   = nullptr;

    /* Dance controls */
    QComboBox        *m_patternCombo    = nullptr;
    QPushButton      *m_danceBtn        = nullptr;
    QSlider          *m_tempoSlider     = nullptr;
    QLabel           *m_tempoLabel      = nullptr;
    QCheckBox        *m_useRelayChk     = nullptr;
    QCheckBox        *m_useBuzzerChk    = nullptr;
    QPushButton      *m_chimeBtns[4]    = {nullptr, nullptr, nullptr, nullptr};

    /* Manual I/O controls */
    QPushButton      *m_ledBtns[6]      = {nullptr, nullptr, nullptr, nullptr, nullptr, nullptr};
    QPushButton      *m_ledsOnBtn       = nullptr;
    QPushButton      *m_ledsOffBtn      = nullptr;
    QPushButton      *m_relayOnBtn      = nullptr;
    QPushButton      *m_relayOffBtn     = nullptr;
    QPushButton      *m_relayPulseBtn   = nullptr;
    QPushButton      *m_beepShortBtn    = nullptr;
    QPushButton      *m_beepLongBtn     = nullptr;
    QPushButton      *m_buzzerHoldBtn   = nullptr;

    /* Live SDK snippet + Log */
    QLabel           *m_liveCallLbl     = nullptr;
    QPlainTextEdit   *m_sdkCodeView     = nullptr;
    QPlainTextEdit   *m_logView         = nullptr;
};

#endif /* MAINWINDOW_HPP */
