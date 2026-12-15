#ifndef OMNI_SERIAL_MAINWINDOW_HPP
#define OMNI_SERIAL_MAINWINDOW_HPP

#include "custom_app_hooks.h"
#include "serial_port_driver.h"
#include "serial_worker.hpp"
#include "terminal_view.hpp"

#include <QByteArray>
#include <QMainWindow>
#include <QStringList>
#include <QVector>

class QAction;
class QActionGroup;
class QCheckBox;
class QComboBox;
class QLabel;
class QLineEdit;
class QListWidget;
class QPlainTextEdit;
class QPushButton;
class QSpinBox;
class QTimer;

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
                           bool showStartupDialog);

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;

private slots:
    void onConnectClicked();
    void onPortChanged(int index);
    void onApplyPortConfigClicked();
    void onOpenPortSetupDialog(bool connectOnAccept = false);
    void onShowPinoutHelp();
    void onShowCustomAppHelp();
    void onSendClicked();
    void onDirectBytesTyped(const QByteArray &bytes);
    void onSendFileClicked();
    void onSaveLogClicked();
    void onFlushClicked();
    void onLoopbackClicked();
    void onDisplayModeChanged(int index);
    void onDecoderModeChanged(int index);
    void onRepeatToggled(bool checked);
    void onRepeatTimeout();
    void onResetCountersClicked();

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
    void buildUi();
    void loadSettings();
    void saveSettings() const;
    void applyConfigToControls(const omni_term_port_cfg_t &cfg);
    void syncMenuChecks();
    void loadDefaultMacros();
    void refreshMacroList();
    void updateControlStates();
    void updateByteCounters();
    omni_term_port_cfg_t currentPortConfig() const;
    bool buildPayloadBytes(const QString &text, bool isHex,
                           omni_term_eol_t eol, omni_term_crc_t crc,
                           QByteArray &outBytes, QString &errOut) const;
    void transmitPayload(const QByteArray &bytes, bool transactOverride = false);
    bool editMacroDialog(MacroCommand &macro, const QString &title);

    SerialWorker *m_worker = nullptr;
    QTimer       *m_repeatTimer = nullptr;
    bool          m_connected = false;
    bool          m_showSetupOnStartup = true;
    uint64_t      m_txTotal = 0;
    uint64_t      m_rxTotal = 0;

    omni_custom_ctx_t     m_customCtx = {};
    QVector<MacroCommand> m_macros;
    QStringList           m_cmdHistory;
    int                   m_historyIndex = -1;
    QByteArray            m_rawRxCapture;

    /* Menu actions synced with toolbar/port state */
    QAction      *m_actConnect = nullptr;
    QAction      *m_actPortUart1 = nullptr;
    QAction      *m_actPortRs485 = nullptr;
    QAction      *m_actParityNone = nullptr;
    QAction      *m_actParityEven = nullptr;
    QAction      *m_actParityOdd = nullptr;
    QAction      *m_actFlush = nullptr;
    QAction      *m_actLoopback = nullptr;
    QAction      *m_actSendFile = nullptr;
    QAction      *m_actStartupDlg = nullptr;
    QActionGroup *m_baudMenuGroup = nullptr;

    /* Connection & port controls */
    QLineEdit   *m_uriEdit = nullptr;
    QComboBox   *m_portCombo = nullptr;
    QComboBox   *m_baudCombo = nullptr;
    QComboBox   *m_bitsCombo = nullptr;
    QComboBox   *m_parityCombo = nullptr;
    QComboBox   *m_stopCombo = nullptr;
    QPushButton *m_applyBtn = nullptr;
    QPushButton *m_connectBtn = nullptr;

    /* Display toolbar */
    QComboBox   *m_displayModeCombo = nullptr;
    QCheckBox   *m_directTypeCheck = nullptr;
    QCheckBox   *m_localEchoCheck = nullptr;
    QCheckBox   *m_timestampCheck = nullptr;
    QCheckBox   *m_autoScrollCheck = nullptr;
    QCheckBox   *m_pauseRxCheck = nullptr;
    QPushButton *m_clearBtn = nullptr;
    QPushButton *m_flushBtn = nullptr;
    QPushButton *m_sendFileBtn = nullptr;
    QPushButton *m_saveLogBtn = nullptr;
    QPushButton *m_loopbackBtn = nullptr;

    /* Main terminal & TX bar */
    TerminalView *m_terminal = nullptr;
    QComboBox    *m_txFormatCombo = nullptr;
    QLineEdit    *m_txEdit = nullptr;
    QComboBox    *m_eolCombo = nullptr;
    QComboBox    *m_crcCombo = nullptr;
    QCheckBox    *m_transactCheck = nullptr;
    QSpinBox     *m_transactMsSpin = nullptr;
    QPushButton  *m_sendBtn = nullptr;
    QCheckBox    *m_repeatCheck = nullptr;
    QSpinBox     *m_repeatMsSpin = nullptr;

    /* Custom App & Macro Sidebar */
    QListWidget    *m_macroList = nullptr;
    QPushButton    *m_macroSendBtn = nullptr;
    QPushButton    *m_macroAddBtn = nullptr;
    QPushButton    *m_macroEditBtn = nullptr;
    QPushButton    *m_macroDelBtn = nullptr;
    QPushButton    *m_macroSaveBtn = nullptr;
    QPushButton    *m_macroLoadBtn = nullptr;
    QComboBox      *m_decoderCombo = nullptr;
    QPlainTextEdit *m_decodedBox = nullptr;

    /* Status bar widgets */
    QLabel      *m_lblConnStatus = nullptr;
    QLabel      *m_lblPortStatus = nullptr;
    QLabel      *m_lblCounters = nullptr;
    QPushButton *m_resetCntBtn = nullptr;
};

#endif /* OMNI_SERIAL_MAINWINDOW_HPP */
