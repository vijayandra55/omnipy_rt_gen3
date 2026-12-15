#ifndef OMNI_JTAG_WORKER_HPP
#define OMNI_JTAG_WORKER_HPP

#include <QObject>
#include <QString>
#include <QVector>
#include <QByteArray>
#include <QMetaType>
#include <atomic>

extern "C" {
#include "omni_transparent.h"
}

Q_DECLARE_METATYPE(omni_vault_info_t)
Q_DECLARE_METATYPE(omni_vault_entry_t)
Q_DECLARE_METATYPE(QVector<omni_vault_entry_t>)
Q_DECLARE_METATYPE(omni_wire_jtag_prog_t)

struct VaultUploadRequest {
    omni_vault_entry_t meta;
    QByteArray         payload;
};

struct TargetProgramRequest {
    bool             use_raw_spi_ptr = false;
    bool             verify_only     = false;
    QString          tag;
    uint8_t          slot_index      = 0xFF;
    uint32_t         spi_addr        = 0;
    uint32_t         length          = 0;
    uint32_t         target_addr     = 0x08000000U;
    omni_jp_iface_t  iface           = OMNI_JP_IFACE_SWD;
    omni_jp_vendor_t vendor          = OMNI_JP_VENDOR_AUTO;
    uint32_t         freq_hz         = OMNI_JP_DEFAULT_FREQ_HZ;
    uint8_t          seg_mask        = 0xFF;
    uint8_t          flags           = OMNI_JP_FLAG_ERASE | OMNI_JP_FLAG_VERIFY | OMNI_JP_FLAG_RESET_RUN;
};

Q_DECLARE_METATYPE(VaultUploadRequest)
Q_DECLARE_METATYPE(TargetProgramRequest)

class ProgrammerWorker : public QObject
{
    Q_OBJECT
public:
    explicit ProgrammerWorker(QObject *parent = nullptr);
    ~ProgrammerWorker() override;

    void requestAbort();

public slots:
    void connectToBoard(const QString &uri);
    void disconnectBoard();
    void refreshVault();
    void uploadToVault(const VaultUploadRequest &req);
    void verifyVaultSlot(quint8 slotIndex);
    void setDefaultVaultSlot(quint8 slotIndex);
    void deleteVaultSlot(quint8 slotIndex);
    void formatVault();

    void probeTarget(int iface, int vendor, quint32 freqHz, quint8 flags);
    void runTargetProgram(const TargetProgramRequest &req);
    void eraseTarget(int iface, int vendor, quint32 freqHz, quint32 targetAddr, quint32 length, quint8 flags);
    void resetTarget(int iface, quint32 freqHz, quint8 flags);
    void readTargetMem(int iface, int vendor, quint32 freqHz, quint32 targetAddr, quint16 length, quint8 flags);

signals:
    void connectionChanged(bool connected, const QString &uri, const QString &boardVer, const QString &proto);
    void vaultRefreshed(bool ok, const omni_vault_info_t &info, const QVector<omni_vault_entry_t> &entries, const QString &err);
    void uploadProgress(quint32 done, quint32 total, double kbps);
    void uploadFinished(bool ok, const QString &msg, const omni_vault_entry_t &committed);
    void vaultOpFinished(bool ok, const QString &msg);

    void probeFinished(bool ok, const omni_wire_jtag_prog_t &probe, const QString &err);
    void jobProgress(const omni_wire_jtag_prog_t &status);
    void jobFinished(bool ok, const omni_wire_jtag_prog_t &finalStatus, const QString &err);
    void targetOpFinished(bool ok, const QString &msg);
    void memReadFinished(bool ok, quint32 addr, const QByteArray &data, const QString &err);

    void logMessage(const QString &level, const QString &text);

private:
    static void uploadProgressTrampoline(uint32_t done, uint32_t total, void *userData);
    void emitUploadProgress(uint32_t done, uint32_t total);
    void doRefreshVaultInternal();

    omni_device_t    *m_dev = nullptr;
    QString           m_uri;
    std::atomic<bool> m_abortRequested{false};
    qint64            m_uploadStartMs = 0;
    qint64            m_lastProgressMs = 0;
};

#endif /* OMNI_JTAG_WORKER_HPP */
