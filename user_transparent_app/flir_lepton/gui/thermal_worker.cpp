#include "thermal_worker.hpp"

#include <QElapsedTimer>
#include <QStringList>

#include <cstring>
#include <memory>

ThermalWorker::ThermalWorker(QObject *parent)
    : QThread(parent)
{
}

ThermalWorker::~ThermalWorker()
{
    stopAndDisconnect();
}

void ThermalWorker::connectAndStart(const QString &uri,
                                    flir_capture_mode_t mode,
                                    uint32_t spiClockHz,
                                    bool continuousStream)
{
    stopAndDisconnect();

    {
        QMutexLocker lock(&m_cfgMutex);
        m_uri = uri.trimmed();
    }
    m_mode.store(static_cast<int>(mode));
    m_spiClockHz.store(spiClockHz);
    m_spiClockDirty.store(false);
    m_streaming.store(continuousStream);
    m_singleFramePending.store(!continuousStream);
    m_ffcPending.store(false);
    m_scanPending.store(false);
    m_stopRequested.store(false);

    start();
}

void ThermalWorker::stopAndDisconnect()
{
    m_stopRequested.store(true);
    if (isRunning()) {
        wait(4000);
    }
}

void ThermalWorker::setCaptureMode(flir_capture_mode_t mode)
{
    m_mode.store(static_cast<int>(mode));
}

void ThermalWorker::setStreaming(bool streaming)
{
    m_streaming.store(streaming);
}

void ThermalWorker::requestSingleFrame()
{
    m_singleFramePending.store(true);
}

void ThermalWorker::requestFfc()
{
    m_ffcPending.store(true);
}

void ThermalWorker::requestI2cScan()
{
    m_scanPending.store(true);
}

void ThermalWorker::requestSpiClock(uint32_t hz)
{
    m_spiClockHz.store(hz);
    m_spiClockDirty.store(true);
}

QString ThermalWorker::formatI2cSummary(const flir_drv_t &drv) const
{
    if (!drv.i2c1_ready) {
        return QStringLiteral("I2C1 unavailable");
    }
    if (drv.i2c_addr_count == 0) {
        return QStringLiteral("I2C1: no devices detected");
    }
    QStringList addrs;
    for (size_t i = 0; i < drv.i2c_addr_count; ++i) {
        addrs.append(QStringLiteral("0x%1").arg(drv.i2c_addrs[i], 2, 16, QLatin1Char('0')).toUpper());
    }
    return QStringLiteral("I2C1 (%1): %2").arg(drv.i2c_addr_count).arg(addrs.join(QStringLiteral(", ")));
}

void ThermalWorker::run()
{
    QString uri;
    {
        QMutexLocker lock(&m_cfgMutex);
        uri = m_uri;
    }

    if (uri.isEmpty()) {
        emit errorOccurred(QStringLiteral("Target URI or IP address is empty."));
        return;
    }

    emit logMessage(QStringLiteral("Connecting to %1 ...").arg(uri));

    const QByteArray uriUtf8 = uri.toUtf8();
    omni_device_t *dev = omni_connect(uriUtf8.constData());
    if (!dev) {
        emit errorOccurred(QStringLiteral("Failed to connect to %1").arg(uri));
        emit connectedChanged(false, QString(), QString());
        return;
    }

    omni_set_timeout_ms(dev, 1500U);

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
            emit logMessage(QStringLiteral("Z-UDP did not respond; retrying over %1 ...").arg(tcpUri));
            omni_disconnect(dev);
            const QByteArray tcpUtf8 = tcpUri.toUtf8();
            dev = omni_connect(tcpUtf8.constData());
            if (dev) {
                omni_set_timeout_ms(dev, 1500U);
                msleep(60);
                memset(verBuf, 0, sizeof(verBuf));
                vst = omni_get_version(dev, verBuf, sizeof(verBuf));
                if (vst != OMNI_OK) {
                    msleep(80);
                    memset(verBuf, 0, sizeof(verBuf));
                    vst = omni_get_version(dev, verBuf, sizeof(verBuf));
                }
            }
        }
    }

    if (!dev || vst != OMNI_OK) {
        emit errorOccurred(QStringLiteral("Board version query failed: %1 (%2)")
                               .arg(QString::fromUtf8(omni_status_str(vst)))
                               .arg(QString::fromUtf8(dev ? omni_last_error(dev) : "connect failed")));
        if (dev) omni_disconnect(dev);
        emit connectedChanged(false, QString(), QString());
        return;
    }

    const QString boardVer = QString::fromUtf8(verBuf);
    emit logMessage(QStringLiteral("Connected to OmniPy: %1").arg(boardVer));

    auto drv = std::make_unique<flir_drv_t>();
    const uint32_t initSpiHz = m_spiClockHz.load();
    omni_status_t dst = flir_drv_init(drv.get(), dev, initSpiHz);
    if (dst != OMNI_OK) {
        emit logMessage(QStringLiteral("[WARN] I2C1/SPI3 init returned: %1")
                            .arg(QString::fromUtf8(omni_status_str(dst))));
    }

    if (drv->mod1_gpio_ready) {
        emit logMessage(QStringLiteral("MOD1 GPIO ready: PB8(~RESET)=1, PB9(~PWDN)=1, PA15(~CS)=1, PE0(VSYNC)=IN_PD"));
    }

    const QString i2cSummary = formatI2cSummary(*drv);
    emit logMessage(i2cSummary);
    if (drv->cci_online) {
        QString pnInfo;
        if (drv->part_number[0] != '\0') {
            pnInfo = QStringLiteral(" | PN=%1").arg(QString::fromUtf8(drv->part_number).trimmed());
        }
        emit logMessage(QStringLiteral("FLIR CCI (I2C1 100kHz @ 0x2A): STATUS=0x%1 | FPA=%2 C | AUX=%3 C%4")
                            .arg(drv->cci_status, 4, 16, QLatin1Char('0'))
                            .arg(drv->fpa_temp_c, 0, 'f', 2)
                            .arg(drv->aux_temp_c, 0, 'f', 2)
                            .arg(pnInfo));
    } else {
        emit logMessage(QStringLiteral("FLIR CCI (I2C1 @ 0x2A) did not reply; continuing with SPI3 burst capture."));
    }

    if (drv->spi3_ready) {
        emit logMessage(QStringLiteral("STM32 SPI3 ready: Mode 3 (CPOL=1, CPHA=1), SCK=%1 Hz (Burst VoSPI)")
                            .arg(drv->spi3.actual_clock_hz));
    }

    emit connectedChanged(true, boardVer, i2cSummary);

    QElapsedTimer fpsTimer;
    fpsTimer.start();
    int    fpsCount = 0;
    double currentFps = 0.0;
    int    consecutiveErrors = 0;

    auto res = std::make_unique<flir_frame_result_t>();

    while (!m_stopRequested.load()) {
        if (m_spiClockDirty.exchange(false)) {
            const uint32_t newHz = m_spiClockHz.load();
            omni_status_t st = flir_drv_set_spi_clock(drv.get(), newHz);
            if (st == OMNI_OK) {
                emit logMessage(QStringLiteral("Reconfigured STM32 SPI3 Mode 3 SCK -> %1 Hz")
                                    .arg(drv->spi3.actual_clock_hz));
            } else {
                emit logMessage(QStringLiteral("[WARN] SPI3 clock change failed: %1")
                                    .arg(QString::fromUtf8(omni_status_str(st))));
            }
        }

        if (m_scanPending.exchange(false)) {
            omni_status_t st = flir_drv_scan_i2c1(drv.get());
            if (st == OMNI_OK) {
                const QString summary = formatI2cSummary(*drv);
                emit logMessage(QStringLiteral("I2C1 scan complete: %1").arg(summary));
                emit connectedChanged(true, boardVer, summary);
            } else {
                emit logMessage(QStringLiteral("[WARN] I2C1 scan failed: %1")
                                    .arg(QString::fromUtf8(omni_status_str(st))));
            }
        }

        if (m_ffcPending.exchange(false)) {
            emit logMessage(QStringLiteral("Triggering FLIR Flat-Field Correction (FFC) via I2C1 @ 0x2A..."));
            const bool ok = flir_drv_run_ffc(drv.get());
            emit logMessage(ok ? QStringLiteral("FFC complete (I2C1 CCI OK).")
                               : QStringLiteral("[WARN] FFC command failed (FLIR CCI 0x2A not responding)."));
        }

        const bool doCapture = m_streaming.load() || m_singleFramePending.exchange(false);
        if (!doCapture) {
            msleep(25);
            continue;
        }

        const auto mode = static_cast<flir_capture_mode_t>(m_mode.load());
        omni_status_t st = flir_drv_capture_frame(drv.get(), mode, res.get());
        if (st != OMNI_OK) {
            consecutiveErrors++;
            if (consecutiveErrors == 1 || (consecutiveErrors % 10) == 0) {
                emit logMessage(QStringLiteral("[WARN] Frame capture failed (%1): %2")
                                    .arg(consecutiveErrors)
                                    .arg(QString::fromUtf8(omni_status_str(st))));
            }
            msleep(120);
            continue;
        }

        consecutiveErrors = 0;
        fpsCount++;
        const qint64 elapsedMs = fpsTimer.elapsed();
        if (elapsedMs >= 500) {
            currentFps = (static_cast<double>(fpsCount) * 1000.0) / static_cast<double>(elapsedMs);
            fpsCount = 0;
            fpsTimer.restart();
        }

        const int frameW = (res->width > 0) ? static_cast<int>(res->width) : static_cast<int>(OMNI_FLIR_WIDTH);
        const int frameH = (res->height > 0) ? static_cast<int>(res->height) : static_cast<int>(OMNI_FLIR_HEIGHT);
        const int nPixels = frameW * frameH;

        ThermalFramePacket pkt;
        pkt.width  = frameW;
        pkt.height = frameH;
        pkt.tempsC.resize(nPixels);
        std::memcpy(pkt.tempsC.data(), res->temps_c,
                    sizeof(float) * static_cast<size_t>(nPixels));
        thermal_compute_stats(pkt.tempsC.constData(),
                              static_cast<uint16_t>(pkt.width),
                              static_cast<uint16_t>(pkt.height),
                              &pkt.stats);

        pkt.frameSeq      = res->frame_seq;
        pkt.actualSpiHz   = res->actual_spi_hz;
        pkt.vospiRows     = static_cast<uint32_t>(res->vospi_rows);
        pkt.vospiCrcErrs  = res->vospi_crc_errs;
        pkt.vospiDiscards = res->vospi_discards;
        pkt.fpaTempC      = res->fpa_temp_c;
        pkt.auxTempC      = res->aux_temp_c;
        pkt.cciOnline     = res->cci_online;
        pkt.usedSpi3Raw   = res->used_spi3_raw;
        pkt.radiometric   = res->radiometric;
        pkt.fps           = currentFps;
        pkt.sourceLabel   = QString::fromUtf8(res->source_label);

        emit frameReady(pkt);
    }

    omni_disconnect(dev);
    emit logMessage(QStringLiteral("Disconnected from %1.").arg(uri));
    emit connectedChanged(false, QString(), QString());
}
