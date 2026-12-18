#ifndef BOARD_IO_WORKER_HPP
#define BOARD_IO_WORKER_HPP

#include "listener_worker.hpp"

#include <QMetaType>
#include <QMutex>
#include <QObject>
#include <QString>
#include <atomic>
#include <cstdint>

extern "C" {
#include "omni_udp_listener_sdk.h"
}

struct BoardIoStatus {
    QString targetIp;
    quint16 ctrlPort    = OMNI_Z_DEFAULT_PORT;
    bool    useTcp      = false;
    bool    reachable   = false;
    bool    busy        = false;
    uint8_t ledMask     = 0;     /* bits 0..5 = L2..L7 (PD15..PD10) */
    bool    relayClosed = false; /* Relay K1 (PD7 / J6) energized (COM <-> NO) */
    QString statusBadge;         /* "IDLE", "SYNCING...", "ACTIVE", "OFF", "NO REPLY" */
    QString lastSdkCall;
    QString errorMsg;
};

Q_DECLARE_METATYPE(BoardIoStatus)

class BoardIoWorker : public QObject
{
    Q_OBJECT

public:
    explicit BoardIoWorker(QObject *parent = nullptr);
    ~BoardIoWorker() override;

    /*
     * Thread-safe coalescing request called from GUI thread whenever the selected
     * board or auto-glow settings change. Rapid selection changes skip stale boards.
     */
    void queueSelection(const QString &ip,
                        quint16 ctrlPort,
                        bool useTcp,
                        bool autoGlow,
                        uint8_t glowLedMask,
                        bool glowRelay,
                        bool forceApply = false);

public slots:
    void toggleLed(const QString &ip, quint16 ctrlPort, bool useTcp, int ledIndex);
    void toggleRelay(const QString &ip, quint16 ctrlPort, bool useTcp);
    void setAllOff(const QString &ip, quint16 ctrlPort, bool useTcp);
    void shutdownAndTurnOff();

signals:
    void boardStatusUpdated(const BoardIoStatus &status);
    void logMessage(int level, const QString &message);

private slots:
    void processPendingSelection();

private:
    struct PendingSelection {
        QString  ip;
        quint16  ctrlPort    = OMNI_Z_DEFAULT_PORT;
        bool     useTcp      = false;
        bool     autoGlow    = true;
        uint8_t  glowLedMask = 0x3FU;
        bool     glowRelay   = true;
        bool     forceApply  = false;
        uint64_t generation  = 0;
    };

    QString buildUri(const QString &ip, quint16 port, bool useTcp) const;
    bool    ensureConnected(const QString &ip, quint16 port, bool useTcp, QString *errOut);
    void    turnOffActiveBoard(bool fastShutdown);
    void    disconnectActive();
    omni_status_t sendLedWithModeRetry(uint8_t ledIndex, uint8_t state, uint8_t *outState);
    omni_status_t sendRelayWithModeRetry(bool closed);
    void    emitStatus(bool busy, const QString &badge, const QString &sdkCall, const QString &err = QString());

    QMutex                 m_mutex;
    PendingSelection       m_pending;
    bool                   m_hasPending     = false;
    bool                   m_processArmed   = false;
    std::atomic<uint64_t>  m_latestGen{0};

    omni_device_t         *m_dev            = nullptr;
    QString                m_activeIp;
    quint16                m_activePort     = OMNI_Z_DEFAULT_PORT;
    bool                   m_activeUseTcp   = false;
    bool                   m_activeReachable = false;
    bool                   m_activeHasOutputs = false;
    uint8_t                m_activeLedMask  = 0;
    bool                   m_activeRelay    = false;
};

#endif /* BOARD_IO_WORKER_HPP */
