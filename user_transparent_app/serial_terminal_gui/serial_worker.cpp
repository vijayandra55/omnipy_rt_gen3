#include "serial_worker.hpp"

#include <cstring>

SerialWorker::SerialWorker(QObject *parent)
    : QThread(parent)
{
    m_cfg        = omni_term_default_cfg(OMNI_TERM_PORT_RS485_UART2);
    m_pendingCfg = m_cfg;
}

SerialWorker::~SerialWorker()
{
    stopAndDisconnect();
}

QString SerialWorker::formatPortSummary(const omni_term_port_cfg_t &cfg, const QString &uri)
{
    char fmt[48] = { 0 };
    omni_term_format_framing(&cfg, fmt, sizeof(fmt));
    if (cfg.port == OMNI_TERM_PORT_LOCAL_SERIAL) {
        QString devLabel = uri.isEmpty() ? QString::fromUtf8(omni_term_port_name(cfg.port)) : uri;
        if (cfg.rts_mode != OMNI_RS485_RTS_NONE) {
            return QStringLiteral("%1 | %2 | %3")
                .arg(devLabel, QString::fromUtf8(fmt), QString::fromUtf8(omni_term_rts_mode_name(cfg.rts_mode)));
        }
        return QStringLiteral("%1 | %2").arg(devLabel, QString::fromUtf8(fmt));
    }
    return QStringLiteral("%1 | %2")
        .arg(QString::fromUtf8(omni_term_port_name(cfg.port)), QString::fromUtf8(fmt));
}

void SerialWorker::connectAndStart(const QString &uri, const omni_term_port_cfg_t &cfg)
{
    stopAndDisconnect();

    {
        QMutexLocker lock(&m_mutex);
        m_uri        = uri.trimmed();
        m_cfg        = cfg;
        m_pendingCfg = cfg;
        m_txQueue.clear();
    }
    m_stopRequested.store(false);
    m_configDirty.store(false);
    m_flushPending.store(false);
    m_breakPending.store(false);
    m_loopbackPending.store(false);

    start();
}

void SerialWorker::stopAndDisconnect()
{
    m_stopRequested.store(true);
    if (isRunning()) {
        wait(4000);
    }
}

void SerialWorker::enqueueSend(const QByteArray &payload,
                               bool transactMode,
                               uint32_t transactTimeoutMs,
                               uint32_t postDelayMs)
{
    if (payload.isEmpty()) return;
    QMutexLocker lock(&m_mutex);
    if (m_txQueue.size() > 4096) {
        return; /* Prevent unbounded backlog if link is stalled */
    }
    TxJob job;
    job.data              = payload;
    job.transactMode      = transactMode;
    job.transactTimeoutMs = transactTimeoutMs ? transactTimeoutMs : 350U;
    job.postDelayMs       = postDelayMs;
    m_txQueue.enqueue(job);
}

void SerialWorker::requestApplyConfig(const omni_term_port_cfg_t &cfg)
{
    {
        QMutexLocker lock(&m_mutex);
        m_pendingCfg = cfg;
    }
    m_configDirty.store(true);
}

void SerialWorker::requestFlush()
{
    m_flushPending.store(true);
}

void SerialWorker::requestSendBreak()
{
    m_breakPending.store(true);
}

void SerialWorker::requestLoopbackTest()
{
    m_loopbackPending.store(true);
}

void SerialWorker::setRxPaused(bool paused)
{
    m_rxPaused.store(paused);
}

void SerialWorker::run()
{
    QString uri;
    omni_term_port_cfg_t activeCfg;
    {
        QMutexLocker lock(&m_mutex);
        uri       = m_uri;
        activeCfg = m_cfg;
    }

    if (uri.isEmpty()) {
        emit errorOccurred(QStringLiteral("Target address or serial port is empty."));
        emit connectedChanged(false, QString(), QString());
        return;
    }

    if (activeCfg.port == OMNI_TERM_PORT_LOCAL_SERIAL) {
        runLocalSerialLoop(uri, activeCfg);
    } else {
        runOmniBoardLoop(uri, activeCfg);
    }
}

void SerialWorker::runLocalSerialLoop(const QString &uri, omni_term_port_cfg_t activeCfg)
{
    emit statusMessage(QStringLiteral("Opening local serial port %1 ...").arg(uri));

    const QByteArray pathUtf8 = uri.toUtf8();
    char errBuf[256] = { 0 };
    omni_local_serial_t *ls = omni_local_serial_open(pathUtf8.constData(), &activeCfg, errBuf, sizeof(errBuf));
    if (!ls) {
        emit errorOccurred(QString::fromUtf8(errBuf[0] ? errBuf : "Failed to open local serial port"));
        emit connectedChanged(false, QString(), QString());
        return;
    }

    const QString summary = formatPortSummary(activeCfg, uri);
    const QString label   = QStringLiteral("Direct PC Port (%1)").arg(uri);
    emit statusMessage(QStringLiteral("Connected to %1").arg(summary));
    emit connectedChanged(true, label, summary);
    emit configApplied(activeCfg, summary);

    uint8_t rxBuf[2048];
    while (!m_stopRequested.load()) {
        if (m_configDirty.exchange(false)) {
            omni_term_port_cfg_t newCfg;
            {
                QMutexLocker lock(&m_mutex);
                newCfg = m_pendingCfg;
            }
            newCfg.port = OMNI_TERM_PORT_LOCAL_SERIAL;
            omni_status_t st = omni_local_serial_reconfigure(ls, &newCfg);
            if (st == OMNI_OK) {
                activeCfg = newCfg;
                const QString newSummary = formatPortSummary(activeCfg, uri);
                emit statusMessage(QStringLiteral("Port updated: %1").arg(newSummary));
                emit configApplied(activeCfg, newSummary);
            } else {
                emit errorOccurred(QStringLiteral("Failed to reconfigure %1: %2")
                                       .arg(uri, QString::fromUtf8(omni_status_str(st))));
            }
        }

        if (m_flushPending.exchange(false)) {
            omni_status_t st = omni_local_serial_flush(ls);
            if (st == OMNI_OK) emit statusMessage(QStringLiteral("Flushed %1 RX/TX buffers.").arg(uri));
            else               emit errorOccurred(QStringLiteral("Flush failed: %1").arg(QString::fromUtf8(omni_status_str(st))));
        }

        if (m_breakPending.exchange(false)) {
            omni_status_t st = omni_local_serial_send_break(ls, 250U);
            if (st == OMNI_OK) emit statusMessage(QStringLiteral("Sent serial BREAK signal on %1.").arg(uri));
            else               emit errorOccurred(QStringLiteral("Send BREAK failed."));
        }

        if (m_loopbackPending.exchange(false)) {
            emit loopbackFinished(false, QStringLiteral("STM32 USART1 loopback test is only available when connected to an OmniPy STM32F4 board."));
        }

        bool didWork = false;
        while (!m_stopRequested.load()) {
            TxJob job;
            {
                QMutexLocker lock(&m_mutex);
                if (m_txQueue.isEmpty()) break;
                job = m_txQueue.dequeue();
            }
            didWork = true;

            if (job.transactMode) {
                size_t got = 0;
                omni_status_t st = omni_local_serial_transact(
                    ls,
                    reinterpret_cast<const uint8_t *>(job.data.constData()),
                    static_cast<size_t>(job.data.size()),
                    rxBuf, sizeof(rxBuf),
                    job.transactTimeoutMs, &got);
                if (st == OMNI_OK) {
                    emit txSent(job.data);
                    if (got > 0U) {
                        emit rxReceived(QByteArray(reinterpret_cast<const char *>(rxBuf),
                                                   static_cast<int>(got)));
                    }
                } else {
                    emit errorOccurred(QStringLiteral("Transact failed: %1")
                                           .arg(QString::fromUtf8(omni_status_str(st))));
                }
            } else {
                size_t written = 0;
                omni_status_t st = omni_local_serial_write(
                    ls,
                    reinterpret_cast<const uint8_t *>(job.data.constData()),
                    static_cast<size_t>(job.data.size()),
                    &written);
                if (st == OMNI_OK) {
                    emit txSent(job.data);
                } else {
                    emit errorOccurred(QStringLiteral("TX failed on %1: %2")
                                           .arg(uri, QString::fromUtf8(omni_status_str(st))));
                    break;
                }
            }
            if (job.postDelayMs > 0U && !m_stopRequested.load()) {
                msleep(job.postDelayMs);
            }
        }

        if (m_stopRequested.load()) break;

        if (m_rxPaused.load()) {
            msleep(25);
            continue;
        }

        size_t got = 0;
        uint32_t pollTo = didWork ? 5U : 25U;
        omni_status_t rst = omni_local_serial_read(ls, rxBuf, sizeof(rxBuf), pollTo, &got);
        if (rst == OMNI_OK && got > 0U) {
            emit rxReceived(QByteArray(reinterpret_cast<const char *>(rxBuf), static_cast<int>(got)));
        } else if (rst == OMNI_ERR_TIMEOUT || rst == OMNI_OK) {
            /* Idle poll */
        } else {
            emit errorOccurred(QStringLiteral("Serial port %1 disconnected or I/O error.").arg(uri));
            break;
        }
    }

    omni_local_serial_close(ls);
    emit statusMessage(QStringLiteral("Closed %1.").arg(uri));
    emit connectedChanged(false, QString(), QString());
}

void SerialWorker::runOmniBoardLoop(const QString &uri, omni_term_port_cfg_t activeCfg)
{
    emit statusMessage(QStringLiteral("Connecting to OmniPy board %1 ...").arg(uri));

    const QByteArray uriUtf8 = uri.toUtf8();
    omni_device_t *dev = omni_connect(uriUtf8.constData());
    if (!dev) {
        emit errorOccurred(QStringLiteral("Failed to connect to %1").arg(uri));
        emit connectedChanged(false, QString(), QString());
        return;
    }

    omni_set_timeout_ms(dev, 1200U);

    char verBuf[128] = { 0 };
    omni_status_t vst = omni_get_version(dev, verBuf, sizeof(verBuf));
    if (vst != OMNI_OK && omni_get_protocol(dev) == OMNI_PROTO_Z_TCP) {
        msleep(80);
        memset(verBuf, 0, sizeof(verBuf));
        vst = omni_get_version(dev, verBuf, sizeof(verBuf));
    }

    /* Automatic Z-UDP -> Z-TCP fallback when a bare IP or zudp:// URI times out */
    if (vst != OMNI_OK && omni_get_protocol(dev) == OMNI_PROTO_Z_UDP) {
        QString tcpUri = uri;
        if (tcpUri.startsWith(QStringLiteral("zudp://"), Qt::CaseInsensitive)) {
            tcpUri = QStringLiteral("ztcp://") + tcpUri.mid(7);
        } else if (!tcpUri.contains(QStringLiteral("://"))) {
            tcpUri = QStringLiteral("ztcp://") + tcpUri;
        } else {
            tcpUri.clear();
        }
        if (!tcpUri.isEmpty()) {
            emit statusMessage(QStringLiteral("Z-UDP did not respond; retrying over %1 ...").arg(tcpUri));
            omni_disconnect(dev);
            const QByteArray tcpUtf8 = tcpUri.toUtf8();
            dev = omni_connect(tcpUtf8.constData());
            if (dev) {
                omni_set_timeout_ms(dev, 1200U);
                msleep(60);
                memset(verBuf, 0, sizeof(verBuf));
                vst = omni_get_version(dev, verBuf, sizeof(verBuf));
            }
        }
    }

    if (!dev || vst != OMNI_OK) {
        emit errorOccurred(QStringLiteral("Board did not respond: %1 (%2)")
                               .arg(QString::fromUtf8(omni_status_str(vst)))
                               .arg(QString::fromUtf8(dev ? omni_last_error(dev) : "connect failed")));
        if (dev) omni_disconnect(dev);
        emit connectedChanged(false, QString(), QString());
        return;
    }

    const QString boardVer = QString::fromUtf8(verBuf);
    omni_status_t cst = omni_term_apply_config(dev, &activeCfg);
    if (cst != OMNI_OK) {
        emit errorOccurred(QStringLiteral("Failed to configure %1: %2")
                               .arg(formatPortSummary(activeCfg))
                               .arg(QString::fromUtf8(omni_status_str(cst))));
        omni_disconnect(dev);
        emit connectedChanged(false, QString(), QString());
        return;
    }

    const QString summary = formatPortSummary(activeCfg);
    emit statusMessage(QStringLiteral("Connected to %1 — %2").arg(boardVer, summary));
    emit connectedChanged(true, boardVer, summary);
    emit configApplied(activeCfg, summary);

    uint8_t rxBuf[OMNI_USART1_MAX_PACKET_BYTES];
    int consecutiveErrors = 0;

    while (!m_stopRequested.load()) {
        /* 1. Apply live port / baud / framing change */
        if (m_configDirty.exchange(false)) {
            omni_term_port_cfg_t newCfg;
            {
                QMutexLocker lock(&m_mutex);
                newCfg = m_pendingCfg;
            }
            if (newCfg.port == OMNI_TERM_PORT_LOCAL_SERIAL) {
                emit statusMessage(QStringLiteral("Switching to local serial port requires Disconnect -> Connect."));
            } else {
                omni_status_t st = omni_term_apply_config(dev, &newCfg);
                if (st == OMNI_OK) {
                    activeCfg = newCfg;
                    const QString newSummary = formatPortSummary(activeCfg);
                    emit statusMessage(QStringLiteral("Port configured: %1").arg(newSummary));
                    emit configApplied(activeCfg, newSummary);
                } else {
                    emit errorOccurred(QStringLiteral("Port config failed (%1): %2")
                                           .arg(formatPortSummary(newCfg))
                                           .arg(QString::fromUtf8(omni_status_str(st))));
                }
            }
        }

        /* 2. Hardware RX/TX buffer flush */
        if (m_flushPending.exchange(false)) {
            omni_status_t st = omni_term_flush(dev, activeCfg.port);
            if (st == OMNI_OK) {
                emit statusMessage(QStringLiteral("Flushed %1 hardware buffers.")
                                       .arg(QString::fromUtf8(omni_term_port_name(activeCfg.port))));
            } else {
                emit errorOccurred(QStringLiteral("Flush failed: %1")
                                       .arg(QString::fromUtf8(omni_status_str(st))));
            }
        }

        /* 3. Break notification */
        if (m_breakPending.exchange(false)) {
            const uint8_t z = 0x00U;
            size_t wr = 0U;
            (void)omni_term_write(dev, activeCfg.port, &z, 1U, &wr);
            emit statusMessage(QStringLiteral("Sent NUL break pulse on %1.")
                                   .arg(QString::fromUtf8(omni_term_port_name(activeCfg.port))));
        }

        /* 4. Optional USART1 (K3) loopback self-test */
        if (m_loopbackPending.exchange(false)) {
            const uint32_t testBaud = (activeCfg.port == OMNI_TERM_PORT_TTL_UART1 && activeCfg.baud_rate > 0U)
                                          ? activeCfg.baud_rate : 115200U;
            emit statusMessage(QStringLiteral("Running STM32 USART1 (K3) loopback test @ %1 bps...").arg(testBaud));
            omni_status_t st = omni_term_uart1_loopback(dev, testBaud);
            /* Restore active port configuration afterward */
            (void)omni_term_apply_config(dev, &activeCfg);
            if (st == OMNI_OK) {
                emit loopbackFinished(true, QStringLiteral("USART1 (K3) loopback PASSED @ %1 bps.").arg(testBaud));
            } else {
                emit loopbackFinished(false, QStringLiteral("USART1 loopback FAILED (%1). Short K3.2 RX <-> K3.3 TX to test.")
                                                 .arg(QString::fromUtf8(omni_status_str(st))));
            }
        }

        /* 5. Drain queued TX jobs */
        bool didWork = false;
        while (!m_stopRequested.load()) {
            TxJob job;
            {
                QMutexLocker lock(&m_mutex);
                if (m_txQueue.isEmpty()) break;
                job = m_txQueue.dequeue();
            }
            didWork = true;

            if (job.transactMode) {
                size_t got = 0;
                omni_status_t st = omni_term_transact(
                    dev, activeCfg.port,
                    reinterpret_cast<const uint8_t *>(job.data.constData()),
                    static_cast<size_t>(job.data.size()),
                    rxBuf, sizeof(rxBuf),
                    job.transactTimeoutMs, &got);
                if (st == OMNI_OK) {
                    emit txSent(job.data);
                    if (got > 0U) {
                        emit rxReceived(QByteArray(reinterpret_cast<const char *>(rxBuf),
                                                   static_cast<int>(got)));
                    }
                    consecutiveErrors = 0;
                } else {
                    emit errorOccurred(QStringLiteral("Transact failed: %1")
                                           .arg(QString::fromUtf8(omni_status_str(st))));
                }
            } else {
                size_t written = 0;
                omni_status_t st = omni_term_write(
                    dev, activeCfg.port,
                    reinterpret_cast<const uint8_t *>(job.data.constData()),
                    static_cast<size_t>(job.data.size()),
                    &written);
                if (st == OMNI_OK) {
                    emit txSent(job.data);
                    consecutiveErrors = 0;
                } else {
                    emit errorOccurred(QStringLiteral("TX failed: %1")
                                           .arg(QString::fromUtf8(omni_status_str(st))));
                }
            }
            if (job.postDelayMs > 0U && !m_stopRequested.load()) {
                msleep(job.postDelayMs);
            }
        }

        if (m_stopRequested.load()) break;

        /* 6. Poll STM32 DMA RX ring buffer (short timeout keeps TX & UI snappy) */
        if (m_rxPaused.load()) {
            msleep(25);
            continue;
        }

        size_t got = 0;
        uint32_t pollTo = didWork ? 5U : 30U;
        omni_status_t rst = omni_term_read(dev, activeCfg.port, rxBuf, sizeof(rxBuf), pollTo, &got);
        if (rst == OMNI_OK) {
            consecutiveErrors = 0;
            if (got > 0U) {
                emit rxReceived(QByteArray(reinterpret_cast<const char *>(rxBuf),
                                           static_cast<int>(got)));
                /* Rapidly drain any remaining bytes in the 8 KB STM32 DMA ring */
                while (got == sizeof(rxBuf) && !m_stopRequested.load()) {
                    got = 0;
                    if (omni_term_read(dev, activeCfg.port, rxBuf, sizeof(rxBuf), 0U, &got) != OMNI_OK || got == 0U) {
                        break;
                    }
                    emit rxReceived(QByteArray(reinterpret_cast<const char *>(rxBuf),
                                               static_cast<int>(got)));
                }
            }
        } else if (rst == OMNI_ERR_TIMEOUT) {
            /* Idle poll timeout is normal */
        } else {
            consecutiveErrors++;
            if (consecutiveErrors == 1 || (consecutiveErrors % 10) == 0) {
                emit errorOccurred(QStringLiteral("RX read error (%1): %2")
                                       .arg(consecutiveErrors)
                                       .arg(QString::fromUtf8(omni_status_str(rst))));
            }
            if (rst == OMNI_ERR_IO || rst == OMNI_ERR_NOT_CONNECTED) {
                break;
            }
            msleep(100);
        }
    }

    omni_disconnect(dev);
    emit statusMessage(QStringLiteral("Disconnected from %1.").arg(uri));
    emit connectedChanged(false, QString(), QString());
}
