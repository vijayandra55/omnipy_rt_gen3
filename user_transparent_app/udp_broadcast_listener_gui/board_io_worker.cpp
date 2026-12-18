#include "board_io_worker.hpp"

#include <QMetaObject>
#include <QMutexLocker>
#include <QStringList>

static QString formatLedList(uint8_t mask)
{
    mask &= 0x3FU;
    if (mask == 0U) return QStringLiteral("none");
    if (mask == 0x3FU) return QStringLiteral("L2..L7 (all 6)");
    QStringList names;
    for (int i = 0; i < 6; ++i) {
        if (mask & (1U << i)) {
            names << QStringLiteral("L%1").arg(i + 2);
        }
    }
    return names.join(QStringLiteral(","));
}

BoardIoWorker::BoardIoWorker(QObject *parent)
    : QObject(parent)
{
}

BoardIoWorker::~BoardIoWorker()
{
    shutdownAndTurnOff();
}

void BoardIoWorker::queueSelection(const QString &ip,
                                   quint16 ctrlPort,
                                   bool useTcp,
                                   bool autoGlow,
                                   uint8_t glowLedMask,
                                   bool glowRelay,
                                   bool forceApply)
{
    const uint64_t gen = m_latestGen.fetch_add(1) + 1;
    bool needInvoke = false;

    {
        QMutexLocker lock(&m_mutex);
        m_pending.ip          = ip.trimmed();
        m_pending.ctrlPort    = (ctrlPort > 0) ? ctrlPort : static_cast<quint16>(OMNI_Z_DEFAULT_PORT);
        m_pending.useTcp      = useTcp;
        m_pending.autoGlow    = autoGlow;
        m_pending.glowLedMask = static_cast<uint8_t>(glowLedMask & 0x3FU);
        m_pending.glowRelay   = glowRelay;
        m_pending.forceApply  = forceApply;
        m_pending.generation  = gen;
        m_hasPending          = true;
        if (!m_processArmed) {
            m_processArmed = true;
            needInvoke = true;
        }
    }

    if (needInvoke) {
        QMetaObject::invokeMethod(this, "processPendingSelection", Qt::QueuedConnection);
    }
}

QString BoardIoWorker::buildUri(const QString &ip, quint16 port, bool useTcp) const
{
    return QStringLiteral("%1://%2:%3")
        .arg(useTcp ? QStringLiteral("ztcp") : QStringLiteral("zudp"),
             ip)
        .arg(port);
}

void BoardIoWorker::emitStatus(bool busy, const QString &badge, const QString &sdkCall, const QString &err)
{
    BoardIoStatus st;
    st.targetIp    = m_activeIp;
    st.ctrlPort    = m_activePort;
    st.useTcp      = m_activeUseTcp;
    st.reachable   = m_activeReachable;
    st.busy        = busy;
    st.ledMask     = m_activeLedMask;
    st.relayClosed = m_activeRelay;
    st.statusBadge = badge;
    st.lastSdkCall = sdkCall;
    st.errorMsg    = err;
    emit boardStatusUpdated(st);
}

omni_status_t BoardIoWorker::sendLedWithModeRetry(uint8_t ledIndex, uint8_t state, uint8_t *outState)
{
    if (!m_dev) return OMNI_ERR_NOT_CONNECTED;
    omni_status_t st = omni_led_set(m_dev, ledIndex, state, outState);
    if (st == OMNI_ERR_MODE_MISMATCH) {
        if (omni_set_board_mode(m_dev, OMNI_MODE_STANDARD) == OMNI_OK) {
            st = omni_led_set(m_dev, ledIndex, state, outState);
        }
    }
    return st;
}

omni_status_t BoardIoWorker::sendRelayWithModeRetry(bool closed)
{
    if (!m_dev) return OMNI_ERR_NOT_CONNECTED;
    omni_status_t st = omni_relay_k1_set(m_dev, closed ? OMNI_RELAY_CLOSED : OMNI_RELAY_OPEN);
    if (st == OMNI_ERR_MODE_MISMATCH) {
        if (omni_set_board_mode(m_dev, OMNI_MODE_STANDARD) == OMNI_OK) {
            st = omni_relay_k1_set(m_dev, closed ? OMNI_RELAY_CLOSED : OMNI_RELAY_OPEN);
        }
    }
    return st;
}

void BoardIoWorker::turnOffActiveBoard(bool fastShutdown)
{
    if (!m_dev || !m_activeHasOutputs) {
        return;
    }

    omni_set_timeout_ms(m_dev, fastShutdown ? 220U : 350U);
    omni_set_retries(m_dev, 1);

    const QString prevIp = m_activeIp;
    bool hadError = false;

    if (m_activeRelay) {
        if (omni_relay_k1_off(m_dev) != OMNI_OK) {
            hadError = true;
        }
        m_activeRelay = false;
    }

    if (!hadError && m_activeLedMask != 0U) {
        for (uint8_t i = 0; i < 6U; ++i) {
            if (m_activeLedMask & (1U << i)) {
                if (omni_led_set(m_dev, i, 0U, nullptr) != OMNI_OK) {
                    hadError = true;
                    break;
                }
            }
        }
    }

    m_activeLedMask    = 0;
    m_activeHasOutputs = false;

    if (!fastShutdown) {
        if (hadError) {
            emit logMessage(LISTENER_LOG_WARN,
                            QStringLiteral("Previous board %1 did not acknowledge LED/Relay OFF.").arg(prevIp));
        } else {
            emit logMessage(LISTENER_LOG_INFO,
                            QStringLiteral("Cleared LEDs & Relay K1 OFF on previous board %1.").arg(prevIp));
        }
    }
}

void BoardIoWorker::disconnectActive()
{
    if (m_dev) {
        omni_disconnect(m_dev);
        m_dev = nullptr;
    }
    m_activeReachable  = false;
    m_activeHasOutputs = false;
    m_activeLedMask    = 0;
    m_activeRelay      = false;
}

bool BoardIoWorker::ensureConnected(const QString &ip, quint16 port, bool useTcp, QString *errOut)
{
    if (m_dev && m_activeIp == ip && m_activePort == port && m_activeUseTcp == useTcp) {
        return true;
    }

    if (m_dev) {
        turnOffActiveBoard(false);
        disconnectActive();
    }

    m_activeIp     = ip;
    m_activePort   = port;
    m_activeUseTcp = useTcp;

    const QString uri = buildUri(ip, port, useTcp);
    const QByteArray uriUtf8 = uri.toUtf8();
    m_dev = omni_connect(uriUtf8.constData());
    if (!m_dev) {
        if (errOut) {
            *errOut = QStringLiteral("Could not open %1").arg(uri);
        }
        return false;
    }

    /* Fast LAN timeout so non-OmniPy broadcast senders fail cleanly without stalling */
    omni_set_timeout_ms(m_dev, 400U);
    omni_set_retries(m_dev, 2);
    return true;
}

void BoardIoWorker::processPendingSelection()
{
    for (;;) {
        PendingSelection req;
        {
            QMutexLocker lock(&m_mutex);
            if (!m_hasPending) {
                m_processArmed = false;
                return;
            }
            req = m_pending;
            m_hasPending = false;
        }

        const bool sameEndpoint = (m_activeIp == req.ip &&
                                   m_activePort == req.ctrlPort &&
                                   m_activeUseTcp == req.useTcp);

        /* Always turn OFF previous board when switching away or clearing selection */
        if (!sameEndpoint && m_dev) {
            turnOffActiveBoard(false);
            disconnectActive();
        }

        if (req.ip.isEmpty()) {
            m_activeIp.clear();
            m_activePort   = req.ctrlPort;
            m_activeUseTcp = req.useTcp;
            emitStatus(false, QStringLiteral("IDLE"), QString());
            continue;
        }

        if (!req.autoGlow && !req.forceApply) {
            m_activeIp     = req.ip;
            m_activePort   = req.ctrlPort;
            m_activeUseTcp = req.useTcp;
            if (!sameEndpoint) {
                m_activeReachable  = false;
                m_activeHasOutputs = false;
                m_activeLedMask    = 0;
                m_activeRelay      = false;
            }
            emitStatus(false,
                       m_activeHasOutputs ? QStringLiteral("ACTIVE") : QStringLiteral("IDLE"),
                       QString());
            continue;
        }

        /* Nothing configured to glow (both LEDs and Relay unchecked) */
        if (req.glowLedMask == 0U && !req.glowRelay) {
            if (sameEndpoint && m_dev && m_activeHasOutputs) {
                turnOffActiveBoard(false);
                emitStatus(false,
                           QStringLiteral("OFF"),
                           QStringLiteral("omni_relay_k1_off(dev); /* all LEDs OFF */"));
            } else {
                m_activeIp     = req.ip;
                m_activePort   = req.ctrlPort;
                m_activeUseTcp = req.useTcp;
                emitStatus(false, QStringLiteral("IDLE"), QString());
            }
            continue;
        }

        m_activeIp     = req.ip;
        m_activePort   = req.ctrlPort;
        m_activeUseTcp = req.useTcp;
        emitStatus(true, QStringLiteral("SYNCING..."), QString());

        QString connErr;
        if (!ensureConnected(req.ip, req.ctrlPort, req.useTcp, &connErr)) {
            emit logMessage(LISTENER_LOG_WARN,
                            QStringLiteral("Board identify skipped for %1: %2").arg(req.ip, connErr));
            emitStatus(false, QStringLiteral("NO REPLY"), QString(), connErr);
            continue;
        }

        const QString uri = buildUri(req.ip, req.ctrlPort, req.useTcp);
        omni_status_t firstErr = OMNI_OK;
        QString errDetail;
        bool abortedByNewerReq = false;

        uint8_t newLedMask = m_activeLedMask;
        bool    newRelay   = m_activeRelay;

        /* If Relay-only mode, command Relay K1 first so unreachable hosts fail fast on cmd #1 */
        if (req.glowLedMask == 0U && req.glowRelay) {
            omni_status_t st = sendRelayWithModeRetry(true);
            if (st != OMNI_OK) {
                firstErr  = st;
                errDetail = QString::fromLatin1(omni_status_str(st));
            } else {
                newRelay = true;
                m_activeRelay = true;
                m_activeHasOutputs = true;
                /* Clear any previously lit LEDs on this same board */
                if (newLedMask != 0U) {
                    for (uint8_t i = 0; i < 6U; ++i) {
                        if (m_latestGen.load() != req.generation) {
                            abortedByNewerReq = true;
                            break;
                        }
                        if (newLedMask & (1U << i)) {
                            uint8_t cur = 0;
                            if (sendLedWithModeRetry(i, 0U, &cur) == OMNI_OK) {
                                if (!cur) newLedMask &= static_cast<uint8_t>(~(1U << i));
                            }
                        }
                    }
                    m_activeLedMask = newLedMask;
                }
            }
        } else {
            /* Glow requested LEDs (write ON bits first so the selected LED lights up immediately) */
            uint8_t order[6];
            int count = 0;
            for (uint8_t i = 0; i < 6U; ++i) {
                if (req.glowLedMask & (1U << i)) order[count++] = i;
            }
            for (uint8_t i = 0; i < 6U; ++i) {
                if (!(req.glowLedMask & (1U << i))) order[count++] = i;
            }

            newLedMask = 0;
            for (int k = 0; k < count; ++k) {
                if (m_latestGen.load() != req.generation) {
                    abortedByNewerReq = true;
                    break;
                }
                const uint8_t idx = order[k];
                const uint8_t want = (req.glowLedMask & (1U << idx)) ? 1U : 0U;
                uint8_t cur = want;
                omni_status_t st = sendLedWithModeRetry(idx, want, &cur);
                if (st != OMNI_OK) {
                    firstErr  = st;
                    errDetail = QString::fromLatin1(omni_status_str(st));
                    break;
                }
                if (cur) {
                    newLedMask |= static_cast<uint8_t>(1U << idx);
                    m_activeLedMask = newLedMask;
                    m_activeHasOutputs = true;
                }
            }

            if (firstErr == OMNI_OK && !abortedByNewerReq) {
                omni_status_t st = sendRelayWithModeRetry(req.glowRelay);
                if (st != OMNI_OK) {
                    firstErr  = st;
                    errDetail = QString::fromLatin1(omni_status_str(st));
                } else {
                    newRelay = req.glowRelay;
                    m_activeRelay = newRelay;
                }
            }
        }

        if (abortedByNewerReq) {
            /* Loop immediately to handle the newer board selection */
            continue;
        }

        if (firstErr != OMNI_OK) {
            const QString lastErr = m_dev ? QString::fromUtf8(omni_last_error(m_dev)) : QString();
            disconnectActive();
            m_activeIp     = req.ip;
            m_activePort   = req.ctrlPort;
            m_activeUseTcp = req.useTcp;

            const QString msg = lastErr.isEmpty()
                                    ? errDetail
                                    : QStringLiteral("%1 (%2)").arg(errDetail, lastErr);
            emit logMessage(LISTENER_LOG_WARN,
                            QStringLiteral("Selected board %1 did not reply on %2 — %3")
                                .arg(req.ip, uri, msg));
            emitStatus(false, QStringLiteral("NO REPLY"), QString(), msg);
            continue;
        }

        m_activeReachable  = true;
        m_activeLedMask    = newLedMask;
        m_activeRelay      = newRelay;
        m_activeHasOutputs = (m_activeLedMask != 0U || m_activeRelay);

        QStringList calls;
        if (m_activeLedMask != 0U) {
            calls << QStringLiteral("omni_led_set(dev, mask=0x%1)")
                         .arg(QString::number(m_activeLedMask, 16).toUpper().rightJustified(2, QLatin1Char('0')));
        }
        calls << (m_activeRelay ? QStringLiteral("omni_relay_k1_on(dev)")
                                : QStringLiteral("omni_relay_k1_off(dev)"));
        const QString sdkCall = QStringLiteral("omni_connect(\"%1\"); %2;")
                                    .arg(uri, calls.join(QStringLiteral("; ")));

        emit logMessage(LISTENER_LOG_OK,
                        QStringLiteral("Glowing selected board %1 (%2): LEDs [%3], Relay K1 %4")
                            .arg(req.ip,
                                 uri,
                                 formatLedList(m_activeLedMask),
                                 m_activeRelay ? QStringLiteral("CLOSED (ON)") : QStringLiteral("OPEN (OFF)")));

        emitStatus(false,
                   m_activeHasOutputs ? QStringLiteral("ACTIVE") : QStringLiteral("OFF"),
                   sdkCall);
    }
}

void BoardIoWorker::toggleLed(const QString &ip, quint16 ctrlPort, bool useTcp, int ledIndex)
{
    const QString cleanIp = ip.trimmed();
    if (cleanIp.isEmpty() || ledIndex < 0 || ledIndex >= 6) return;

    const quint16 port = (ctrlPort > 0) ? ctrlPort : static_cast<quint16>(OMNI_Z_DEFAULT_PORT);
    const bool same = (m_dev && m_activeIp == cleanIp && m_activePort == port && m_activeUseTcp == useTcp);

    BoardIoStatus syncing;
    syncing.targetIp    = cleanIp;
    syncing.ctrlPort    = port;
    syncing.useTcp      = useTcp;
    syncing.reachable   = same ? m_activeReachable : false;
    syncing.busy        = true;
    syncing.ledMask     = same ? m_activeLedMask : 0;
    syncing.relayClosed = same ? m_activeRelay : false;
    syncing.statusBadge = QStringLiteral("SYNCING...");
    emit boardStatusUpdated(syncing);

    QString connErr;
    if (!ensureConnected(cleanIp, port, useTcp, &connErr)) {
        emit logMessage(LISTENER_LOG_WARN,
                        QStringLiteral("LED L%1 toggle failed for %2: %3").arg(ledIndex + 2).arg(cleanIp, connErr));
        emitStatus(false, QStringLiteral("NO REPLY"), QString(), connErr);
        return;
    }

    const uint8_t nextState = (same && (m_activeLedMask & (1U << ledIndex))) ? 0U : 1U;
    uint8_t cur = nextState;
    omni_status_t st = sendLedWithModeRetry(static_cast<uint8_t>(ledIndex), nextState, &cur);
    if (st != OMNI_OK) {
        const QString err = QString::fromLatin1(omni_status_str(st));
        disconnectActive();
        m_activeIp     = cleanIp;
        m_activePort   = port;
        m_activeUseTcp = useTcp;
        emit logMessage(LISTENER_LOG_WARN,
                        QStringLiteral("LED L%1 command failed on %2:%3 — %4")
                            .arg(ledIndex + 2).arg(cleanIp).arg(port).arg(err));
        emitStatus(false, QStringLiteral("NO REPLY"), QString(), err);
        return;
    }

    m_activeReachable = true;
    if (cur) m_activeLedMask |= static_cast<uint8_t>(1U << ledIndex);
    else     m_activeLedMask &= static_cast<uint8_t>(~(1U << ledIndex));
    m_activeHasOutputs = (m_activeLedMask != 0U || m_activeRelay);

    const QString call = QStringLiteral("omni_led_set(dev, %1U, %2U, &state); /* %3 L%4 %5 */")
                             .arg(ledIndex)
                             .arg(cur ? 1 : 0)
                             .arg(cleanIp)
                             .arg(ledIndex + 2)
                             .arg(cur ? QStringLiteral("ON") : QStringLiteral("OFF"));
    emit logMessage(LISTENER_LOG_OK,
                    QStringLiteral("Board %1 LED L%2 -> %3")
                        .arg(cleanIp).arg(ledIndex + 2).arg(cur ? QStringLiteral("ON") : QStringLiteral("OFF")));
    emitStatus(false, m_activeHasOutputs ? QStringLiteral("ACTIVE") : QStringLiteral("OFF"), call);
}

void BoardIoWorker::toggleRelay(const QString &ip, quint16 ctrlPort, bool useTcp)
{
    const QString cleanIp = ip.trimmed();
    if (cleanIp.isEmpty()) return;

    const quint16 port = (ctrlPort > 0) ? ctrlPort : static_cast<quint16>(OMNI_Z_DEFAULT_PORT);
    const bool same = (m_dev && m_activeIp == cleanIp && m_activePort == port && m_activeUseTcp == useTcp);

    BoardIoStatus syncing;
    syncing.targetIp    = cleanIp;
    syncing.ctrlPort    = port;
    syncing.useTcp      = useTcp;
    syncing.reachable   = same ? m_activeReachable : false;
    syncing.busy        = true;
    syncing.ledMask     = same ? m_activeLedMask : 0;
    syncing.relayClosed = same ? m_activeRelay : false;
    syncing.statusBadge = QStringLiteral("SYNCING...");
    emit boardStatusUpdated(syncing);

    QString connErr;
    if (!ensureConnected(cleanIp, port, useTcp, &connErr)) {
        emit logMessage(LISTENER_LOG_WARN,
                        QStringLiteral("Relay K1 toggle failed for %1: %2").arg(cleanIp, connErr));
        emitStatus(false, QStringLiteral("NO REPLY"), QString(), connErr);
        return;
    }

    const bool nextClosed = same ? !m_activeRelay : true;
    omni_status_t st = sendRelayWithModeRetry(nextClosed);
    if (st != OMNI_OK) {
        const QString err = QString::fromLatin1(omni_status_str(st));
        disconnectActive();
        m_activeIp     = cleanIp;
        m_activePort   = port;
        m_activeUseTcp = useTcp;
        emit logMessage(LISTENER_LOG_WARN,
                        QStringLiteral("Relay K1 command failed on %1:%2 — %3")
                            .arg(cleanIp).arg(port).arg(err));
        emitStatus(false, QStringLiteral("NO REPLY"), QString(), err);
        return;
    }

    m_activeReachable  = true;
    m_activeRelay      = nextClosed;
    m_activeHasOutputs = (m_activeLedMask != 0U || m_activeRelay);

    const QString call = nextClosed
                             ? QStringLiteral("omni_relay_k1_on(dev); /* %1 K1 CLOSED */").arg(cleanIp)
                             : QStringLiteral("omni_relay_k1_off(dev); /* %1 K1 OPEN */").arg(cleanIp);
    emit logMessage(LISTENER_LOG_OK,
                    QStringLiteral("Board %1 Relay K1 -> %2")
                        .arg(cleanIp, nextClosed ? QStringLiteral("CLOSED (ON)") : QStringLiteral("OPEN (OFF)")));
    emitStatus(false, m_activeHasOutputs ? QStringLiteral("ACTIVE") : QStringLiteral("OFF"), call);
}

void BoardIoWorker::setAllOff(const QString &ip, quint16 ctrlPort, bool useTcp)
{
    const QString cleanIp = ip.trimmed();
    if (cleanIp.isEmpty()) {
        if (m_dev) {
            turnOffActiveBoard(false);
            disconnectActive();
        }
        m_activeIp.clear();
        emitStatus(false, QStringLiteral("IDLE"), QString());
        return;
    }

    const quint16 port = (ctrlPort > 0) ? ctrlPort : static_cast<quint16>(OMNI_Z_DEFAULT_PORT);
    const bool same = (m_dev && m_activeIp == cleanIp && m_activePort == port && m_activeUseTcp == useTcp);

    BoardIoStatus syncing;
    syncing.targetIp    = cleanIp;
    syncing.ctrlPort    = port;
    syncing.useTcp      = useTcp;
    syncing.reachable   = same ? m_activeReachable : false;
    syncing.busy        = true;
    syncing.ledMask     = same ? m_activeLedMask : 0;
    syncing.relayClosed = same ? m_activeRelay : false;
    syncing.statusBadge = QStringLiteral("SYNCING...");
    emit boardStatusUpdated(syncing);

    QString connErr;
    if (!ensureConnected(cleanIp, port, useTcp, &connErr)) {
        emit logMessage(LISTENER_LOG_WARN,
                        QStringLiteral("All OFF failed for %1: %2").arg(cleanIp, connErr));
        emitStatus(false, QStringLiteral("NO REPLY"), QString(), connErr);
        return;
    }

    omni_status_t st = sendRelayWithModeRetry(false);
    if (st == OMNI_OK) {
        for (uint8_t i = 0; i < 6U; ++i) {
            st = sendLedWithModeRetry(i, 0U, nullptr);
            if (st != OMNI_OK) break;
        }
    }

    if (st != OMNI_OK) {
        const QString err = QString::fromLatin1(omni_status_str(st));
        disconnectActive();
        m_activeIp     = cleanIp;
        m_activePort   = port;
        m_activeUseTcp = useTcp;
        emit logMessage(LISTENER_LOG_WARN,
                        QStringLiteral("All OFF command failed on %1:%2 — %3").arg(cleanIp).arg(port).arg(err));
        emitStatus(false, QStringLiteral("NO REPLY"), QString(), err);
        return;
    }

    m_activeReachable  = true;
    m_activeLedMask    = 0;
    m_activeRelay      = false;
    m_activeHasOutputs = false;

    const QString call = QStringLiteral("omni_relay_k1_off(dev); for (i=0..5) omni_led_set(dev, i, 0, NULL);");
    emit logMessage(LISTENER_LOG_INFO,
                    QStringLiteral("Turned all LEDs (L2..L7) & Relay K1 OFF on %1.").arg(cleanIp));
    emitStatus(false, QStringLiteral("OFF"), call);
}

void BoardIoWorker::shutdownAndTurnOff()
{
    m_latestGen.fetch_add(1);
    {
        QMutexLocker lock(&m_mutex);
        m_hasPending = false;
    }
    if (m_dev) {
        turnOffActiveBoard(true);
        disconnectActive();
    }
    m_activeIp.clear();
}
