#ifndef OMNI_SERIAL_WORKER_HPP
#define OMNI_SERIAL_WORKER_HPP

#include "serial_port_driver.h"

#include <QByteArray>
#include <QMetaType>
#include <QMutex>
#include <QObject>
#include <QQueue>
#include <QString>
#include <QThread>

#include <atomic>
#include <cstdint>

Q_DECLARE_METATYPE(omni_term_port_cfg_t)

class SerialWorker : public QThread {
    Q_OBJECT
public:
    explicit SerialWorker(QObject *parent = nullptr);
    ~SerialWorker() override;

    void connectAndStart(const QString &uri, const omni_term_port_cfg_t &cfg);
    void stopAndDisconnect();

    void enqueueSend(const QByteArray &payload,
                     bool transactMode = false,
                     uint32_t transactTimeoutMs = 350U,
                     uint32_t postDelayMs = 0U);
    void requestApplyConfig(const omni_term_port_cfg_t &cfg);
    void requestFlush();
    void requestSendBreak();
    void requestLoopbackTest();
    void setRxPaused(bool paused);

signals:
    void connectedChanged(bool connected, const QString &boardVersion, const QString &portSummary);
    void configApplied(const omni_term_port_cfg_t &cfg, const QString &portSummary);
    void rxReceived(const QByteArray &data);
    void txSent(const QByteArray &data);
    void statusMessage(const QString &msg);
    void errorOccurred(const QString &err);
    void loopbackFinished(bool ok, const QString &detail);

protected:
    void run() override;

private:
    struct TxJob {
        QByteArray data;
        bool       transactMode = false;
        uint32_t   transactTimeoutMs = 350U;
        uint32_t   postDelayMs = 0U;
    };

    void runLocalSerialLoop(const QString &uri, omni_term_port_cfg_t activeCfg);
    void runOmniBoardLoop(const QString &uri, omni_term_port_cfg_t activeCfg);

    static QString formatPortSummary(const omni_term_port_cfg_t &cfg, const QString &uri = QString());

    QMutex                  m_mutex;
    QString                 m_uri;
    omni_term_port_cfg_t    m_cfg = {};
    omni_term_port_cfg_t    m_pendingCfg = {};
    QQueue<TxJob>           m_txQueue;

    std::atomic<bool>       m_stopRequested{false};
    std::atomic<bool>       m_configDirty{false};
    std::atomic<bool>       m_flushPending{false};
    std::atomic<bool>       m_breakPending{false};
    std::atomic<bool>       m_loopbackPending{false};
    std::atomic<bool>       m_rxPaused{false};
};

#endif /* OMNI_SERIAL_WORKER_HPP */
