#include "worker.hpp"

#include <QDateTime>
#include <QThread>
#include <cstring>

ProgrammerWorker::ProgrammerWorker(QObject *parent)
    : QObject(parent)
{
}

ProgrammerWorker::~ProgrammerWorker()
{
    if (m_dev) {
        omni_disconnect(m_dev);
        m_dev = nullptr;
    }
}

void ProgrammerWorker::requestAbort()
{
    m_abortRequested.store(true);
}

static QString protoName(omni_proto_t p)
{
    switch (p) {
    case OMNI_PROTO_Z_UDP:    return QStringLiteral("Wi-Fi Z-UDP");
    case OMNI_PROTO_Z_TCP:    return QStringLiteral("Wi-Fi Z-TCP");
    case OMNI_PROTO_UART:  return QStringLiteral("USB-CDC Serial");
    default:                  return QStringLiteral("Unknown");
    }
}

void ProgrammerWorker::connectToBoard(const QString &uri)
{
    if (m_dev) {
        omni_disconnect(m_dev);
        m_dev = nullptr;
    }

    m_abortRequested.store(false);
    emit logMessage(QStringLiteral("INFO"), QStringLiteral("Connecting to %1 ...").arg(uri));

    QByteArray u8 = uri.toUtf8();
    m_dev = omni_connect(u8.constData());
    if (!m_dev) {
        emit logMessage(QStringLiteral("ERR"), QStringLiteral("Failed to open connection to %1").arg(uri));
        emit connectionChanged(false, uri, QString(), QString());
        return;
    }

    omni_set_timeout_ms(m_dev, 4000);
    m_uri = uri;

    char verBuf[128];
    std::memset(verBuf, 0, sizeof(verBuf));
    QString verStr = QStringLiteral("(unknown)");
    omni_status_t st = omni_get_version(m_dev, verBuf, sizeof(verBuf));
    if (st == OMNI_OK && verBuf[0] != '\0') {
        verStr = QString::fromLatin1(verBuf).trimmed();
    } else {
        emit logMessage(QStringLiteral("WARN"),
                        QStringLiteral("Connected to %1, version query returned %2")
                            .arg(uri, QString::fromLatin1(omni_status_str(st))));
    }

    QString proto = protoName(omni_get_protocol(m_dev));
    emit logMessage(QStringLiteral("OK"),
                    QStringLiteral("Connected [%1] %2 — FW: %3").arg(proto, uri, verStr));
    emit connectionChanged(true, uri, verStr, proto);

    doRefreshVaultInternal();
}

void ProgrammerWorker::disconnectBoard()
{
    m_abortRequested.store(true);
    if (m_dev) {
        omni_disconnect(m_dev);
        m_dev = nullptr;
    }
    emit logMessage(QStringLiteral("INFO"), QStringLiteral("Disconnected from board."));
    emit connectionChanged(false, QString(), QString(), QString());
}

void ProgrammerWorker::doRefreshVaultInternal()
{
    omni_vault_info_t info;
    std::memset(&info, 0, sizeof(info));
    QVector<omni_vault_entry_t> list;

    if (!m_dev) {
        emit vaultRefreshed(false, info, list, QStringLiteral("Not connected"));
        return;
    }

    omni_status_t st = omni_vault_get_info(m_dev, &info);
    if (st != OMNI_OK) {
        QString err = QStringLiteral("Vault info failed: %1").arg(QString::fromLatin1(omni_status_str(st)));
        emit logMessage(QStringLiteral("ERR"), err);
        emit vaultRefreshed(false, info, list, err);
        return;
    }

    omni_vault_entry_t raw[OMNI_VAULT_MAX_SLOTS];
    size_t count = 0;
    st = omni_vault_list(m_dev, raw, OMNI_VAULT_MAX_SLOTS, &count);
    if (st == OMNI_OK) {
        list.reserve(static_cast<int>(count));
        for (size_t i = 0; i < count; ++i) {
            list.push_back(raw[i]);
        }
    }

    emit vaultRefreshed(true, info, list, QString());
}

void ProgrammerWorker::refreshVault()
{
    doRefreshVaultInternal();
}

void ProgrammerWorker::uploadProgressTrampoline(uint32_t done, uint32_t total, void *userData)
{
    auto *self = static_cast<ProgrammerWorker *>(userData);
    if (self) {
        self->emitUploadProgress(done, total);
    }
}

void ProgrammerWorker::emitUploadProgress(uint32_t done, uint32_t total)
{
    qint64 now = QDateTime::currentMSecsSinceEpoch();
    if (done < total && (now - m_lastProgressMs) < 60) {
        return;
    }
    m_lastProgressMs = now;
    double elapsedSec = (now - m_uploadStartMs) / 1000.0;
    double kbps = (elapsedSec > 0.01) ? ((done / 1024.0) / elapsedSec) : 0.0;
    emit uploadProgress(done, total, kbps);
}

void ProgrammerWorker::uploadToVault(const VaultUploadRequest &req)
{
    omni_vault_entry_t committed;
    std::memset(&committed, 0, sizeof(committed));

    if (!m_dev) {
        emit uploadFinished(false, QStringLiteral("Not connected to OmniPy board."), committed);
        return;
    }
    if (req.payload.isEmpty()) {
        emit uploadFinished(false, QStringLiteral("Image payload is empty."), committed);
        return;
    }

    m_abortRequested.store(false);
    m_uploadStartMs = QDateTime::currentMSecsSinceEpoch();
    m_lastProgressMs = 0;

    QString tagStr = QString::fromLatin1(req.meta.tag);
    emit logMessage(QStringLiteral("INFO"),
                    QStringLiteral("Saving '%1' (%2 bytes, %3 segment(s)) to W25Q128 SPI3 Flash...")
                        .arg(tagStr)
                        .arg(req.payload.size())
                        .arg(req.meta.num_segments));

    omni_set_timeout_ms(m_dev, 8000);
    omni_status_t st = omni_vault_upload(
        m_dev,
        &req.meta,
        reinterpret_cast<const uint8_t *>(req.payload.constData()),
        static_cast<uint32_t>(req.payload.size()),
        &ProgrammerWorker::uploadProgressTrampoline,
        this,
        &committed);
    omni_set_timeout_ms(m_dev, 4000);

    if (st != OMNI_OK) {
        QString err = QStringLiteral("SPI Flash upload failed: %1").arg(QString::fromLatin1(omni_status_str(st)));
        emit logMessage(QStringLiteral("ERR"), err);
        emit uploadFinished(false, err, committed);
        return;
    }

    qint64 ms = QDateTime::currentMSecsSinceEpoch() - m_uploadStartMs;
    double kbps = (ms > 0) ? ((committed.total_size / 1024.0) / (ms / 1000.0)) : 0.0;
    QString okMsg = QStringLiteral("Saved '%1' to Slot %2 @ SPI 0x%3 (%4 B, CRC32=0x%5, %6 KB/s)")
                        .arg(QString::fromLatin1(committed.tag))
                        .arg(committed.slot_index)
                        .arg(committed.spi_addr, 8, 16, QLatin1Char('0')).toUpper()
                        .arg(committed.total_size)
                        .arg(committed.crc32, 8, 16, QLatin1Char('0')).toUpper()
                        .arg(kbps, 0, 'f', 1);
    emit logMessage(QStringLiteral("OK"), okMsg);
    emit uploadFinished(true, okMsg, committed);
    doRefreshVaultInternal();
}

void ProgrammerWorker::verifyVaultSlot(quint8 slotIndex)
{
    if (!m_dev) {
        emit vaultOpFinished(false, QStringLiteral("Not connected"));
        return;
    }
    omni_set_timeout_ms(m_dev, 15000);
    uint32_t crc = 0;
    omni_status_t st = omni_vault_verify(m_dev, slotIndex, &crc);
    omni_set_timeout_ms(m_dev, 4000);
    if (st == OMNI_OK) {
        QString msg = QStringLiteral("Vault Slot %1 SPI CRC32 VERIFIED PASS (0x%2)")
                          .arg(slotIndex)
                          .arg(QString::number(crc, 16).toUpper().rightJustified(8, QLatin1Char('0')));
        emit logMessage(QStringLiteral("OK"), msg);
        emit vaultOpFinished(true, msg);
    } else {
        QString msg = QStringLiteral("Vault Slot %1 CRC32 verify failed: %2 (got 0x%3)")
                          .arg(slotIndex)
                          .arg(QString::fromLatin1(omni_status_str(st)))
                          .arg(QString::number(crc, 16).toUpper().rightJustified(8, QLatin1Char('0')));
        emit logMessage(QStringLiteral("ERR"), msg);
        emit vaultOpFinished(false, msg);
    }
}

void ProgrammerWorker::setDefaultVaultSlot(quint8 slotIndex)
{
    if (!m_dev) {
        emit vaultOpFinished(false, QStringLiteral("Not connected"));
        return;
    }
    omni_status_t st = omni_vault_set_default(m_dev, slotIndex);
    if (st == OMNI_OK) {
        QString msg = QStringLiteral("Slot %1 marked as default standalone SW2 button image.").arg(slotIndex);
        emit logMessage(QStringLiteral("OK"), msg);
        emit vaultOpFinished(true, msg);
        doRefreshVaultInternal();
    } else {
        QString msg = QStringLiteral("Set default failed: %1").arg(QString::fromLatin1(omni_status_str(st)));
        emit logMessage(QStringLiteral("ERR"), msg);
        emit vaultOpFinished(false, msg);
    }
}

void ProgrammerWorker::deleteVaultSlot(quint8 slotIndex)
{
    if (!m_dev) {
        emit vaultOpFinished(false, QStringLiteral("Not connected"));
        return;
    }
    omni_status_t st = omni_vault_delete(m_dev, slotIndex);
    if (st == OMNI_OK) {
        QString msg = QStringLiteral("Deleted Vault Slot %1.").arg(slotIndex);
        emit logMessage(QStringLiteral("INFO"), msg);
        emit vaultOpFinished(true, msg);
        doRefreshVaultInternal();
    } else {
        QString msg = QStringLiteral("Delete slot failed: %1").arg(QString::fromLatin1(omni_status_str(st)));
        emit logMessage(QStringLiteral("ERR"), msg);
        emit vaultOpFinished(false, msg);
    }
}

void ProgrammerWorker::formatVault()
{
    if (!m_dev) {
        emit vaultOpFinished(false, QStringLiteral("Not connected"));
        return;
    }
    omni_set_timeout_ms(m_dev, 8000);
    omni_status_t st = omni_vault_format(m_dev);
    omni_set_timeout_ms(m_dev, 4000);
    if (st == OMNI_OK) {
        emit logMessage(QStringLiteral("WARN"), QStringLiteral("W25Q128 SPI Flash Vault catalog formatted (all slots cleared)."));
        emit vaultOpFinished(true, QStringLiteral("Vault formatted."));
        doRefreshVaultInternal();
    } else {
        QString msg = QStringLiteral("Vault format failed: %1").arg(QString::fromLatin1(omni_status_str(st)));
        emit logMessage(QStringLiteral("ERR"), msg);
        emit vaultOpFinished(false, msg);
    }
}

void ProgrammerWorker::probeTarget(int iface, int vendor, quint32 freqHz, quint8 flags)
{
    omni_wire_jtag_prog_t probe;
    std::memset(&probe, 0, sizeof(probe));

    if (!m_dev) {
        emit probeFinished(false, probe, QStringLiteral("Not connected"));
        return;
    }

    omni_status_t st = omni_jtag_prog_probe(
        m_dev,
        static_cast<omni_jp_iface_t>(iface),
        static_cast<omni_jp_vendor_t>(vendor),
        freqHz,
        flags,
        &probe);

    if (st == OMNI_OK && probe.target_attached) {
        emit probeFinished(true, probe, QString());
    } else {
        QString err = (probe.status_msg[0] != '\0')
                          ? QString::fromLatin1(probe.status_msg)
                          : QString::fromLatin1(omni_status_str(st));
        emit probeFinished(false, probe, err);
    }
}

void ProgrammerWorker::runTargetProgram(const TargetProgramRequest &req)
{
    omni_wire_jtag_prog_t stMsg;
    std::memset(&stMsg, 0, sizeof(stMsg));

    if (!m_dev) {
        emit jobFinished(false, stMsg, QStringLiteral("Not connected to OmniPy board."));
        return;
    }

    m_abortRequested.store(false);
    uint8_t flags = static_cast<uint8_t>(req.flags | OMNI_JP_FLAG_ASYNC);

    if (req.use_raw_spi_ptr) {
        emit logMessage(
            QStringLiteral("INFO"),
            QStringLiteral("Starting RAW SPI ptr program: SPI=0x%1 len=%2 B -> Target=0x%3 (%4 / %5 @ %6 Hz)")
                .arg(QString::number(req.spi_addr, 16).toUpper().rightJustified(8, QLatin1Char('0')))
                .arg(req.length)
                .arg(QString::number(req.target_addr, 16).toUpper().rightJustified(8, QLatin1Char('0')))
                .arg(QString::fromLatin1(omni_jp_iface_name(req.iface)))
                .arg(QString::fromLatin1(omni_jp_vendor_name(req.vendor)))
                .arg(req.freq_hz));
    } else {
        emit logMessage(
            QStringLiteral("INFO"),
            QStringLiteral("Starting %1 tag '%2' (slot=%3, seg_mask=0x%4, %5 / %6 @ %7 Hz)")
                .arg(req.verify_only ? QStringLiteral("VERIFY") : QStringLiteral("PROGRAM"))
                .arg(req.tag)
                .arg(req.slot_index)
                .arg(QString::number(req.seg_mask, 16).toUpper().rightJustified(2, QLatin1Char('0')))
                .arg(QString::fromLatin1(omni_jp_iface_name(req.iface)))
                .arg(QString::fromLatin1(omni_jp_vendor_name(req.vendor)))
                .arg(req.freq_hz));
    }

    omni_status_t st = OMNI_OK;
    QByteArray tagU8 = req.tag.toUtf8();

    if (req.use_raw_spi_ptr) {
        st = omni_jtag_prog_spi_addr(
            m_dev, req.spi_addr, req.length, req.target_addr,
            req.iface, req.vendor, req.freq_hz, flags, &stMsg);
    } else if (req.verify_only) {
        st = omni_jtag_prog_verify_tag(
            m_dev, tagU8.constData(), req.slot_index,
            req.iface, req.vendor, req.freq_hz, req.seg_mask, flags, &stMsg);
    } else {
        st = omni_jtag_prog_tag(
            m_dev, tagU8.constData(), req.slot_index,
            req.iface, req.vendor, req.freq_hz, req.seg_mask, flags, &stMsg);
    }

    if (st != OMNI_OK) {
        QString err = (stMsg.status_msg[0] != '\0')
                          ? QString::fromLatin1(stMsg.status_msg)
                          : QString::fromLatin1(omni_status_str(st));
        emit logMessage(QStringLiteral("ERR"), QStringLiteral("Failed to launch job: %1").arg(err));
        emit jobFinished(false, stMsg, err);
        return;
    }

    /* Poll firmware status every 120 ms until DONE / ERROR / ABORTED (or immediate sync return) */
    bool abortSent = false;
    while (stMsg.state != OMNI_JP_STATE_DONE &&
           stMsg.state != OMNI_JP_STATE_ERROR &&
           stMsg.state != OMNI_JP_STATE_ABORTED) {
        emit jobProgress(stMsg);

        if (m_abortRequested.load() && !abortSent) {
            abortSent = true;
            emit logMessage(QStringLiteral("WARN"), QStringLiteral("Sending ABORT request to OmniPy firmware..."));
            (void)omni_jtag_prog_abort(m_dev);
        }

        QThread::msleep(120);

        omni_wire_jtag_prog_t cur;
        std::memset(&cur, 0, sizeof(cur));
        omni_status_t pst = omni_jtag_prog_status(m_dev, &cur);
        if (pst != OMNI_OK) {
            QString err = QStringLiteral("Lost status polling: %1").arg(QString::fromLatin1(omni_status_str(pst)));
            emit logMessage(QStringLiteral("ERR"), err);
            emit jobFinished(false, stMsg, err);
            return;
        }
        stMsg = cur;
    }

    emit jobProgress(stMsg);

    bool ok = (stMsg.state == OMNI_JP_STATE_DONE && stMsg.status == 0);
    QString msg = QString::fromLatin1(stMsg.status_msg);
    if (ok) {
        emit logMessage(
            QStringLiteral("OK"),
            QStringLiteral("%1 PASS — %2 B in %3 ms | CRC32 exp=0x%4 act=0x%5 (%6)")
                .arg(req.verify_only ? QStringLiteral("VERIFY") : QStringLiteral("PROGRAM"))
                .arg(stMsg.bytes_done)
                .arg(stMsg.elapsed_ms)
                .arg(QString::number(stMsg.crc32_expected, 16).toUpper().rightJustified(8, QLatin1Char('0')))
                .arg(QString::number(stMsg.crc32_actual, 16).toUpper().rightJustified(8, QLatin1Char('0')))
                .arg(QString::fromLatin1(stMsg.target_name)));
    } else {
        emit logMessage(
            QStringLiteral("ERR"),
            QStringLiteral("Job ended (%1, rc=%2): %3")
                .arg(QString::fromLatin1(omni_jp_state_name(stMsg.state)))
                .arg(stMsg.status)
                .arg(msg));
    }
    emit jobFinished(ok, stMsg, ok ? QString() : msg);
}

void ProgrammerWorker::eraseTarget(int iface, int vendor, quint32 freqHz,
                                   quint32 targetAddr, quint32 length, quint8 flags)
{
    if (!m_dev) {
        emit targetOpFinished(false, QStringLiteral("Not connected"));
        return;
    }
    emit logMessage(QStringLiteral("INFO"),
                    QStringLiteral("Erasing external target 0x%1 (%2 B)...")
                        .arg(QString::number(targetAddr, 16).toUpper().rightJustified(8, QLatin1Char('0')))
                        .arg(length));
    omni_set_timeout_ms(m_dev, 20000);
    omni_status_t st = omni_jtag_prog_erase(
        m_dev,
        static_cast<omni_jp_iface_t>(iface),
        static_cast<omni_jp_vendor_t>(vendor),
        freqHz, targetAddr, length, flags);
    omni_set_timeout_ms(m_dev, 4000);
    if (st == OMNI_OK) {
        emit logMessage(QStringLiteral("OK"), QStringLiteral("Target flash erase PASS."));
        emit targetOpFinished(true, QStringLiteral("Target erase PASS."));
    } else {
        QString err = QStringLiteral("Target erase failed: %1").arg(QString::fromLatin1(omni_status_str(st)));
        emit logMessage(QStringLiteral("ERR"), err);
        emit targetOpFinished(false, err);
    }
}

void ProgrammerWorker::resetTarget(int iface, quint32 freqHz, quint8 flags)
{
    if (!m_dev) {
        emit targetOpFinished(false, QStringLiteral("Not connected"));
        return;
    }
    omni_status_t st = omni_jtag_prog_reset(
        m_dev, static_cast<omni_jp_iface_t>(iface), freqHz, flags);
    if (st == OMNI_OK) {
        emit logMessage(QStringLiteral("OK"), QStringLiteral("External target reset OK."));
        emit targetOpFinished(true, QStringLiteral("Target reset OK."));
    } else {
        QString err = QStringLiteral("Target reset failed: %1").arg(QString::fromLatin1(omni_status_str(st)));
        emit logMessage(QStringLiteral("ERR"), err);
        emit targetOpFinished(false, err);
    }
}

void ProgrammerWorker::readTargetMem(int iface, int vendor, quint32 freqHz,
                                     quint32 targetAddr, quint16 length, quint8 flags)
{
    if (!m_dev) {
        emit memReadFinished(false, targetAddr, QByteArray(), QStringLiteral("Not connected"));
        return;
    }
    if (length == 0 || length > 256) length = 256;
    QByteArray buf(length, '\0');
    omni_status_t st = omni_jtag_prog_read_mem(
        m_dev,
        static_cast<omni_jp_iface_t>(iface),
        static_cast<omni_jp_vendor_t>(vendor),
        freqHz,
        targetAddr,
        reinterpret_cast<uint8_t *>(buf.data()),
        length,
        flags);
    if (st == OMNI_OK) {
        emit logMessage(QStringLiteral("OK"),
                        QStringLiteral("Read %1 B from external target @ 0x%2")
                            .arg(length)
                            .arg(QString::number(targetAddr, 16).toUpper().rightJustified(8, QLatin1Char('0'))));
        emit memReadFinished(true, targetAddr, buf, QString());
    } else {
        QString err = QStringLiteral("Memory read failed: %1").arg(QString::fromLatin1(omni_status_str(st)));
        emit logMessage(QStringLiteral("ERR"), err);
        emit memReadFinished(false, targetAddr, QByteArray(), err);
    }
}
