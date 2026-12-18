#include "listener_worker.hpp"

#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonValue>
#include <QStringList>
#include <QTimer>

#include <cstring>

ListenerWorker::ListenerWorker(QObject *parent)
    : QObject(parent)
{
}

ListenerWorker::~ListenerWorker()
{
    stopListening();
}

void ListenerWorker::startListening(const QString &bindIp, quint16 port, bool reusePort)
{
    if (m_listening) {
        stopListening();
    }

    const QByteArray bindUtf8 = bindIp.trimmed().toUtf8();
    char errBuf[256] = {0};

    m_listener = omni_udp_listener_open(bindUtf8.isEmpty() ? "0.0.0.0" : bindUtf8.constData(),
                                        port, reusePort, errBuf, sizeof(errBuf));
    if (!m_listener) {
        const QString err = QString::fromUtf8(errBuf);
        emit logMessage(LISTENER_LOG_ERROR,
                        QStringLiteral("Failed to start UDP listener on %1:%2 — %3")
                            .arg(bindIp.isEmpty() ? QStringLiteral("0.0.0.0") : bindIp)
                            .arg(port)
                            .arg(err));
        emit listeningChanged(false, bindIp, port, err);
        return;
    }

    m_listening = true;
    m_bindIp    = QString::fromUtf8(omni_udp_listener_bind_ip(m_listener));
    m_port      = omni_udp_listener_port(m_listener);

    emit logMessage(LISTENER_LOG_OK,
                    QStringLiteral("Listening for UDP broadcasts on %1:%2%3")
                        .arg(m_bindIp)
                        .arg(m_port)
                        .arg(reusePort ? QStringLiteral(" (SO_REUSEPORT)") : QString()));
    emit listeningChanged(true, m_bindIp, m_port, QString());

    if (!m_pollArmed) {
        m_pollArmed = true;
        QTimer::singleShot(0, this, &ListenerWorker::pollSocket);
    }
}

void ListenerWorker::stopListening()
{
    const bool wasListening = m_listening;
    const QString prevBind  = m_bindIp;
    const quint16 prevPort  = m_port;

    m_listening = false;
    if (m_listener) {
        omni_udp_listener_close(m_listener);
        m_listener = nullptr;
    }

    if (wasListening) {
        emit logMessage(LISTENER_LOG_INFO,
                        QStringLiteral("Stopped UDP listener on %1:%2").arg(prevBind).arg(prevPort));
        emit listeningChanged(false, prevBind, prevPort, QString());
    }
}

void ListenerWorker::sendTestBroadcast(const QString &destIp, quint16 port,
                                       const QByteArray &payload, const QString &description)
{
    const QByteArray dstUtf8 = destIp.trimmed().toUtf8();
    char errBuf[256] = {0};

    omni_udp_status_t st = omni_udp_send_broadcast(
        dstUtf8.constData(),
        port,
        reinterpret_cast<const uint8_t *>(payload.constData()),
        static_cast<size_t>(payload.size()),
        errBuf, sizeof(errBuf));

    if (st == OMNI_UDP_OK) {
        emit logMessage(LISTENER_LOG_OK,
                        QStringLiteral("Sent test broadcast to %1:%2 (%3 bytes — %4)")
                            .arg(destIp)
                            .arg(port)
                            .arg(payload.size())
                            .arg(description));
    } else {
        emit logMessage(LISTENER_LOG_ERROR,
                        QStringLiteral("Test broadcast to %1:%2 failed: %3")
                            .arg(destIp)
                            .arg(port)
                            .arg(QString::fromUtf8(errBuf)));
    }
}

void ListenerWorker::pollSocket()
{
    m_pollArmed = false;
    if (!m_listening || !m_listener) {
        return;
    }

    omni_udp_packet_t pkt;
    std::memset(&pkt, 0, sizeof(pkt));

    /* Wait efficiently in kernel poll()/select() up to 40 ms so stopListening stays responsive */
    omni_udp_status_t st = omni_udp_listener_recv(m_listener, &pkt, 40U);
    int burst = 0;

    while (st == OMNI_UDP_OK && m_listening && m_listener) {
        BroadcastPacketEvent ev = buildEvent(pkt);
        emit packetReceived(ev);

        if (++burst >= 64) {
            break;
        }
        std::memset(&pkt, 0, sizeof(pkt));
        st = omni_udp_listener_recv(m_listener, &pkt, 0U);
    }

    if (st < 0 && m_listening) {
        emit logMessage(LISTENER_LOG_ERROR,
                        QStringLiteral("UDP receive error on %1:%2 (status=%3); stopping listener.")
                            .arg(m_bindIp)
                            .arg(m_port)
                            .arg(static_cast<int>(st)));
        stopListening();
        return;
    }

    if (m_listening && m_listener) {
        m_pollArmed = true;
        QTimer::singleShot(0, this, &ListenerWorker::pollSocket);
    }
}

QString ListenerWorker::formatZProtoFlags(quint16 flags)
{
    QStringList names;
    if (flags & OMNI_ICOMM_BROADCAST)  names << QStringLiteral("BROADCAST");
    if (flags & OMNI_ICOMM_UNICAST)    names << QStringLiteral("UNICAST");
    if (flags & OMNI_ICOMM_ZLAYER)     names << QStringLiteral("ZLAYER");
    if (flags & OMNI_ICOMM_RESPONSE)   names << QStringLiteral("RESPONSE");
    if (flags & OMNI_ICOMM_LITTLE_END) names << QStringLiteral("LITTLE_END");
    if (flags & OMNI_ICOMM_AUTOMATIC)  names << QStringLiteral("AUTOMATIC");
    if (flags & OMNI_ICOMM_WIRELESS)   names << QStringLiteral("WIRELESS");
    if (flags & OMNI_ICOMM_TCP)        names << QStringLiteral("TCP");
    if (names.isEmpty()) return QStringLiteral("NONE");
    return names.join(QStringLiteral(" | "));
}

BroadcastPacketEvent ListenerWorker::buildEvent(const omni_udp_packet_t &rawPkt) const
{
    BroadcastPacketEvent ev;
    ev.srcIp       = QString::fromLatin1(rawPkt.src_ip);
    ev.srcPort     = rawPkt.src_port;
    ev.dstPort     = rawPkt.dst_port;
    ev.receivedAt  = QDateTime::currentDateTime();
    ev.monotonicMs = static_cast<qint64>(rawPkt.rx_monotonic_ms);
    ev.rawBytes    = QByteArray(reinterpret_cast<const char *>(rawPkt.data),
                                static_cast<int>(rawPkt.len));

    omni_udp_decoded_t dec;
    omni_udp_decode_packet(rawPkt.data, rawPkt.len, &dec);

    ev.format     = static_cast<int>(dec.format);
    ev.formatName = QString::fromLatin1(omni_udp_format_name(dec.format));
    ev.label      = QString::fromUtf8(dec.label);
    ev.summary    = QString::fromUtf8(dec.summary);

    char hexBuf[8192];
    omni_udp_format_hexdump(rawPkt.data, rawPkt.len, hexBuf, sizeof(hexBuf), 512U);
    ev.hexDump = QString::fromLatin1(hexBuf);

    if (dec.format == OMNI_UDP_FMT_ZPROTO) {
        ev.isZProto       = true;
        ev.zPktType       = dec.zproto.pkt_type;
        ev.zMsgId         = dec.zproto.msg_id;
        ev.zCrcRx         = dec.zproto.crc_rx;
        ev.zCrcCalc       = dec.zproto.crc_calc;
        ev.zCrcOk         = dec.zproto.crc_ok;
        ev.zCmd           = dec.zproto.cmd;
        ev.zCmdName       = QString::fromLatin1(omni_udp_zproto_cmd_name(dec.zproto.cmd));
        ev.zIcommProp     = dec.zproto.icomm_prop;
        ev.zPayloadLen    = dec.zproto.payload_len;
        ev.zPayloadOffset = static_cast<int>(dec.zproto.payload_offset);

        auto hexN = [](quint32 v, int w) {
            return QString::number(v, 16).toUpper().rightJustified(w, QLatin1Char('0'));
        };

        QStringList lines;
        lines << QStringLiteral("Protocol    : OmniPy Z-Protocol (Header 0x55)");
        lines << QStringLiteral("Packet Type : %1 (0x%2)")
                     .arg(ev.zPktType == OMNI_Z_PKT_ACK ? QStringLiteral("ACK") : QStringLiteral("NORMAL"),
                          hexN(ev.zPktType, 2));
        lines << QStringLiteral("Message ID  : %1 (0x%2)")
                     .arg(ev.zMsgId)
                     .arg(hexN(ev.zMsgId, 4));
        lines << QStringLiteral("CRC-16      : rx=0x%1  calc=0x%2  [%3]")
                     .arg(hexN(ev.zCrcRx, 4),
                          hexN(ev.zCrcCalc, 4),
                          ev.zCrcOk ? QStringLiteral("OK") : QStringLiteral("MISMATCH"));
        if (ev.zPktType == OMNI_Z_PKT_NORMAL) {
            lines << QStringLiteral("Command     : %1 (opcode %2)").arg(ev.zCmdName).arg(ev.zCmd);
            lines << QStringLiteral("icomm_prop  : 0x%1 (%2)")
                         .arg(hexN(ev.zIcommProp, 4),
                              formatZProtoFlags(ev.zIcommProp));
            lines << QStringLiteral("Inner Len   : %1 bytes").arg(ev.zPayloadLen);

            if (ev.zPayloadLen > 0 && ev.zPayloadOffset + ev.zPayloadLen <= ev.rawBytes.size()) {
                QByteArray inner = ev.rawBytes.mid(ev.zPayloadOffset, ev.zPayloadLen);
                while (!inner.isEmpty() && inner.endsWith('\0')) inner.chop(1);

                QJsonParseError jerr;
                QJsonDocument jdoc = QJsonDocument::fromJson(inner, &jerr);
                if (jerr.error == QJsonParseError::NoError && !jdoc.isNull()) {
                    lines << QString();
                    lines << QStringLiteral("--- Inner JSON Payload ---");
                    lines << QString::fromUtf8(jdoc.toJson(QJsonDocument::Indented)).trimmed();
                } else {
                    omni_udp_decoded_t innerDec;
                    omni_udp_decode_packet(reinterpret_cast<const uint8_t *>(inner.constData()),
                                           static_cast<size_t>(inner.size()), &innerDec);
                    if (innerDec.format == OMNI_UDP_FMT_TEXT) {
                        lines << QString();
                        lines << QStringLiteral("--- Inner Text Payload ---");
                        lines << QString::fromUtf8(inner);
                    }
                }
            }
        }
        ev.prettyPayload = lines.join(QLatin1Char('\n'));
    } else if (dec.format == OMNI_UDP_FMT_JSON) {
        QByteArray trimmed = ev.rawBytes;
        while (!trimmed.isEmpty() && trimmed.endsWith('\0')) trimmed.chop(1);
        QJsonParseError jerr;
        QJsonDocument jdoc = QJsonDocument::fromJson(trimmed, &jerr);
        if (jerr.error == QJsonParseError::NoError && !jdoc.isNull()) {
            ev.prettyPayload = QString::fromUtf8(jdoc.toJson(QJsonDocument::Indented)).trimmed();
            /* Refine label using full JSON parser when object has well-known keys */
            if (jdoc.isObject()) {
                const QJsonObject obj = jdoc.object();
                static const char *const kPreferred[] = {
                    "name", "device", "board", "hostname", "host", "id", "model", "type", "mac", nullptr
                };
                for (int i = 0; kPreferred[i]; ++i) {
                    const QString key = QString::fromLatin1(kPreferred[i]);
                    if (obj.contains(key)) {
                        const QJsonValue v = obj.value(key);
                        QString valStr;
                        if (v.isString())      valStr = v.toString().trimmed();
                        else if (v.isDouble()) valStr = QString::number(v.toDouble());
                        if (!valStr.isEmpty()) {
                            ev.label = valStr.left(64);
                            break;
                        }
                    }
                }
            }
        } else {
            /* Looks like JSON braces but malformed syntax -> downgrade gracefully to TEXT */
            ev.format        = OMNI_UDP_FMT_TEXT;
            ev.formatName    = QStringLiteral("TEXT");
            ev.prettyPayload = QString::fromUtf8(trimmed);
        }
    } else if (dec.format == OMNI_UDP_FMT_TEXT) {
        QByteArray trimmed = ev.rawBytes;
        while (!trimmed.isEmpty() && trimmed.endsWith('\0')) trimmed.chop(1);
        ev.prettyPayload = QString::fromUtf8(trimmed);
    } else if (dec.format == OMNI_UDP_FMT_BINARY) {
        ev.prettyPayload = QStringLiteral("Binary UDP datagram (%1 bytes)\n\n%2")
                               .arg(ev.rawBytes.size())
                               .arg(ev.hexDump);
    } else {
        ev.prettyPayload = QStringLiteral("(Empty 0-byte UDP datagram)");
    }

    return ev;
}
