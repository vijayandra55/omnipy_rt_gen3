#include "siggen_worker.hpp"

#include <algorithm>
#include <cmath>
#include <complex>
#include <cstring>

#ifndef M_PI
  #define M_PI 3.14159265358979323846
#endif

/* ============================================================================
 * Shared Helpers: Waveform Names, Preset LUTs, Stats, Radix-2 FFT
 * ============================================================================ */

QString waveShapeName(int shape)
{
    switch (shape) {
    case OMNI_DAC_WAVE_DC:           return QStringLiteral("DC");
    case OMNI_DAC_WAVE_SINE:         return QStringLiteral("Sine");
    case OMNI_DAC_WAVE_SQUARE:       return QStringLiteral("Square / PWM");
    case OMNI_DAC_WAVE_TRIANGLE:     return QStringLiteral("Triangle");
    case OMNI_DAC_WAVE_SAWTOOTH:     return QStringLiteral("Sawtooth");
    case OMNI_DAC_WAVE_REV_SAWTOOTH: return QStringLiteral("Rev-Sawtooth");
    case OMNI_DAC_WAVE_CUSTOM:       return QStringLiteral("Custom LUT");
    default:                         return QStringLiteral("Unknown");
    }
}

QVector<uint16_t> generateLutPreset(const QString &presetKey, int points)
{
    if (points < 2) points = 2;
    if (points > static_cast<int>(OMNI_DAC_MAX_LUT_POINTS)) {
        points = static_cast<int>(OMNI_DAC_MAX_LUT_POINTS);
    }

    QVector<uint16_t> lut(points);
    for (int i = 0; i < points; ++i) {
        const double t = static_cast<double>(i) / static_cast<double>(points); /* [0, 1) */
        double v = 1.65;

        if (presetKey == QStringLiteral("sinc")) {
            const double x = (t - 0.5) * 6.0 * M_PI;
            const double s = (std::fabs(x) < 1e-6) ? 1.0 : (std::sin(x) / x);
            v = 1.65 + 1.35 * s;
        } else if (presetKey == QStringLiteral("ecg")) {
            /* Synthetic P-QRS-T cardiac complex */
            const double p  =  0.22 * std::exp(-std::pow((t - 0.18) / 0.035, 2.0));
            const double q  = -0.25 * std::exp(-std::pow((t - 0.34) / 0.012, 2.0));
            const double r  =  1.50 * std::exp(-std::pow((t - 0.38) / 0.014, 2.0));
            const double s  = -0.40 * std::exp(-std::pow((t - 0.42) / 0.014, 2.0));
            const double tw =  0.42 * std::exp(-std::pow((t - 0.62) / 0.055, 2.0));
            v = 1.15 + p + q + r + s + tw;
        } else if (presetKey == QStringLiteral("exp")) {
            v = 0.25 + 2.80 * std::exp(-4.8 * t);
        } else if (presetKey == QStringLiteral("am")) {
            /* AM modulated 8-cycle carrier with 1-cycle envelope */
            const double env = 0.5 * (1.0 - std::cos(2.0 * M_PI * t));
            v = 1.65 + 1.30 * env * std::sin(2.0 * M_PI * 8.0 * t);
        } else if (presetKey == QStringLiteral("chirp")) {
            /* Linear frequency sweep 1x -> 7x within one period */
            const double phase = 2.0 * M_PI * (t + 3.0 * t * t);
            v = 1.65 + 1.25 * std::sin(phase);
        } else if (presetKey == QStringLiteral("gaussian")) {
            v = 0.25 + 2.80 * std::exp(-std::pow((t - 0.5) / 0.12, 2.0));
        } else if (presetKey == QStringLiteral("staircase")) {
            const int step = std::min(7, static_cast<int>(t * 8.0));
            v = 0.25 + (2.80 * static_cast<double>(step) / 7.0);
        } else {
            /* "harmonic": fundamental + 3rd + 5th harmonic */
            v = 1.65 + 0.90 * std::sin(2.0 * M_PI * t)
                     + 0.38 * std::sin(6.0 * M_PI * t)
                     + 0.18 * std::sin(10.0 * M_PI * t);
        }

        if (v < 0.0) v = 0.0;
        if (v > 3.3) v = 3.3;
        lut[i] = omni_dac_volts_to_raw(static_cast<float>(v));
    }
    return lut;
}

static void radix2FftInPlace(std::vector<std::complex<double>> &a)
{
    const size_t n = a.size();
    if (n <= 1) return;

    for (size_t i = 1, j = 0; i < n; ++i) {
        size_t bit = n >> 1;
        for (; j & bit; bit >>= 1) {
            j ^= bit;
        }
        j ^= bit;
        if (i < j) std::swap(a[i], a[j]);
    }

    for (size_t len = 2; len <= n; len <<= 1) {
        const double ang = -2.0 * M_PI / static_cast<double>(len);
        const std::complex<double> wlen(std::cos(ang), std::sin(ang));
        for (size_t i = 0; i < n; i += len) {
            std::complex<double> w(1.0, 0.0);
            for (size_t j = 0; j < len / 2; ++j) {
                const std::complex<double> u = a[i + j];
                const std::complex<double> v = a[i + j + len / 2] * w;
                a[i + j]           = u + v;
                a[i + j + len / 2] = u - v;
                w *= wlen;
            }
        }
    }
}

void computeSpectrumFFT(const QVector<float> &volts,
                        uint32_t sampleRateHz,
                        QVector<float> &outFreqsHz,
                        QVector<float> &outMagDb,
                        float &outPeakFreqHz)
{
    outFreqsHz.clear();
    outMagDb.clear();
    outPeakFreqHz = 0.0f;

    if (volts.size() < 16 || sampleRateHz == 0) return;

    /* Largest power-of-2 <= volts.size() (up to 512) */
    size_t n = 1;
    while ((n << 1) <= static_cast<size_t>(volts.size()) && (n << 1) <= 512) {
        n <<= 1;
    }
    if (n < 16) return;

    double mean = 0.0;
    for (size_t i = 0; i < n; ++i) mean += static_cast<double>(volts[static_cast<int>(i)]);
    mean /= static_cast<double>(n);

    std::vector<std::complex<double>> buf(n);
    double winSum = 0.0;
    for (size_t i = 0; i < n; ++i) {
        const double w = 0.5 * (1.0 - std::cos(2.0 * M_PI * static_cast<double>(i) / static_cast<double>(n - 1)));
        winSum += w;
        buf[i] = std::complex<double>((static_cast<double>(volts[static_cast<int>(i)]) - mean) * w, 0.0);
    }

    radix2FftInPlace(buf);

    const size_t half = n / 2;
    outFreqsHz.resize(static_cast<int>(half));
    outMagDb.resize(static_cast<int>(half));

    std::vector<double> mags(half, 0.0);
    double bestMag = 0.0;
    size_t bestBin = 0;
    const double binHz = static_cast<double>(sampleRateHz) / static_cast<double>(n);
    const double scale = (winSum > 0.0) ? (2.0 / winSum) : (2.0 / static_cast<double>(n));

    for (size_t k = 0; k < half; ++k) {
        const double mag = std::abs(buf[k]) * scale;
        mags[k] = mag;
        outFreqsHz[static_cast<int>(k)] = static_cast<float>(static_cast<double>(k) * binHz);
        const double db = 20.0 * std::log10(std::max(mag, 1e-5));
        outMagDb[static_cast<int>(k)] = static_cast<float>(std::clamp(db, -90.0, 20.0));
        if (k >= 1 && mag > bestMag) {
            bestMag = mag;
            bestBin = k;
        }
    }

    /* Parabolic interpolation around peak bin for accurate frequency readout */
    if (bestBin >= 1 && bestMag > 0.015) {
        double fracBin = static_cast<double>(bestBin);
        if (bestBin + 1 < half) {
            const double yL = mags[bestBin - 1];
            const double yC = mags[bestBin];
            const double yR = mags[bestBin + 1];
            const double denom = (yL - 2.0 * yC + yR);
            if (std::fabs(denom) > 1e-12) {
                const double delta = 0.5 * (yL - yR) / denom;
                if (delta >= -0.5 && delta <= 0.5) {
                    fracBin += delta;
                }
            }
        }
        outPeakFreqHz = static_cast<float>(fracBin * binHz);
    }
}

ChannelStats computeChannelStats(const QVector<float> &volts,
                                 const QVector<uint16_t> &raw,
                                 uint32_t sampleRateHz)
{
    ChannelStats st;
    const int n = volts.size();
    if (n <= 0) return st;

    st.valid = true;
    float mn = volts[0];
    float mx = volts[0];
    double sum = 0.0;
    for (int i = 0; i < n; ++i) {
        const float v = volts[i];
        if (v < mn) mn = v;
        if (v > mx) mx = v;
        sum += static_cast<double>(v);
    }
    const double mean = sum / static_cast<double>(n);

    double sq = 0.0;
    int aboveMid = 0;
    const float mid = 0.5f * (mn + mx);
    for (int i = 0; i < n; ++i) {
        const double d = static_cast<double>(volts[i]) - mean;
        sq += d * d;
        if (volts[i] >= mid) aboveMid++;
    }

    st.minV       = mn;
    st.maxV       = mx;
    st.meanV      = static_cast<float>(mean);
    st.vppV       = mx - mn;
    st.vrmsAcV    = static_cast<float>(std::sqrt(sq / static_cast<double>(n)));
    st.dutyEstPct = (st.vppV > 0.08f) ? (100.0f * static_cast<float>(aboveMid) / static_cast<float>(n)) : 0.0f;
    st.latestRaw  = (!raw.isEmpty()) ? raw.last() : 0;

    /* Sub-sample linearly-interpolated rising-edge frequency estimate */
    if (sampleRateHz > 0 && st.vppV > 0.06f && n >= 8) {
        const float thresh = mid;
        const float hyst   = st.vppV * 0.12f;
        int state = 0; /* -1 = armed low, +1 = high */
        double firstCross = -1.0;
        double lastCross  = -1.0;
        int crossings = 0;

        for (int i = 0; i < n; ++i) {
            const float v = volts[i];
            if (v < thresh - hyst) {
                state = -1;
            } else if (v > thresh + hyst) {
                if (state == -1) {
                    /* Walk back to exact threshold crossing for sub-sample precision */
                    double exactIdx = static_cast<double>(i);
                    for (int k = i; k > 0; --k) {
                        if (volts[k - 1] <= thresh && volts[k] >= thresh) {
                            const double dv = static_cast<double>(volts[k] - volts[k - 1]);
                            const double frac = (dv > 1e-6) ? ((static_cast<double>(thresh) - volts[k - 1]) / dv) : 0.0;
                            exactIdx = static_cast<double>(k - 1) + std::clamp(frac, 0.0, 1.0);
                            break;
                        }
                    }
                    if (firstCross < 0.0) firstCross = exactIdx;
                    lastCross = exactIdx;
                    crossings++;
                }
                state = 1;
            }
        }

        if (crossings >= 2 && lastCross > firstCross) {
            const double avgPeriodSmp = (lastCross - firstCross) / static_cast<double>(crossings - 1);
            st.estFreqHz = static_cast<float>(static_cast<double>(sampleRateHz) / avgPeriodSmp);
        }
    }

    /* FFT peak frequency estimate (also useful when waveform has harmonics/noise) */
    QVector<float> fBins, dbBins;
    computeSpectrumFFT(volts, sampleRateHz, fBins, dbBins, st.peakFftHz);
    if (st.estFreqHz <= 0.0f && st.peakFftHz > 0.0f) {
        st.estFreqHz = st.peakFftHz;
    }

    return st;
}

/* ============================================================================
 * SigGenWorker — Dedicated Thread for Z-Protocol DAC + ADC I/O
 * ============================================================================ */

SigGenWorker::SigGenWorker(QObject *parent)
    : QObject(parent)
{
}

SigGenWorker::~SigGenWorker()
{
    disconnectBoard();
}

void SigGenWorker::emitLog(int level, const QString &msg)
{
    emit logMessage(level, msg);
}

uint8_t SigGenWorker::dacWireChannel(int boardChannel) const
{
    /*
     * OmniPy STM32F429 Gen3 (wifi_omnipy_v105C) 2x4 J5 Analog Header:
     *   - Silkscreen DAC0 (J5.2)   = STM32 PA5 = DAC2 (wire ch=2) <-> ADC0 (J5.5-6 = PC0 = ADC1)
     *   - Silkscreen DAC1 (J5.4,7) = STM32 PA4 = DAC1 (wire ch=1) <-> ADC1 (J5.8   = PC1 = ADC2)
     */
    if (m_j5Silkscreen) {
        return (boardChannel == 0) ? 2U : 1U;
    }
    return (boardChannel == 0) ? 1U : 2U;
}

void SigGenWorker::connectBoard(const QString &uri)
{
    if (m_dev) {
        disconnectBoard();
    }

    const QString cleanUri = uri.trimmed();
    if (cleanUri.isEmpty()) {
        emitLog(SIGGEN_LOG_ERROR, QStringLiteral("Connection URI is empty."));
        emit connectionChanged(false, QString(), QString());
        return;
    }

    emitLog(SIGGEN_LOG_INFO, QStringLiteral("Connecting to %1 ...").arg(cleanUri));
    QByteArray u8 = cleanUri.toUtf8();
    m_dev = omni_connect(u8.constData());
    if (!m_dev) {
        emitLog(SIGGEN_LOG_ERROR, QStringLiteral("Failed to open connection to %1").arg(cleanUri));
        emit connectionChanged(false, QString(), cleanUri);
        return;
    }

    omni_set_timeout_ms(m_dev, 1200U);
    omni_set_retries(m_dev, 2);

    char ver[128] = {0};
    omni_status_t st = omni_get_version(m_dev, ver, sizeof(ver));
    if (st != OMNI_OK) {
        emitLog(SIGGEN_LOG_ERROR,
                QStringLiteral("Board did not respond to version probe (%1): %2")
                    .arg(QString::fromLatin1(omni_status_str(st)),
                         QString::fromUtf8(omni_last_error(m_dev))));
        omni_disconnect(m_dev);
        m_dev = nullptr;
        emit connectionChanged(false, QString(), cleanUri);
        return;
    }

    /* Ensure board is in Standard peripheral mode so DAC/ADC commands succeed */
    omni_board_mode_t mode = OMNI_MODE_STANDARD;
    if (omni_get_board_mode(m_dev, &mode) == OMNI_OK && mode != OMNI_MODE_STANDARD) {
        emitLog(SIGGEN_LOG_WARN, QStringLiteral("Board was in mode %1 — switching to Standard mode...").arg(static_cast<int>(mode)));
        (void)omni_set_board_mode(m_dev, OMNI_MODE_STANDARD);
    }

    /* Query current DDS status & die temp */
    omni_dac_wave_status_t ws;
    std::memset(&ws, 0, sizeof(ws));
    if (omni_dac_ch_wave_status(m_dev, 1U, &ws) == OMNI_OK) {
        if (ws.dds_sample_rate_hz > 0U) m_lastDdsRate = ws.dds_sample_rate_hz;
        m_dac0Running = m_j5Silkscreen ? ws.ch2_running : ws.ch1_running;
        m_dac1Running = m_j5Silkscreen ? ws.ch1_running : ws.ch2_running;
    }
    (void)omni_adc_read_chip_temp_c(m_dev, &m_lastChipTemp, nullptr);

    m_uri          = cleanUri;
    m_frameSeq     = 0;
    m_lastFrameMs  = omni_monotonic_ms();
    m_lastAuxMs    = m_lastFrameMs;
    m_smoothFps    = 0.0f;
    m_consecErrors = 0;

    QString verStr = QString::fromUtf8(ver);
    emitLog(SIGGEN_LOG_OK,
            QStringLiteral("Connected to %1 | Firmware: %2 | TIM6 DDS: %3 Hz | Die Temp: %4 C")
                .arg(m_uri, verStr)
                .arg(m_lastDdsRate)
                .arg(static_cast<double>(m_lastChipTemp), 0, 'f', 1));
    emit connectionChanged(true, verStr, m_uri);

    if (!m_scopeTimer) {
        m_scopeTimer = new QTimer(this);
        m_scopeTimer->setSingleShot(false);
        connect(m_scopeTimer, &QTimer::timeout, this, &SigGenWorker::onScopeTick);
    }
    m_scopeTimer->setInterval(m_refreshMs);
    if (m_scopeRunning) {
        m_scopeTimer->start();
    }
    /* Grab an immediate first frame */
    captureSingle();
}

void SigGenWorker::disconnectBoard()
{
    if (m_scopeTimer) {
        m_scopeTimer->stop();
    }
    if (m_dev) {
        emitLog(SIGGEN_LOG_INFO, QStringLiteral("Disconnecting from %1").arg(m_uri));
        omni_disconnect(m_dev);
        m_dev = nullptr;
        m_dac0Running = false;
        m_dac1Running = false;
        emit connectionChanged(false, QString(), m_uri);
    }
}

void SigGenWorker::setJ5SilkscreenMapping(bool useJ5Silkscreen)
{
    m_j5Silkscreen = useJ5Silkscreen;
    emitLog(SIGGEN_LOG_INFO,
            useJ5Silkscreen
                ? QStringLiteral("Channel mapping: J5 2x4 Silkscreen (DAC0=PA5 <-> ADC0=PC0, DAC1=PA4 <-> ADC1=PC1)")
                : QStringLiteral("Channel mapping: STM32 Peripheral ID (DAC1=PA4 <-> ADC1=PC0, DAC2=PA5 <-> ADC2=PC1)"));
}

void SigGenWorker::setVrefVolts(float vrefV)
{
    if (vrefV >= 1.8f && vrefV <= 3.6f) {
        m_vrefV = vrefV;
    }
}

bool SigGenWorker::applyChannelInternal(const ChannelGenConfig &cfg, QString *outDetail)
{
    if (!m_dev) {
        if (outDetail) *outDetail = QStringLiteral("Not connected");
        return false;
    }

    const uint8_t wireCh = dacWireChannel(cfg.boardChannel);
    const QString chTag = (cfg.boardChannel == 0)
                              ? (m_j5Silkscreen ? QStringLiteral("DAC0 (PA5)") : QStringLiteral("DAC1 (PA4)"))
                              : (m_j5Silkscreen ? QStringLiteral("DAC1 (PA4)") : QStringLiteral("DAC2 (PA5)"));

    if (!cfg.enabled) {
        omni_status_t st = omni_dac_ch_wave_stop(m_dev, wireCh);
        if (st == OMNI_OK) {
            st = omni_dac_ch_stop(m_dev, wireCh);
        }
        if (st != OMNI_OK) {
            emitLog(SIGGEN_LOG_ERROR,
                    QStringLiteral("%1 stop failed: %2").arg(chTag, QString::fromLatin1(omni_status_str(st))));
            if (outDetail) *outDetail = QStringLiteral("Stop error");
            return false;
        }
        if (cfg.boardChannel == 0) m_dac0Running = false;
        else m_dac1Running = false;

        QString detail = QStringLiteral("OFF");
        if (outDetail) *outDetail = detail;
        emitLog(SIGGEN_LOG_INFO, QStringLiteral("%1 output stopped.").arg(chTag));
        return true;
    }

    omni_status_t st = OMNI_OK;
    QString detail;

    if (cfg.shape == OMNI_DAC_WAVE_DC) {
        /* Stop any running DDS wave on this channel, enable static DAC, and set exact voltage */
        (void)omni_dac_ch_wave_stop(m_dev, wireCh);
        st = omni_dac_ch_start(m_dev, wireCh);
        if (st == OMNI_OK) {
            const float vClamped = static_cast<float>(std::clamp(cfg.offsetV, 0.0, 3.3));
            const uint16_t raw = omni_dac_volts_to_raw(vClamped);
            st = omni_dac_ch_write_raw(m_dev, wireCh,
                                       (wireCh == 1U) ? raw : 0U,
                                       (wireCh == 2U) ? raw : 0U);
            detail = QStringLiteral("DC %1 V (raw %2)")
                         .arg(static_cast<double>(vClamped), 0, 'f', 3)
                         .arg(raw);
        }
    } else if (cfg.shape == OMNI_DAC_WAVE_CUSTOM) {
        QVector<uint16_t> lut = cfg.customLut;
        if (lut.size() < 2) {
            lut = generateLutPreset(QStringLiteral("harmonic"), 256);
        }
        if (lut.size() > static_cast<int>(OMNI_DAC_MAX_LUT_POINTS)) {
            lut.resize(static_cast<int>(OMNI_DAC_MAX_LUT_POINTS));
        }
        st = omni_dac_ch_wave_start_custom(m_dev, wireCh,
                                           static_cast<float>(cfg.freqHz),
                                           lut.constData(),
                                           static_cast<uint16_t>(lut.size()),
                                           static_cast<float>(cfg.phaseDeg),
                                           cfg.durationMs);
        detail = QStringLiteral("LUT(%1) · %2 Hz")
                     .arg(lut.size())
                     .arg(cfg.freqHz, 0, 'f', (cfg.freqHz < 100.0) ? 1 : 0);
    } else {
        omni_dac_wave_config_t wcfg;
        std::memset(&wcfg, 0, sizeof(wcfg));
        wcfg.shape       = static_cast<omni_dac_wave_shape_t>(cfg.shape);
        wcfg.freq_hz     = static_cast<float>(cfg.freqHz);
        wcfg.amp_vpp     = static_cast<float>(cfg.ampVpp);
        wcfg.offset_v    = static_cast<float>(cfg.offsetV);
        wcfg.duty_pct    = static_cast<float>(cfg.dutyPct);
        wcfg.phase_deg   = static_cast<float>(cfg.phaseDeg);
        wcfg.duration_ms = cfg.durationMs;

        st = omni_dac_ch_wave_start(m_dev, wireCh, &wcfg);
        detail = QStringLiteral("%1 · %2 Hz · %3 Vpp")
                     .arg(waveShapeName(cfg.shape))
                     .arg(cfg.freqHz, 0, 'f', (cfg.freqHz < 100.0) ? 1 : 0)
                     .arg(cfg.ampVpp, 0, 'f', 2);
        if (cfg.phaseDeg > 0.05) {
            detail += QStringLiteral(" · %1°").arg(cfg.phaseDeg, 0, 'f', 0);
        }
    }

    if (st != OMNI_OK) {
        emitLog(SIGGEN_LOG_ERROR,
                QStringLiteral("%1 apply failed: %2").arg(chTag, QString::fromLatin1(omni_status_str(st))));
        if (outDetail) *outDetail = QStringLiteral("Error: %1").arg(QString::fromLatin1(omni_status_str(st)));
        return false;
    }

    if (cfg.boardChannel == 0) m_dac0Running = true;
    else m_dac1Running = true;

    if (outDetail) *outDetail = detail;
    emitLog(SIGGEN_LOG_OK, QStringLiteral("%1 -> %2").arg(chTag, detail));
    return true;
}

void SigGenWorker::applyChannel(const ChannelGenConfig &cfg)
{
    QString detail;
    bool ok = applyChannelInternal(cfg, &detail);
    emit channelApplied(cfg.boardChannel, ok && cfg.enabled, detail);
}

void SigGenWorker::applyDualChannels(const ChannelGenConfig &ch0, const ChannelGenConfig &ch1)
{
    QString d0, d1;
    bool ok0 = applyChannelInternal(ch0, &d0);
    bool ok1 = applyChannelInternal(ch1, &d1);
    emit channelApplied(0, ok0 && ch0.enabled, d0);
    emit channelApplied(1, ok1 && ch1.enabled, d1);
}

void SigGenWorker::stopChannel(int boardChannel)
{
    ChannelGenConfig cfg;
    cfg.boardChannel = boardChannel;
    cfg.enabled      = false;
    applyChannel(cfg);
}

void SigGenWorker::stopAllOutputs()
{
    if (!m_dev) return;
    omni_status_t st1 = omni_dac_ch_wave_stop(m_dev, 3U);
    omni_status_t st2 = omni_dac_ch_stop(m_dev, 3U);
    m_dac0Running = false;
    m_dac1Running = false;
    if (st1 == OMNI_OK && st2 == OMNI_OK) {
        emitLog(SIGGEN_LOG_WARN, QStringLiteral("ALL DAC outputs stopped (DAC0 + DAC1 OFF)."));
    } else {
        emitLog(SIGGEN_LOG_ERROR, QStringLiteral("Error stopping all DAC outputs."));
    }
    emit channelApplied(0, false, QStringLiteral("OFF"));
    emit channelApplied(1, false, QStringLiteral("OFF"));
}

void SigGenWorker::setScopeRunning(bool running)
{
    m_scopeRunning = running;
    if (m_scopeTimer) {
        if (running && m_dev) {
            m_scopeTimer->setInterval(m_refreshMs);
            m_scopeTimer->start();
        } else {
            m_scopeTimer->stop();
        }
    }
}

void SigGenWorker::setScopeSettings(int captureMode, uint32_t sampleRateHz, int sampleCount, int refreshMs)
{
    m_captureMode  = std::clamp(captureMode, 0, 2);
    m_sampleRateHz = sampleRateHz;
    m_sampleCount  = std::clamp(sampleCount, 32, 512);
    m_refreshMs    = std::clamp(refreshMs, 40, 2000);
    if (m_scopeTimer && m_scopeTimer->isActive()) {
        m_scopeTimer->setInterval(m_refreshMs);
    }
}

bool SigGenWorker::captureBurstInternal(ScopeCaptureFrame &frame, bool queryTempAndDds)
{
    if (!m_dev) return false;

    frame = ScopeCaptureFrame{};
    frame.captureMode = m_captureMode;

    omni_adc_burst_info_t binfo;
    std::memset(&binfo, 0, sizeof(binfo));
    omni_status_t st = OMNI_OK;

    if (m_captureMode == 0) {
        /* Dual synchronized ADC0 (PC0=ch1) + ADC1 (PC1=ch2), up to 256 pairs */
        const uint16_t pairs = static_cast<uint16_t>(std::clamp(m_sampleCount, 32, 256));
        const uint32_t perChRate = (m_sampleRateHz > 100000U) ? 100000U : m_sampleRateHz;
        uint16_t buf0[256] = {0};
        uint16_t buf1[256] = {0};

        st = omni_adc_dual_read_burst(m_dev, buf0, buf1, pairs, perChRate, &binfo);
        if (st != OMNI_OK) return false;

        const int got = static_cast<int>(binfo.count);
        frame.adc0Raw.resize(got);
        frame.adc1Raw.resize(got);
        frame.adc0Volts.resize(got);
        frame.adc1Volts.resize(got);
        for (int i = 0; i < got; ++i) {
            frame.adc0Raw[i]   = buf0[i];
            frame.adc1Raw[i]   = buf1[i];
            frame.adc0Volts[i] = omni_adc_raw_to_volts(buf0[i], m_vrefV);
            frame.adc1Volts[i] = omni_adc_raw_to_volts(buf1[i], m_vrefV);
        }
        frame.actualRateHz = binfo.actual_rate_hz;
        frame.durationUs   = binfo.duration_us;
        frame.stats0       = computeChannelStats(frame.adc0Volts, frame.adc0Raw, frame.actualRateHz);
        frame.stats1       = computeChannelStats(frame.adc1Volts, frame.adc1Raw, frame.actualRateHz);
    } else {
        /* Single channel burst up to 512 samples @ up to 200 kHz */
        const uint8_t adcWireCh = (m_captureMode == 1) ? 1U : 2U;
        const uint16_t cnt = static_cast<uint16_t>(std::clamp(m_sampleCount, 32, 512));
        const uint32_t rate = (m_sampleRateHz > 200000U) ? 200000U : m_sampleRateHz;
        uint16_t buf[512] = {0};

        st = omni_adc_ch_read_burst(m_dev, adcWireCh, buf, cnt, rate, &binfo);
        if (st != OMNI_OK) return false;

        const int got = static_cast<int>(binfo.count);
        QVector<uint16_t> rawVec(got);
        QVector<float>    voltVec(got);
        for (int i = 0; i < got; ++i) {
            rawVec[i]  = buf[i];
            voltVec[i] = omni_adc_raw_to_volts(buf[i], m_vrefV);
        }
        frame.actualRateHz = binfo.actual_rate_hz;
        frame.durationUs   = binfo.duration_us;
        if (m_captureMode == 1) {
            frame.adc0Raw   = rawVec;
            frame.adc0Volts = voltVec;
            frame.stats0    = computeChannelStats(frame.adc0Volts, frame.adc0Raw, frame.actualRateHz);
        } else {
            frame.adc1Raw   = rawVec;
            frame.adc1Volts = voltVec;
            frame.stats1    = computeChannelStats(frame.adc1Volts, frame.adc1Raw, frame.actualRateHz);
        }
    }

    const uint64_t nowMs = omni_monotonic_ms();
    if (queryTempAndDds || (nowMs - m_lastAuxMs) >= 2500ULL) {
        m_lastAuxMs = nowMs;
        float tc = 0.0f;
        if (omni_adc_read_chip_temp_c(m_dev, &tc, nullptr) == OMNI_OK) {
            m_lastChipTemp = tc;
        }
        omni_dac_wave_status_t ws;
        std::memset(&ws, 0, sizeof(ws));
        if (omni_dac_ch_wave_status(m_dev, 1U, &ws) == OMNI_OK) {
            if (ws.dds_sample_rate_hz > 0U) m_lastDdsRate = ws.dds_sample_rate_hz;
            m_dac0Running = m_j5Silkscreen ? ws.ch2_running : ws.ch1_running;
            m_dac1Running = m_j5Silkscreen ? ws.ch1_running : ws.ch2_running;
        }
    }

    if (m_lastFrameMs > 0 && nowMs > m_lastFrameMs) {
        const float instFps = 1000.0f / static_cast<float>(nowMs - m_lastFrameMs);
        m_smoothFps = (m_smoothFps <= 0.01f) ? instFps : (0.75f * m_smoothFps + 0.25f * instFps);
    }
    m_lastFrameMs = nowMs;

    frame.seq         = ++m_frameSeq;
    frame.ddsRateHz   = m_lastDdsRate;
    frame.dac0Running = m_dac0Running;
    frame.dac1Running = m_dac1Running;
    frame.chipTempC   = m_lastChipTemp;
    frame.captureFps  = m_smoothFps;
    return true;
}

void SigGenWorker::captureSingle()
{
    if (!m_dev) return;
    ScopeCaptureFrame frame;
    if (captureBurstInternal(frame, true)) {
        m_consecErrors = 0;
        emit scopeFrameReady(frame);
    } else {
        emitLog(SIGGEN_LOG_WARN,
                QStringLiteral("ADC burst capture failed: %1").arg(QString::fromUtf8(omni_last_error(m_dev))));
    }
}

void SigGenWorker::onScopeTick()
{
    if (!m_dev || !m_scopeRunning) return;

    ScopeCaptureFrame frame;
    if (captureBurstInternal(frame, false)) {
        m_consecErrors = 0;
        emit scopeFrameReady(frame);
    } else {
        m_consecErrors++;
        if (m_consecErrors == 1 || (m_consecErrors % 10) == 0) {
            emitLog(SIGGEN_LOG_WARN,
                    QStringLiteral("Live capture error #%1: %2")
                        .arg(m_consecErrors)
                        .arg(QString::fromUtf8(omni_last_error(m_dev))));
        }
    }
}

void SigGenWorker::runLoopbackTest()
{
    LoopbackTestReport rep;
    if (!m_dev) {
        rep.summary = QStringLiteral("Not connected to board.");
        emit loopbackTestFinished(rep);
        return;
    }

    const bool wasRunning = m_scopeRunning;
    if (m_scopeTimer) m_scopeTimer->stop();

    emitLog(SIGGEN_LOG_INFO,
            QStringLiteral("=== Starting Dual-Channel Loopback Self-Test (DAC0->ADC0 & DAC1->ADC1) ==="));

    /* Step 1: Stop DDS waves and run 5-point cross-swept DC linearity test */
    (void)omni_dac_ch_wave_stop(m_dev, 3U);
    if (omni_dac_ch_start(m_dev, 3U) != OMNI_OK) {
        rep.summary = QStringLiteral("Failed to start DAC channels.");
        emitLog(SIGGEN_LOG_ERROR, rep.summary);
        if (wasRunning && m_scopeTimer) m_scopeTimer->start();
        emit loopbackTestFinished(rep);
        return;
    }

    static const float kSteps[5] = { 0.30f, 0.95f, 1.65f, 2.40f, 3.00f };
    const uint8_t ch0Wire = dacWireChannel(0); /* DAC0 -> PA5 (ch2) on J5 */
    bool dcOk = true;

    for (int i = 0; i < 5; ++i) {
        const float vSet0 = kSteps[i];
        const float vSet1 = kSteps[4 - i];
        const uint16_t raw0 = omni_dac_volts_to_raw(vSet0);
        const uint16_t raw1 = omni_dac_volts_to_raw(vSet1);

        /* wire ch1 = PA4, wire ch2 = PA5 */
        const uint16_t w1 = (ch0Wire == 1U) ? raw0 : raw1;
        const uint16_t w2 = (ch0Wire == 2U) ? raw0 : raw1;

        if (omni_dac_ch_write_raw(m_dev, 3U, w1, w2) != OMNI_OK) {
            dcOk = false;
            emitLog(SIGGEN_LOG_ERROR, QStringLiteral("DC step %1 DAC write failed.").arg(i + 1));
            break;
        }
        omni_sleep_ms(20U);

        uint16_t a0 = 0, a1 = 0;
        if (omni_adc_dual_read_raw(m_dev, &a0, &a1) != OMNI_OK) {
            dcOk = false;
            emitLog(SIGGEN_LOG_ERROR, QStringLiteral("DC step %1 ADC read failed.").arg(i + 1));
            break;
        }

        const float m0 = omni_adc_raw_to_volts(a0, m_vrefV);
        const float m1 = omni_adc_raw_to_volts(a1, m_vrefV);
        const float e0 = std::fabs(m0 - vSet0) * 1000.0f;
        const float e1 = std::fabs(m1 - vSet1) * 1000.0f;
        if (e0 > rep.maxDcErrCh0Mv) rep.maxDcErrCh0Mv = e0;
        if (e1 > rep.maxDcErrCh1Mv) rep.maxDcErrCh1Mv = e1;

        emitLog(SIGGEN_LOG_INFO,
                QStringLiteral("  DC Step %1/5: DAC0=%2V -> ADC0=%3V (err=%4 mV) | DAC1=%5V -> ADC1=%6V (err=%7 mV)")
                    .arg(i + 1)
                    .arg(static_cast<double>(vSet0), 0, 'f', 2)
                    .arg(static_cast<double>(m0), 0, 'f', 3)
                    .arg(static_cast<double>(e0), 0, 'f', 1)
                    .arg(static_cast<double>(vSet1), 0, 'f', 2)
                    .arg(static_cast<double>(m1), 0, 'f', 3)
                    .arg(static_cast<double>(e1), 0, 'f', 1));
    }

    /* Step 2: Simultaneous dual-channel TIM6 DDS AC test */
    ChannelGenConfig c0;
    c0.boardChannel = 0;
    c0.enabled      = true;
    c0.shape        = OMNI_DAC_WAVE_SINE;
    c0.freqHz       = 1000.0;
    c0.ampVpp       = 2.40;
    c0.offsetV      = 1.65;

    ChannelGenConfig c1;
    c1.boardChannel = 1;
    c1.enabled      = true;
    c1.shape        = OMNI_DAC_WAVE_SQUARE;
    c1.freqHz       = 2000.0;
    c1.ampVpp       = 2.20;
    c1.offsetV      = 1.65;
    c1.dutyPct      = 50.0;

    QString d0, d1;
    bool acStartOk = applyChannelInternal(c0, &d0) && applyChannelInternal(c1, &d1);
    emit channelApplied(0, acStartOk, d0);
    emit channelApplied(1, acStartOk, d1);

    bool acOk = false;
    if (acStartOk) {
        omni_sleep_ms(35U);
        const int savedMode = m_captureMode;
        const uint32_t savedRate = m_sampleRateHz;
        const int savedCnt = m_sampleCount;
        m_captureMode  = 0;
        m_sampleRateHz = 50000U;
        m_sampleCount  = 256;

        ScopeCaptureFrame frame;
        if (captureBurstInternal(frame, true)) {
            emit scopeFrameReady(frame);
            rep.acCh0Vpp    = frame.stats0.vppV;
            rep.acCh0FreqHz = frame.stats0.estFreqHz;
            rep.acCh1Vpp    = frame.stats1.vppV;
            rep.acCh1FreqHz = frame.stats1.estFreqHz;

            const bool ch0Good = (std::fabs(rep.acCh0Vpp - 2.40f) < 0.35f) &&
                                 (std::fabs(rep.acCh0FreqHz - 1000.0f) < 120.0f);
            const bool ch1Good = (std::fabs(rep.acCh1Vpp - 2.20f) < 0.35f) &&
                                 (std::fabs(rep.acCh1FreqHz - 2000.0f) < 220.0f);
            acOk = ch0Good && ch1Good;

            emitLog(acOk ? SIGGEN_LOG_OK : SIGGEN_LOG_WARN,
                    QStringLiteral("  AC Dual Burst @ %1 Hz/ch: ADC0=%2 Vpp @ %3 Hz (exp 2.40V / 1000Hz) | ADC1=%4 Vpp @ %5 Hz (exp 2.20V / 2000Hz)")
                        .arg(frame.actualRateHz)
                        .arg(static_cast<double>(rep.acCh0Vpp), 0, 'f', 3)
                        .arg(static_cast<double>(rep.acCh0FreqHz), 0, 'f', 1)
                        .arg(static_cast<double>(rep.acCh1Vpp), 0, 'f', 3)
                        .arg(static_cast<double>(rep.acCh1FreqHz), 0, 'f', 1));
        }

        m_captureMode  = savedMode;
        m_sampleRateHz = savedRate;
        m_sampleCount  = savedCnt;
    }

    const bool dcPass = dcOk && (rep.maxDcErrCh0Mv < 60.0f) && (rep.maxDcErrCh1Mv < 60.0f);
    rep.passed = dcPass && acOk;
    rep.summary = QStringLiteral("Loopback %1 | DC max err: CH0=%2 mV, CH1=%3 mV | AC: CH0=%4Vpp/%5Hz, CH1=%6Vpp/%7Hz")
                      .arg(rep.passed ? QStringLiteral("PASS") : QStringLiteral("FAIL"))
                      .arg(static_cast<double>(rep.maxDcErrCh0Mv), 0, 'f', 1)
                      .arg(static_cast<double>(rep.maxDcErrCh1Mv), 0, 'f', 1)
                      .arg(static_cast<double>(rep.acCh0Vpp), 0, 'f', 2)
                      .arg(static_cast<double>(rep.acCh0FreqHz), 0, 'f', 1)
                      .arg(static_cast<double>(rep.acCh1Vpp), 0, 'f', 2)
                      .arg(static_cast<double>(rep.acCh1FreqHz), 0, 'f', 1);

    emitLog(rep.passed ? SIGGEN_LOG_OK : SIGGEN_LOG_ERROR,
            QStringLiteral("=== %1 ===").arg(rep.summary));

    if (wasRunning && m_scopeTimer) {
        m_scopeTimer->start();
    }
    emit loopbackTestFinished(rep);
}
