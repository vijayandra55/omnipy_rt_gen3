#ifndef LISTENER_WORKER_HPP
#define LISTENER_WORKER_HPP

#include "omni_udp_listener_sdk.h"

#include <QByteArray>
#include <QDateTime>
#include <QMetaType>
#include <QObject>
#include <QString>

enum ListenerLogLevel {
    LISTENER_LOG_INFO  = 0,
    LISTENER_LOG_OK    = 1,
    LISTENER_LOG_WARN  = 2,
    LISTENER_LOG_ERROR = 3,
    LISTENER_LOG_RX    = 4
};

struct BroadcastPacketEvent {
    QString    srcIp;
    quint16    srcPort        = 0;
    quint16    dstPort        = 0;
    QDateTime  receivedAt;
    qint64     monotonicMs    = 0;

    int        format         = OMNI_UDP_FMT_UNKNOWN;
    QString    formatName;
    QString    label;
    QString    summary;
    QByteArray rawBytes;

    bool       isZProto       = false;
    quint8     zPktType       = 0;
    quint16    zMsgId         = 0;
    quint16    zCrcRx         = 0;
    quint16    zCrcCalc       = 0;
    bool       zCrcOk         = false;
    quint16    zCmd           = 0;
    QString    zCmdName;
    quint16    zIcommProp     = 0;
    quint16    zPayloadLen    = 0;
    int        zPayloadOffset = 0;

    QString    prettyPayload;
    QString    hexDump;
};

Q_DECLARE_METATYPE(BroadcastPacketEvent)

class ListenerWorker : public QObject
{
    Q_OBJECT

public:
    explicit ListenerWorker(QObject *parent = nullptr);
    ~ListenerWorker() override;

public slots:
    void startListening(const QString &bindIp, quint16 port, bool reusePort);
    void stopListening();
    void sendTestBroadcast(const QString &destIp, quint16 port,
                           const QByteArray &payload, const QString &description);

signals:
    void listeningChanged(bool listening, const QString &bindIp, quint16 port, const QString &errorMsg);
    void packetReceived(const BroadcastPacketEvent &pkt);
    void logMessage(int level, const QString &message);

private slots:
    void pollSocket();

private:
    BroadcastPacketEvent buildEvent(const omni_udp_packet_t &rawPkt) const;
    static QString formatZProtoFlags(quint16 flags);

    omni_udp_listener_t *m_listener  = nullptr;
    bool                 m_listening = false;
    bool                 m_pollArmed = false;
    QString              m_bindIp;
    quint16              m_port      = OMNI_UDP_DEFAULT_BROADCAST_PORT;
};

#endif /* LISTENER_WORKER_HPP */
