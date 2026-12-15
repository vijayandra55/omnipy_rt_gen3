#ifndef OMNI_FLIR_THERMAL_WORKER_HPP
#define OMNI_FLIR_THERMAL_WORKER_HPP

#include "flir_spi_i2c_driver.h"
#include "thermal_utils.h"

#include <QMetaType>
#include <QMutex>
#include <QObject>
#include <QString>
#include <QThread>
#include <QVector>

#include <atomic>
#include <cstdint>

struct ThermalFramePacket {
    QVector<float>  tempsC;
    int             width        = OMNI_FLIR_WIDTH;
    int             height       = OMNI_FLIR_HEIGHT;
    thermal_stats_t stats        = {};
    uint32_t        frameSeq     = 0;
    uint32_t        actualSpiHz  = 0;
    uint32_t        vospiRows    = 0;
    uint32_t        vospiCrcErrs = 0;
    uint32_t        vospiDiscards = 0;
    float           fpaTempC     = 0.0f;
    float           auxTempC     = 0.0f;
    bool            cciOnline    = false;
    bool            usedSpi3Raw  = false;
    bool            radiometric  = false;
    double          fps          = 0.0;
    QString         sourceLabel;
};

Q_DECLARE_METATYPE(ThermalFramePacket)

class ThermalWorker : public QThread {
    Q_OBJECT
public:
    explicit ThermalWorker(QObject *parent = nullptr);
    ~ThermalWorker() override;

    void connectAndStart(const QString &uri,
                         flir_capture_mode_t mode,
                         uint32_t spiClockHz,
                         bool continuousStream);
    void stopAndDisconnect();

    void setCaptureMode(flir_capture_mode_t mode);
    void setStreaming(bool streaming);
    void requestSingleFrame();
    void requestFfc();
    void requestI2cScan();
    void requestSpiClock(uint32_t hz);

signals:
    void connectedChanged(bool connected, const QString &boardVersion, const QString &i2cSummary);
    void frameReady(const ThermalFramePacket &frame);
    void logMessage(const QString &msg);
    void errorOccurred(const QString &err);

protected:
    void run() override;

private:
    QString formatI2cSummary(const flir_drv_t &drv) const;

    QString                 m_uri;
    std::atomic<bool>       m_stopRequested{false};
    std::atomic<bool>       m_streaming{true};
    std::atomic<bool>       m_singleFramePending{false};
    std::atomic<bool>       m_ffcPending{false};
    std::atomic<bool>       m_scanPending{false};
    std::atomic<int>        m_mode{FLIR_CAPTURE_AUTO};
    std::atomic<uint32_t>   m_spiClockHz{5250000U};
    std::atomic<bool>       m_spiClockDirty{false};
    QMutex                  m_cfgMutex;
};

#endif /* OMNI_FLIR_THERMAL_WORKER_HPP */
