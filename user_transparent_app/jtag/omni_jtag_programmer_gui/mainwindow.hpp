#ifndef OMNI_JTAG_MAINWINDOW_HPP
#define OMNI_JTAG_MAINWINDOW_HPP

#include <QMainWindow>
#include <QThread>
#include <QTimer>
#include <QVector>
#include <QByteArray>

#include "worker.hpp"

class QComboBox;
class QLineEdit;
class QPushButton;
class QLabel;
class QProgressBar;
class QTableWidget;
class QCheckBox;
class QTabWidget;
class QPlainTextEdit;

class MainWindow : public QMainWindow
{
    Q_OBJECT
public:
    explicit MainWindow(QWidget *parent = nullptr);
    ~MainWindow() override;

    /* Convenience hooks for CLI flags / automated smoke tests */
    bool loadFirmwareFile(const QString &filePath);
    void connectUri(const QString &uri);

private slots:
    /* Connection bar */
    void onScanUsbPorts();
    void onTransportChanged(int index);
    void onConnectToggle();
    void onConnectionChanged(bool connected, const QString &uri, const QString &boardVer, const QString &proto);

    /* SPI Flash Vault */
    void onVaultRefreshed(bool ok, const omni_vault_info_t &info,
                          const QVector<omni_vault_entry_t> &entries, const QString &err);
    void onVaultSelectionChanged();
    void onBrowseFirmware();
    void onBinBaseAddrEdited();
    void onSaveToSpiFlash();
    void onUploadProgress(quint32 done, quint32 total, double kbps);
    void onUploadFinished(bool ok, const QString &msg, const omni_vault_entry_t &committed);
    void onVerifySelectedSlot();
    void onSetDefaultSelectedSlot();
    void onDeleteSelectedSlot();
    void onFormatVault();
    void onVaultOpFinished(bool ok, const QString &msg);

    /* Target Probe & Programming */
    void onProbeTarget();
    void onAutoDetectToggled(bool checked);
    void onAutoDetectTick();
    void onProbeFinished(bool ok, const omni_wire_jtag_prog_t &probe, const QString &err);

    void onSelectAllSegments();
    void onSelectNoSegments();
    void onCopyVaultPtrToRawTab();

    void onProgramTarget();
    void onVerifyTarget();
    void onEraseTarget();
    void onResetTarget();
    void onReadTargetMem();
    void onAbortJob();

    void onJobProgress(const omni_wire_jtag_prog_t &status);
    void onJobFinished(bool ok, const omni_wire_jtag_prog_t &finalStatus, const QString &err);
    void onTargetOpFinished(bool ok, const QString &msg);
    void onMemReadFinished(bool ok, quint32 addr, const QByteArray &data, const QString &err);

    void onResetProdCounters();
    void onToggleTheme();
    void appendLog(const QString &level, const QString &text);

private:
    void setupUi();
    void applyStyles();
    void applyTheme(bool dark);
    void updateUiEnabledState();
    void populateLoadedSegmentsTable();
    void populateVaultSegmentsTable(const omni_vault_entry_t *entry);

    QString buildConnectUri() const;
    uint32_t currentFreqHz() const;
    uint8_t currentProgFlags() const;
    uint8_t selectedSegmentMask() const;
    const omni_vault_entry_t *selectedVaultEntry() const;
    static bool parseHexOrDec(const QString &text, uint32_t *outVal);

    /* Worker thread */
    QThread           m_workerThread;
    ProgrammerWorker *m_worker = nullptr;

    /* State */
    bool m_connected = false;
    bool m_busy      = false;
    bool m_probing   = false;
    bool m_lastTargetAttached = false;
    bool m_darkTheme = false;
    QVector<omni_vault_entry_t> m_vaultEntries;
    omni_vault_info_t           m_vaultInfo{};

    /* Loaded host firmware image */
    bool            m_hasLoadedImage = false;
    QString         m_loadedFilePath;
    omni_fw_image_t m_loadedImage{};

    /* Mass production counters */
    int    m_passCount = 0;
    int    m_failCount = 0;
    QTimer m_autoDetectTimer;

    /* Top Connection Bar Widgets */
    QComboBox    *m_transportCombo = nullptr;
    QComboBox    *m_endpointCombo  = nullptr;
    QPushButton  *m_scanUsbBtn     = nullptr;
    QPushButton  *m_connectBtn     = nullptr;
    QPushButton  *m_themeBtn       = nullptr;
    QLabel       *m_boardInfoLabel = nullptr;
    QLabel       *m_jedecLabel     = nullptr;
    QProgressBar *m_vaultCapBar    = nullptr;

    /* Left Panel — W25Q128 SPI Flash Vault */
    QTableWidget *m_vaultTable       = nullptr;
    QPushButton  *m_vaultRefreshBtn  = nullptr;
    QPushButton  *m_vaultVerifyBtn   = nullptr;
    QPushButton  *m_vaultDefaultBtn  = nullptr;
    QPushButton  *m_vaultDeleteBtn   = nullptr;
    QPushButton  *m_vaultFormatBtn   = nullptr;

    QLineEdit    *m_filePathEdit     = nullptr;
    QPushButton  *m_browseFileBtn    = nullptr;
    QLabel       *m_fileSummaryLabel = nullptr;
    QTableWidget *m_loadedSegTable   = nullptr;
    QLineEdit    *m_tagNameEdit      = nullptr;
    QLineEdit    *m_binBaseEdit      = nullptr;
    QComboBox    *m_uploadVendorCombo = nullptr;
    QComboBox    *m_uploadIfaceCombo  = nullptr;
    QComboBox    *m_uploadFreqCombo   = nullptr;
    QCheckBox    *m_uploadDefaultChk  = nullptr;
    QPushButton  *m_saveVaultBtn      = nullptr;
    QProgressBar *m_uploadProgBar     = nullptr;

    /* Right Panel — Target Probe & Mass Programming */
    QComboBox    *m_ifaceCombo       = nullptr;
    QComboBox    *m_vendorCombo      = nullptr;
    QComboBox    *m_freqCombo        = nullptr;
    QPushButton  *m_probeBtn         = nullptr;
    QCheckBox    *m_autoDetectChk    = nullptr;

    QLabel       *m_targetBanner     = nullptr;
    QLabel       *m_targetDetails    = nullptr;

    QTabWidget   *m_sourceTabs       = nullptr;
    QLabel       *m_selVaultTagLabel = nullptr;
    QPushButton  *m_segAllBtn        = nullptr;
    QPushButton  *m_segNoneBtn       = nullptr;
    QPushButton  *m_copyPtrBtn       = nullptr;
    QTableWidget *m_vaultSegTable    = nullptr;

    QLineEdit    *m_rawSpiAddrEdit   = nullptr;
    QLineEdit    *m_rawLengthEdit    = nullptr;
    QLineEdit    *m_rawTargetAddrEdit = nullptr;

    QCheckBox    *m_optEraseChk      = nullptr;
    QCheckBox    *m_optVerifyChk     = nullptr;
    QCheckBox    *m_optResetRunChk   = nullptr;
    QCheckBox    *m_optSrstChk       = nullptr;

    QPushButton  *m_programBtn       = nullptr;
    QPushButton  *m_verifyBtn        = nullptr;
    QPushButton  *m_eraseBtn         = nullptr;
    QPushButton  *m_resetBtn         = nullptr;
    QPushButton  *m_readMemBtn       = nullptr;
    QPushButton  *m_abortBtn         = nullptr;

    QProgressBar *m_jobProgBar       = nullptr;
    QLabel       *m_jobStatusLabel   = nullptr;

    /* Mass Production Panel */
    QLabel       *m_prodPassLabel    = nullptr;
    QLabel       *m_prodFailLabel    = nullptr;
    QLabel       *m_prodCycleLabel   = nullptr;
    QCheckBox    *m_autoProgAttachChk = nullptr;
    QPushButton  *m_prodResetBtn     = nullptr;

    /* Bottom Tabs */
    QTabWidget     *m_bottomTabs     = nullptr;
    QPlainTextEdit *m_logView        = nullptr;
    QPlainTextEdit *m_memDumpView    = nullptr;
};

#endif /* OMNI_JTAG_MAINWINDOW_HPP */
