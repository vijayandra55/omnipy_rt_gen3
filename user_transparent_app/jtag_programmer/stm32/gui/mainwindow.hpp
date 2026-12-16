#ifndef STM32_PROGRAMMER_MAINWINDOW_HPP
#define STM32_PROGRAMMER_MAINWINDOW_HPP

#include <QByteArray>
#include <QMainWindow>
#include <QThread>
#include <QTimer>
#include <QVector>

#include "programmer_worker.hpp"

class QCheckBox;
class QComboBox;
class QDragEnterEvent;
class QDropEvent;
class QLabel;
class QLineEdit;
class QPlainTextEdit;
class QProgressBar;
class QPushButton;
class QTabWidget;
class QTableWidget;

class MainWindow : public QMainWindow
{
    Q_OBJECT
public:
    explicit MainWindow(bool persistSettings = true, QWidget *parent = nullptr);
    ~MainWindow() override;

    bool loadFirmwareFile(const QString &filePath);
    void connectUri(const QString &uri, int backend = STM32_BACKEND_AUTO);
    void setClockFreq(const QString &freqText);
    void setAutoProgram(bool enable, bool exitOnDone = false);
    void setLogFilePath(const QString &logPath);
    int  lastExitCode() const { return m_exitCode; }

protected:
    void dragEnterEvent(QDragEnterEvent *event) override;
    void dropEvent(QDropEvent *event) override;

private slots:
    /* Connection */
    void onScanPorts();
    void onTransportChanged(int index);
    void onConnectToggle();
    void onConnectionChanged(bool connected,
                             const QString &uri,
                             const QString &boardVer,
                             const QString &transport,
                             const QString &activeBackend);

    /* Firmware */
    void onBrowseFirmware();
    void onBaseAddrEdited();

    /* Target Actions */
    void onDetectTarget();
    void onAutoDetectToggled(bool checked);
    void onAutoDetectTick();
    void onProbeFinished(bool ok, const stm32_target_info_t &info, const QString &err);

    void onProgramClicked();
    void onVerifyClicked();
    void onEraseClicked();
    void onReadPreviewClicked();
    void onDumpToFileClicked();
    void onResetClicked();
    void onAbortClicked();

    /* Worker Progress & Results */
    void onProgressUpdated(const stm32_progress_t &progress);
    void onOperationFinished(const QString &opName, bool ok, const stm32_op_result_t &result);
    void onMemReadFinished(bool ok, quint32 addr, const QByteArray &data,
                           const QString &savePath, const stm32_op_result_t &result);

    /* Logging */
    void onLogReceived(int level, const QString &message);
    void onLogFilterChanged(int index);
    void onSaveLog();
    void onCopyLog();
    void onClearLog();
    void onToggleTheme();

private:
    struct LogEntry {
        QString timestamp;
        int     level;
        QString text;
    };

    void setupUi();
    void applyStyles();
    void applyTheme(bool dark);
    void loadSettings();
    void saveSettings();
    void updateUiEnabledState();
    void populateSegmentsTable();
    void updateStepper(stm32_phase_t activePhase);
    void resetStepper();
    void setBadgeStyle(QLabel *lbl, const QString &objName, const QString &text);
    void renderLogEntry(const LogEntry &entry);
    void rebuildLogView();

    QString              buildConnectUri() const;
    stm32_prog_options_t currentOptions() const;
    uint32_t             currentFreqHz() const;
    static bool          parseHexOrDec(const QString &text, uint32_t *outVal);

    bool              m_persistSettings = true;
    QThread           m_workerThread;
    ProgrammerWorker *m_worker = nullptr;

    /* Runtime state */
    bool            m_connected = false;
    bool            m_busy      = false;
    bool            m_probing   = false;
    bool            m_hasImage  = false;
    bool            m_darkTheme = false;
    bool            m_autoProgramPending = false;
    bool            m_exitOnDone         = false;
    int             m_exitCode           = 0;
    QString         m_logFilePath;
    QString         m_loadedPath;
    QString         m_lastDir;
    omni_fw_image_t m_loadedImage{};
    stm32_phase_t   m_highestCompleted = STM32_PHASE_IDLE;
    QTimer          m_autoDetectTimer;
    QVector<LogEntry> m_logEntries;

    /* 1. Top Connection Bar */
    QComboBox   *m_transportCombo = nullptr;
    QComboBox   *m_endpointCombo  = nullptr;
    QPushButton *m_scanPortsBtn   = nullptr;
    QComboBox   *m_backendCombo   = nullptr;
    QPushButton *m_connectBtn     = nullptr;
    QPushButton *m_themeBtn       = nullptr;
    QLabel      *m_connBadge      = nullptr;

    /* 2A. Left Card: Target STM32 Setup & Detection */
    QComboBox   *m_familyCombo    = nullptr;
    QComboBox   *m_ifaceCombo     = nullptr;
    QComboBox   *m_freqCombo      = nullptr;
    QCheckBox   *m_srstChk        = nullptr;
    QCheckBox   *m_k8Chk          = nullptr;
    QPushButton *m_detectBtn      = nullptr;
    QCheckBox   *m_autoDetectChk  = nullptr;

    QLabel      *m_targetBanner   = nullptr;
    QLabel      *m_valCore        = nullptr;
    QLabel      *m_valDpidr       = nullptr;
    QLabel      *m_valApIdr       = nullptr;
    QLabel      *m_valCpuid       = nullptr;
    QLabel      *m_valDbgmcu      = nullptr;
    QLabel      *m_valMemory      = nullptr;

    /* 2B. Right Card: Firmware & Programming Controls */
    QLineEdit    *m_fileEdit       = nullptr;
    QPushButton  *m_browseBtn      = nullptr;
    QLineEdit    *m_baseAddrEdit   = nullptr;
    QLineEdit    *m_vaultTagEdit   = nullptr;
    QLabel       *m_fileSummaryLbl = nullptr;
    QTableWidget *m_segTable       = nullptr;

    QCheckBox   *m_optEraseChk    = nullptr;
    QCheckBox   *m_optVerifyChk   = nullptr;
    QCheckBox   *m_optResetRunChk = nullptr;

    QPushButton *m_programBtn     = nullptr;
    QPushButton *m_verifyBtn      = nullptr;
    QPushButton *m_eraseBtn       = nullptr;
    QPushButton *m_read256Btn     = nullptr;
    QPushButton *m_dumpFileBtn    = nullptr;
    QPushButton *m_resetBtn       = nullptr;
    QPushButton *m_abortBtn       = nullptr;

    /* 3. Progress Status Card */
    QLabel       *m_stepProbe     = nullptr;
    QLabel       *m_stepStage     = nullptr;
    QLabel       *m_stepErase     = nullptr;
    QLabel       *m_stepProgram   = nullptr;
    QLabel       *m_stepVerify    = nullptr;
    QLabel       *m_stepReset     = nullptr;
    QProgressBar *m_progressBar   = nullptr;
    QLabel       *m_stageBadge    = nullptr;
    QLabel       *m_bytesBadge    = nullptr;
    QLabel       *m_speedBadge    = nullptr;
    QLabel       *m_elapsedBadge  = nullptr;
    QLabel       *m_resultBadge   = nullptr;
    QLabel       *m_statusLineLbl = nullptr;

    /* 4. Bottom Tabs: Activity Log | Hex Dump | Wiring Guide */
    QTabWidget     *m_bottomTabs    = nullptr;
    QComboBox      *m_logFilterCombo = nullptr;
    QCheckBox      *m_autoScrollChk = nullptr;
    QPushButton    *m_saveLogBtn    = nullptr;
    QPushButton    *m_copyLogBtn    = nullptr;
    QPushButton    *m_clearLogBtn   = nullptr;
    QPlainTextEdit *m_logView       = nullptr;
    QPlainTextEdit *m_hexDumpView   = nullptr;
};

#endif /* STM32_PROGRAMMER_MAINWINDOW_HPP */
