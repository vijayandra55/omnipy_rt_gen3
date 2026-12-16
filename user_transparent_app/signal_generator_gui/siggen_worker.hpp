#ifndef SIGGEN_WORKER_HPP
#define SIGGEN_WORKER_HPP

#include <QObject>
#include <QString>
#include <QTimer>
#include <QVector>
#include <cstdint>

extern "C" {
#include "omni_siggen_sdk.h"
}

enum SigGenLogLevel {
    SIGGEN_LOG_DEBUG = 0,
    SIGGEN_LOG_INFO  = 1,
    SIGGEN_LOG_OK    = 2,
    SIGGEN_LOG_WARN  = 3,
    SIGGEN_LOG_ERROR = 4
};

struct ChannelGenConfig {
    int               boardChannel = 0;      /* 0 = J5 DAC0 (PA5), 1 = J5 DAC1 (PA4) */
    bool              enabled      = false;
    int               shape        = OMNI_DAC_WAVE_SINE;
    double            freqHz       = 250.0;
    double            ampVpp       = 2.40;
    double            offsetV      = 1.65;
    double            dutyPct      = 50.0;
    double            phaseDeg     = 0.0;
    uint32_t          durationMs   = 0;      /* 0 = continuous */
    QVector<uint16_t> customLut;             /* 2..256 12-bit samples for CUSTOM */
};

struct ChannelStats {
    bool     valid       = false;
    float    minV        = 0.0f;
    float    maxV        = 0.0f;
    float    meanV       = 0.0f;
    float    vppV        = 0.0f;
    float    vrmsAcV     = 0.0f;
    float    estFreqHz   = 0.0f;
    float    peakFftHz   = 0.0f;
    float    dutyEstPct  = 50.0f;
    uint16_t latestRaw   = 0;
};

struct ScopeCaptureFrame {
    int               captureMode  = 0;      /* 0 = Dual ADC0+ADC1, 1 = ADC0 only, 2 = ADC1 only */
    QVector<float>    adc0Volts;
    QVector<float>    adc1Volts;
    QVector<uint16_t> adc0Raw;
    QVector<uint16_t> adc1Raw;
    uint32_t          actualRateHz = 0;
    uint32_t          durationUs   = 0;
    uint32_t          ddsRateHz    = 50000;
    bool              dac0Running  = false;
    bool              dac1Running  = false;
    float             chipTempC    = 0.0f;
    float             captureFps   = 0.0f;
    uint64_t          seq          = 0;
    ChannelStats      stats0;
    ChannelStats      stats1;
};

struct LoopbackTestReport {
    bool    passed         = false;
    float   maxDcErrCh0Mv  = 0.0f;
    float   maxDcErrCh1Mv  = 0.0f;
    float   acCh0Vpp       = 0.0f;
    float   acCh0FreqHz    = 0.0f;
    float   acCh1Vpp       = 0.0f;
    float   acCh1FreqHz    = 0.0f;
    QString summary;
};

Q_DECLARE_METATYPE(ChannelGenConfig)
Q_DECLARE_METATYPE(ChannelStats)
Q_DECLARE_METATYPE(ScopeCaptureFrame)
Q_DECLARE_METATYPE(LoopbackTestReport)

/* Shared LUT preset & signal statistics helpers */
QVector<uint16_t> generateLutPreset(const QString &presetKey, int points = 256);
QString           waveShapeName(int shape);
ChannelStats      computeChannelStats(const QVector<float> &volts,
                                      const QVector<uint16_t> &raw,
                                      uint32_t sampleRateHz);

/* Compute single-sided magnitude spectrum (in linear Volts peak & dBV) via Radix-2 FFT */
void computeSpectrumFFT(const QVector<float> &volts,
                        uint32_t sampleRateHz,
                        QVector<float> &outFreqsHz,
                        QVector<float> &outMagDb,
                        float &outPeakFreqHz);

class SigGenWorker : public QObject
{
    Q_OBJECT

public:
    explicit SigGenWorker(QObject *parent = nullptr);
    ~SigGenWorker() override;

public slots:
    void connectBoard(const QString &uri);
    void disconnectBoard();

    void setJ5SilkscreenMapping(bool useJ5Silkscreen);
    void setVrefVolts(float vrefV);

    void applyChannel(const ChannelGenConfig &cfg);
    void applyDualChannels(const ChannelGenConfig &ch0, const ChannelGenConfig &ch1);
    void stopChannel(int boardChannel);
    void stopAllOutputs();

    void setScopeRunning(bool running);
    void setScopeSettings(int captureMode, uint32_t sampleRateHz, int sampleCount, int refreshMs);
    void captureSingle();
    void runLoopbackTest();

signals:
    void connectionChanged(bool connected, const QString &boardInfo, const QString &uri);
    void channelApplied(int boardChannel, bool active, const QString &detail);
    void scopeFrameReady(const ScopeCaptureFrame &frame);
    void loopbackTestFinished(const LoopbackTestReport &report);
    void logMessage(int level, const QString &message);

private slots:
    void onScopeTick();

private:
    uint8_t dacWireChannel(int boardChannel) const;
    bool    applyChannelInternal(const ChannelGenConfig &cfg, QString *outDetail);
    bool    captureBurstInternal(ScopeCaptureFrame &outFrame, bool queryTempAndDds);
    void    emitLog(int level, const QString &msg);

    omni_device_t *m_dev = nullptr;
    QString        m_uri;
    bool           m_j5Silkscreen = true;   /* J5: DAC0=PA5(ch2)<->ADC0=PC0(ch1), DAC1=PA4(ch1)<->ADC1=PC1(ch2) */
    float          m_vrefV        = 3.30f;

    QTimer        *m_scopeTimer   = nullptr;
    bool           m_scopeRunning = true;
    int            m_captureMode  = 0;      /* 0=Dual, 1=ADC0, 2=ADC1 */
    uint32_t       m_sampleRateHz = 10000;
    int            m_sampleCount  = 256;
    int            m_refreshMs    = 140;

    uint64_t       m_frameSeq     = 0;
    uint64_t       m_lastFrameMs  = 0;
    uint64_t       m_lastAuxMs    = 0;
    float          m_smoothFps    = 0.0f;
    float          m_lastChipTemp = 0.0f;
    uint32_t       m_lastDdsRate  = 50000;
    bool           m_dac0Running  = false;
    bool           m_dac1Running  = false;
    int            m_consecErrors = 0;
};

#endif /* SIGGEN_WORKER_HPP */
