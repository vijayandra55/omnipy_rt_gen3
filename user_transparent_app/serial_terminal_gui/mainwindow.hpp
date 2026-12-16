#ifndef OMNI_SERIAL_MAINWINDOW_HPP
#define OMNI_SERIAL_MAINWINDOW_HPP

#include "custom_app_hooks.h"
#include "serial_port_driver.h"
#include "serial_worker.hpp"
#include "terminal_view.hpp"

#include <QByteArray>
#include <QElapsedTimer>
#include <QFile>
#include <QMainWindow>
#include <QStringList>
#include <QVector>

class QAction;
class QActionGroup;
class QCheckBox;
class QComboBox;
class QDockWidget;
class QLabel;
class QLineEdit;
class QListWidget;
class QPlainTextEdit;
class QPushButton;
class QSpinBox;
class QTimer;
class QToolBar;
class QWidget;

struct MacroCommand {
    QString         label;
    QString         payload;
    bool            isHex   = false;
    omni_term_eol_t eol     = OMNI_TERM_EOL_CRLF;
    omni_term_crc_t crcMode = OMNI_TERM_CRC_NONE;
    QString         tooltip;
};

class MainWindow : public QMainWindow {
    Q_OBJECT
public:
    explicit MainWindow(QWidget *parent = nullptr);
    ~MainWindow() override;

    void setInitialOptions(const QString &uri,
                           const omni_term_port_cfg_t &cfg,
                           bool hasExplicitPort,
                           bool hasExplicitBaud,
                           bool hasExplicitFraming,
                           bool autoConnect,
                           bool showStartupDialog,
                           bool hasExplicitRts = false);

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;

private slots:
    /* Call / Session actions */
    void onConnectClicked();
    void onDisconnectClicked();
    void onReconnectClicked();
    void onOpenPortSetupDialog(bool connectOnAccept = false);
    void onOpenSessionClicked();
    void onSaveSessionClicked();
    void onSaveSessionAsClicked();

    /* Port actions */
    void onPortChanged(int index);
    void onApplyPortConfigClicked();
    void onRefreshTargetsClicked();
    void onFlushClicked();
    void onSendBreakClicked();
    void onLoopbackClicked();

    /* Transfer / Capture actions */
    void onSendTextFileClicked();
    void onSendBinaryFileClicked();
    void onToggleCaptureTextClicked();
    void onToggleCaptureRawClicked();
    void onSaveLogClicked();

    /* Terminal / View actions */
    void onSendClicked();
    void onDirectBytesTyped(const QByteArray &bytes);
    void onDisplayModeChanged(int index);
    void onThemeChanged(int index);
    void onToggleAppTheme();
    void onChooseFontClicked();
    void onToggleFindBar();
    void onFindNext();
    void onFindPrev();
    void onDecoderModeChanged(int index);
    void onRepeatToggled(bool checked);
    void onRepeatTimeout();
    void onResetCountersClicked();
    void onUpdateElapsedClock();
    void onBellTriggered();

    /* Help dialogs */
    void onShowPinoutHelp();
    void onShowCustomAppHelp();
    void onShowAbout();

    /* Macro bank management */
    void onMacroDoubleClicked();
    void onMacroSendSelected();
    void onMacroAddClicked();
    void onMacroEditClicked();
    void onMacroRemoveClicked();
    void onMacroSaveJsonClicked();
    void onMacroLoadJsonClicked();

    /* Worker signals */
    void onConnectedChanged(bool connected, const QString &boardVersion, const QString &portSummary);
    void onConfigApplied(const omni_term_port_cfg_t &cfg, const QString &portSummary);
    void onRxReceived(const QByteArray &data);
    void onTxSent(const QByteArray &data);
    void onStatusMessage(const QString &msg);
    void onErrorOccurred(const QString &err);
    void onLoopbackFinished(bool ok, const QString &detail);

private:
    void buildMenus();
    void buildToolBar();
    void buildUi();
    void buildMacrosDock();
    void buildStatusBar();
    void applyWindowStyle();
    void applyAppTheme(bool dark);
    void loadSettings();
    void saveSettings() const;
    bool saveSessionToPath(const QString &path);
    bool loadSessionFromPath(const QString &path);
    void updateWindowTitle();

    void populateTargetCombo(QComboBox *combo, omni_term_port_t port, const QString &preserveText);
    void applyConfigToControls(const omni_term_port_cfg_t &cfg);
    void syncMenuChecks();
    void loadDefaultMacros();
    void refreshMacroList();
    void updateControlStates();
    void updateByteCounters();
    void updateStatusIndicators();
    void flashTxLed();
    void flashRxLed();
    void stopCapture();

    omni_term_port_cfg_t currentPortConfig() const;
    QString currentTargetUri() const;
    bool buildPayloadBytes(const QString &text, bool isHex,
                           omni_term_eol_t eol, omni_term_crc_t crc,
                           QByteArray &outBytes, QString &errOut) const;
    void transmitPayload(const QByteArray &bytes, bool transactOverride = false);
    bool editMacroDialog(MacroCommand &macro, const QString &title);

    SerialWorker  *m_worker = nullptr;
    QTimer        *m_repeatTimer = nullptr;
    QTimer        *m_clockTimer = nullptr;
    QTimer        *m_txLedTimer = nullptr;
    QTimer        *m_rxLedTimer = nullptr;
    QElapsedTimer  m_connElapsed;

    bool                  m_connected = false;
    bool                  m_showSetupOnStartup = true;
    bool                  m_localEcho = true;
    bool                  m_showTimestamps = false;
    bool                  m_autoScroll = true;
    bool                  m_directTyping = true;
    bool                  m_darkAppTheme = false;
    bool                  m_rxPaused = false;
    omni_rs485_rts_mode_t m_localRtsMode = OMNI_RS485_RTS_ACTIVE_LOW;
    uint8_t               m_dataBits = 8U;
    uint8_t               m_stopBits = 1U;
    omni_uart_parity_t    m_parity = OMNI_UART_PARITY_NONE;

    uint64_t              m_txTotal = 0;
    uint64_t              m_rxTotal = 0;
    QString               m_sessionPath;
    QString               m_sessionName = QStringLiteral("New Connection");

    /* Live Capture file (Transfer -> Capture Text / Raw) */
    QFile                 m_captureFile;
    bool                  m_captureRawMode = false;

    omni_custom_ctx_t     m_customCtx = {};
    QVector<MacroCommand> m_macros;
    QStringList           m_cmdHistory;
    int                   m_historyIndex = -1;
    QByteArray            m_rawRxCapture;

    /* Toolbar & Menus */
    QToolBar     *m_toolBar = nullptr;
    QAction      *m_actConnect = nullptr;
    QAction      *m_actDisconnect = nullptr;
    QAction      *m_actReconnect = nullptr;
    QAction      *m_actProperties = nullptr;
    QAction      *m_actSendBreak = nullptr;
    QAction      *m_actFlush = nullptr;
    QAction      *m_actLoopback = nullptr;
    QAction      *m_actSendTextFile = nullptr;
    QAction      *m_actSendBinFile = nullptr;
    QAction      *m_actCaptureText = nullptr;
    QAction      *m_actCaptureRaw = nullptr;
    QAction      *m_actPauseRx = nullptr;
    QAction      *m_actLocalEcho = nullptr;
    QAction      *m_actTimestamps = nullptr;
    QAction      *m_actAutoScroll = nullptr;
    QAction      *m_actDirectType = nullptr;
    QAction      *m_actShowQuickBar = nullptr;
    QAction      *m_actShowTxBar = nullptr;
    QAction      *m_actShowDock = nullptr;
    QAction      *m_actToggleAppTheme = nullptr;
    QAction      *m_actStartupDlg = nullptr;

    QAction      *m_actPortUart1 = nullptr;
    QAction      *m_actPortRs485 = nullptr;
    QAction      *m_actPortLocal = nullptr;
    QAction      *m_actParityNone = nullptr;
    QAction      *m_actParityEven = nullptr;
    QAction      *m_actParityOdd = nullptr;
    QActionGroup *m_baudMenuGroup = nullptr;
    QActionGroup *m_viewMenuGroup = nullptr;
    QActionGroup *m_themeMenuGroup = nullptr;
    QActionGroup *m_eolMenuGroup = nullptr;

    /* Compact Quick-Connect Bar */
    QWidget     *m_quickBar = nullptr;
    QComboBox   *m_uriCombo = nullptr;
    QPushButton *m_refreshPortsBtn = nullptr;
    QComboBox   *m_portCombo = nullptr;
    QComboBox   *m_baudCombo = nullptr;
    QComboBox   *m_rtsCombo = nullptr;
    QPushButton *m_framingBtn = nullptr;
    QPushButton *m_applyBtn = nullptr;
    QComboBox   *m_displayModeCombo = nullptr;
    QComboBox   *m_themeCombo = nullptr;

    /* Inline Find Bar */
    QWidget     *m_findBar = nullptr;
    QLineEdit   *m_findEdit = nullptr;

    /* Main HyperTerminal Screen */
    TerminalView *m_terminal = nullptr;

    /* Compact Bottom Command TX Bar */
    QWidget     *m_txBar = nullptr;
    QComboBox   *m_txFormatCombo = nullptr;
    QLineEdit   *m_txEdit = nullptr;
    QComboBox   *m_eolCombo = nullptr;
    QComboBox   *m_crcCombo = nullptr;
    QCheckBox   *m_transactCheck = nullptr;
    QSpinBox    *m_transactMsSpin = nullptr;
    QCheckBox   *m_repeatCheck = nullptr;
    QSpinBox    *m_repeatMsSpin = nullptr;
    QPushButton *m_sendBtn = nullptr;

    /* Collapsible Right Dock: Macros & Custom App Protocol Hook */
    QDockWidget    *m_sideDock = nullptr;
    QListWidget    *m_macroList = nullptr;
    QPushButton    *m_macroSendBtn = nullptr;
    QPushButton    *m_macroAddBtn = nullptr;
    QPushButton    *m_macroEditBtn = nullptr;
    QPushButton    *m_macroDelBtn = nullptr;
    QPushButton    *m_macroSaveBtn = nullptr;
    QPushButton    *m_macroLoadBtn = nullptr;
    QComboBox      *m_decoderCombo = nullptr;
    QPlainTextEdit *m_decodedBox = nullptr;

    /* Classic HyperTerminal Status Bar */
    QLabel      *m_lblConnState = nullptr;
    QPushButton *m_btnPortStatus = nullptr;
    QLabel      *m_lblTxLed = nullptr;
    QLabel      *m_lblRxLed = nullptr;
    QLabel      *m_lblCounters = nullptr;
    QPushButton *m_resetCntBtn = nullptr;
    QLabel      *m_lblModeBadge = nullptr;
    QLabel      *m_lblEchoBadge = nullptr;
    QLabel      *m_lblCapBadge = nullptr;
};

#endif /* OMNI_SERIAL_MAINWINDOW_HPP */
