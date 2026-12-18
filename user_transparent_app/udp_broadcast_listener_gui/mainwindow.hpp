#ifndef MAINWINDOW_HPP
#define MAINWINDOW_HPP

#include "board_indicator_widget.hpp"
#include "board_io_worker.hpp"
#include "listener_worker.hpp"

#include <QDateTime>
#include <QHash>
#include <QMainWindow>
#include <QThread>
#include <QVector>

class QAction;
class QCheckBox;
class QComboBox;
class QLabel;
class QLineEdit;
class QPlainTextEdit;
class QPushButton;
class QSpinBox;
class QTabWidget;
class QTableWidget;
class QTimer;

class MainWindow : public QMainWindow
{
    Q_OBJECT

public:
    explicit MainWindow(bool persistSettings = true, QWidget *parent = nullptr);
    ~MainWindow() override;

    void configureListener(const QString &bindIp, quint16 port, bool reusePort);
    void configureBoardControl(quint16 ctrlPort, bool autoGlow);
    void startListeningNow();
    void stopListeningNow();
    void setThemeOverride(bool dark);
    void setScreenshotPath(const QString &path);
    int  discoveredDeviceCount() const { return m_devices.size(); }
    int  lastExitCode() const { return m_exitCode; }

private slots:
    void onStartStopClicked();
    void onRefreshInterfacesClicked();
    void onToggleTheme();

    void onDeviceComboChanged(int index);
    void onDeviceTableSelectionChanged();
    void onFormatFilterChanged(int index);
    void onCopyIpClicked();
    void onCopyUriClicked();
    void onRemoveSelectedClicked();
    void onClearListClicked();
    void onExportDevicesClicked();

    void onTestFormatChanged(int index);
    void onSendTestBroadcastClicked();
    void onClearLogClicked();
    void onExpireTick();

    void onListeningChanged(bool listening, const QString &bindIp, quint16 port, const QString &errorMsg);
    void onPacketReceived(const BroadcastPacketEvent &pkt);
    void onBoardStatusUpdated(const BoardIoStatus &status);
    void onGlowOptionsChanged();
    void onGlowNowClicked();
    void onBoardAllOffClicked();
    void onBoardLedClicked(int ledIndex);
    void onBoardRelayClicked();
    void onLogMessage(int level, const QString &message);

private:
    struct DiscoveredDevice {
        QString              srcIp;
        quint16              lastSrcPort    = 0;
        quint16              dstPort        = 0;
        QDateTime            firstSeen;
        QDateTime            lastSeen;
        qint64               lastSeenMonoMs = 0;
        quint64              packetCount    = 0;
        quint64              totalBytes     = 0;
        BroadcastPacketEvent latest;
    };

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
    void    populateBindInterfaces();
    QString selectedBindIp() const;
    QString selectedDeviceIp() const;
    bool    matchesFilter(const DiscoveredDevice &dev) const;
    QString formatComboItem(const DiscoveredDevice &dev) const;
    void    rebuildIndexMap();
    void    rebuildDeviceViews(const QString &preferredIp = QString());
    void    updateTableRow(int row, const DiscoveredDevice &dev);
    void    refreshTableHardwareBadges();
    void    updateInspectorForIp(const QString &ip);
    void    updateCounters();
    void    handleSelectedBoardChange(const QString &ip);
    void    syncSelectedBoardHardware(bool forceApply);
    uint8_t configuredGlowLedMask() const;
    quint16 configuredCtrlPort() const;
    bool    configuredUseTcp() const;
    void    renderLogEntry(const LogEntry &entry);
    void    rebuildLogView();
    void    loadSettings();
    void    saveSettings();

    bool              m_persistSettings  = true;
    bool              m_darkTheme        = false; /* Light Theme default */
    bool              m_listening        = false;
    bool              m_syncingSelection = false;
    bool              m_shotSaved        = false;
    int               m_exitCode         = 0;
    quint16           m_activePort       = OMNI_UDP_DEFAULT_BROADCAST_PORT;
    quint16           m_testMsgId        = 1;
    quint64           m_totalPackets     = 0;
    quint64           m_totalBytes       = 0;
    QString           m_activeBindIp     = QStringLiteral("0.0.0.0");
    QString           m_screenshotPath;

    QThread           m_workerThread;
    ListenerWorker   *m_worker           = nullptr;
    QThread           m_boardIoThread;
    BoardIoWorker    *m_boardIoWorker    = nullptr;
    QTimer           *m_expireTimer      = nullptr;

    QString           m_lastSelectedBoardIp;
    BoardIoStatus     m_boardIoStatus;

    QVector<DiscoveredDevice> m_devices;
    QHash<QString, int>       m_ipToIndex;
    QVector<LogEntry>         m_logEntries;

    QAction          *m_actStartStop     = nullptr;
    QAction          *m_actDarkTheme     = nullptr;
    QAction          *m_actAutoExpire    = nullptr;
    QAction          *m_actAutoGlow      = nullptr;

    /* 1. Listener Controls */
    QComboBox        *m_bindIpCombo      = nullptr;
    QPushButton      *m_refreshIfBtn     = nullptr;
    QSpinBox         *m_portSpin         = nullptr;
    QCheckBox        *m_reusePortChk     = nullptr;
    QPushButton      *m_listenBtn        = nullptr;
    QLabel           *m_statusBadge      = nullptr;
    QPushButton      *m_themeBtn         = nullptr;

    /* 2. Discovered Devices Combo List */
    QComboBox        *m_deviceCombo      = nullptr;
    QLabel           *m_deviceCountBadge = nullptr;
    QLabel           *m_pktCountBadge    = nullptr;
    QPushButton      *m_copyIpBtn        = nullptr;
    QPushButton      *m_copyUriBtn       = nullptr;
    QPushButton      *m_removeBtn        = nullptr;
    QPushButton      *m_clearListBtn     = nullptr;
    QComboBox        *m_filterCombo      = nullptr;
    QCheckBox        *m_autoExpireChk    = nullptr;
    QSpinBox         *m_expireSecSpin    = nullptr;

    /* 2b. Selected Board LED & Relay K1 Identify Controls */
    QCheckBox            *m_autoGlowChk         = nullptr;
    QCheckBox            *m_glowLedsChk         = nullptr;
    QComboBox            *m_glowLedPatternCombo = nullptr;
    QCheckBox            *m_glowRelayChk        = nullptr;
    QComboBox            *m_ctrlProtoCombo      = nullptr;
    QSpinBox             *m_ctrlPortSpin        = nullptr;
    QPushButton          *m_glowNowBtn          = nullptr;
    QPushButton          *m_boardOffBtn         = nullptr;
    QLabel               *m_boardIoBadge        = nullptr;
    BoardIndicatorWidget *m_boardIndicator      = nullptr;

    /* 3. Table & Inspector */
    QTableWidget     *m_deviceTable      = nullptr;
    QLabel           *m_detSrcLbl        = nullptr;
    QLabel           *m_detFmtBadge      = nullptr;
    QLabel           *m_detTimingLbl     = nullptr;
    QLabel           *m_detStatsLbl      = nullptr;
    QTabWidget       *m_inspectTabs      = nullptr;
    QPlainTextEdit   *m_decodedView      = nullptr;
    QPlainTextEdit   *m_hexView          = nullptr;
    QPlainTextEdit   *m_sdkCodeView      = nullptr;

    /* 4. Test Broadcast Sender & Log */
    QComboBox        *m_testDestCombo    = nullptr;
    QComboBox        *m_testFmtCombo     = nullptr;
    QLineEdit        *m_testPayloadEdit  = nullptr;
    QPushButton      *m_sendTestBtn      = nullptr;
    QCheckBox        *m_pauseLogChk      = nullptr;
    QPushButton      *m_clearLogBtn      = nullptr;
    QPlainTextEdit   *m_logView          = nullptr;
};

#endif /* MAINWINDOW_HPP */
