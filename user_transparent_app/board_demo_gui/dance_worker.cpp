#include "dance_worker.hpp"

#include <algorithm>

static QString patternTitle(int pattern)
{
    switch (pattern) {
    case DANCE_GRAND_SYMPHONY: return QStringLiteral("Grand Symphony Dance");
    case DANCE_KNIGHT_RIDER:   return QStringLiteral("Knight Rider Scanner");
    case DANCE_BINARY_COUNTER: return QStringLiteral("6-Bit Binary Counter");
    case DANCE_CENTER_WAVE:    return QStringLiteral("Center Bloom Wave");
    case DANCE_PARTY_STROBE:   return QStringLiteral("Party Strobe & Beat");
    case DANCE_SOS_BEACON:     return QStringLiteral("SOS Morse Beacon");
    default:                   return QStringLiteral("Board Dance");
    }
}

DanceWorker::DanceWorker(QObject *parent)
    : QObject(parent)
{
}

DanceWorker::~DanceWorker()
{
    disconnectBoard();
}

void DanceWorker::emitState()
{
    emit stateUpdated(m_state);
}

void DanceWorker::connectBoard(const QString &uri)
{
    if (m_dev) {
        disconnectBoard();
    }

    const QString clean = uri.trimmed();
    if (clean.isEmpty()) {
        emit logMessage(DEMO_LOG_ERROR, QStringLiteral("Connection URI is empty."));
        emit connectionChanged(false, QString(), QString());
        return;
    }

    emit logMessage(DEMO_LOG_INFO, QStringLiteral("Connecting to %1 ...").arg(clean));
    QByteArray u8 = clean.toUtf8();
    m_dev = omni_connect(u8.constData());
    if (!m_dev) {
        emit logMessage(DEMO_LOG_ERROR, QStringLiteral("Failed to open connection to %1").arg(clean));
        emit connectionChanged(false, QString(), clean);
        return;
    }

    omni_set_timeout_ms(m_dev, 1000U);
    omni_set_retries(m_dev, 2);

    char ver[128] = {0};
    omni_status_t st = omni_get_version(m_dev, ver, sizeof(ver));
    if (st != OMNI_OK) {
        emit logMessage(DEMO_LOG_ERROR,
                        QStringLiteral("Version probe failed (%1): %2")
                            .arg(QString::fromLatin1(omni_status_str(st)),
                                 QString::fromUtf8(omni_last_error(m_dev))));
        omni_disconnect(m_dev);
        m_dev = nullptr;
        emit connectionChanged(false, QString(), clean);
        return;
    }

    omni_board_mode_t mode = OMNI_MODE_STANDARD;
    if (omni_get_board_mode(m_dev, &mode) == OMNI_OK && mode != OMNI_MODE_STANDARD) {
        (void)omni_set_board_mode(m_dev, OMNI_MODE_STANDARD);
    }

    m_uri = clean;
    m_state = BoardIoState{};
    m_state.phaseLabel  = QStringLiteral("Connected — Ready to Dance");
    m_state.lastSdkCall = QStringLiteral("omni_connect(\"%1\"); omni_get_version(dev, ver, sizeof(ver));").arg(m_uri);

    syncStateFromHardware();

    const QString verStr = QString::fromUtf8(ver);
    emit logMessage(DEMO_LOG_OK, QStringLiteral("Connected to %1 | Firmware: %2").arg(m_uri, verStr));
    emit connectionChanged(true, verStr, m_uri);
    emitState();
}

void DanceWorker::disconnectBoard()
{
    stopDance();
    if (m_dev) {
        /* Leave board quiet/safe when disconnecting */
        (void)omni_buzzer_set(m_dev, 0U);
        (void)omni_relay_k1_off(m_dev);
        for (uint8_t i = 0; i < 6U; ++i) {
            (void)omni_led_set(m_dev, i, 0U, nullptr);
        }
        omni_disconnect(m_dev);
        m_dev = nullptr;
        m_state = BoardIoState{};
        m_state.phaseLabel = QStringLiteral("Disconnected");
        emitState();
        emit logMessage(DEMO_LOG_INFO, QStringLiteral("Disconnected from %1 (all outputs reset OFF).").arg(m_uri));
        emit connectionChanged(false, QString(), m_uri);
    }
}

void DanceWorker::syncStateFromHardware()
{
    if (!m_dev) return;
    uint8_t mask = 0;
    for (uint8_t i = 0; i < 6U; ++i) {
        uint8_t cur = 0;
        if (omni_led_set(m_dev, i, 3U /* query */, &cur) == OMNI_OK && cur) {
            mask |= static_cast<uint8_t>(1U << i);
        }
    }
    m_state.ledMask = mask;

    omni_relay_state_t rstate = OMNI_RELAY_OPEN;
    if (omni_relay_k1_get_state(m_dev, &rstate) == OMNI_OK) {
        m_state.relayClosed = (rstate == OMNI_RELAY_CLOSED);
    }
}

bool DanceWorker::applyLedMaskDelta(uint8_t newMask, QString *outCall)
{
    if (!m_dev) return false;
    newMask &= 0x3FU;
    uint8_t diff = static_cast<uint8_t>(m_state.ledMask ^ newMask);
    if (diff == 0U) return true;

    for (uint8_t i = 0; i < 6U; ++i) {
        if (diff & (1U << i)) {
            const uint8_t val = (newMask & (1U << i)) ? 1U : 0U;
            omni_status_t st = omni_led_set(m_dev, i, val, nullptr);
            if (st != OMNI_OK) {
                emit logMessage(DEMO_LOG_ERROR,
                                QStringLiteral("omni_led_set(%1, %2) failed: %3")
                                    .arg(i).arg(val).arg(QString::fromLatin1(omni_status_str(st))));
                return false;
            }
        }
    }
    m_state.ledMask = newMask;
    if (outCall) {
        *outCall = QStringLiteral("/* LED mask 0x%1 */ for (i=0..5) omni_led_set(dev, i, (0x%1>>i)&1, NULL);")
                       .arg(QString::number(newMask, 16).toUpper().rightJustified(2, QLatin1Char('0')));
    }
    return true;
}

bool DanceWorker::applyRelayState(bool closed, QString *outCall)
{
    if (!m_dev) return false;
    if (m_state.relayClosed == closed) return true;

    omni_status_t st = omni_relay_k1_set(m_dev, closed ? OMNI_RELAY_CLOSED : OMNI_RELAY_OPEN);
    if (st != OMNI_OK) {
        emit logMessage(DEMO_LOG_ERROR,
                        QStringLiteral("omni_relay_k1_set(%1) failed: %2")
                            .arg(closed ? 1 : 0).arg(QString::fromLatin1(omni_status_str(st))));
        return false;
    }
    m_state.relayClosed = closed;
    m_state.relayClicks++;
    if (outCall) {
        *outCall = closed
                       ? QStringLiteral("omni_relay_k1_on(dev);   /* K1 CLOSED: COM <-> NO */")
                       : QStringLiteral("omni_relay_k1_off(dev);  /* K1 OPEN:   COM <-> NC */");
    }
    return true;
}

bool DanceWorker::triggerBeep(uint16_t ms, QString *outCall)
{
    if (!m_dev) return false;
    omni_status_t st = omni_buzzer_beep(m_dev, ms);
    if (st != OMNI_OK) {
        emit logMessage(DEMO_LOG_ERROR,
                        QStringLiteral("omni_buzzer_beep(%1) failed: %2")
                            .arg(ms).arg(QString::fromLatin1(omni_status_str(st))));
        return false;
    }
    m_state.buzzerActive = true;
    m_state.buzzerBeeps++;
    if (outCall) {
        *outCall = QStringLiteral("omni_buzzer_beep(dev, %1U);").arg(ms);
    }
    return true;
}

/* ============================================================================
 * Manual I/O Slots
 * ============================================================================ */

void DanceWorker::setLed(int ledIndex, bool on)
{
    if (!m_dev || ledIndex < 0 || ledIndex >= 6) return;
    uint8_t cur = 0;
    omni_status_t st = omni_led_set(m_dev, static_cast<uint8_t>(ledIndex), on ? 1U : 0U, &cur);
    if (st == OMNI_OK) {
        if (cur) m_state.ledMask |= static_cast<uint8_t>(1U << ledIndex);
        else     m_state.ledMask &= static_cast<uint8_t>(~(1U << ledIndex));
        m_state.buzzerActive = false;
        m_state.lastSdkCall = QStringLiteral("omni_led_set(dev, %1U, %2U, &state);  /* L%3 %4 */")
                                  .arg(ledIndex).arg(on ? 1 : 0).arg(ledIndex + 2).arg(on ? QStringLiteral("ON") : QStringLiteral("OFF"));
        emitState();
    }
}

void DanceWorker::toggleLed(int ledIndex)
{
    if (!m_dev || ledIndex < 0 || ledIndex >= 6) return;
    const bool nextOn = ((m_state.ledMask & (1U << ledIndex)) == 0U);
    setLed(ledIndex, nextOn);
}

void DanceWorker::setLedMask(uint8_t mask)
{
    QString call;
    if (applyLedMaskDelta(mask, &call)) {
        m_state.buzzerActive = false;
        if (!call.isEmpty()) m_state.lastSdkCall = call;
        emitState();
    }
}

void DanceWorker::setRelay(bool closed)
{
    QString call;
    if (applyRelayState(closed, &call)) {
        m_state.buzzerActive = false;
        if (!call.isEmpty()) m_state.lastSdkCall = call;
        emit logMessage(DEMO_LOG_INFO, QStringLiteral("Relay K1 -> %1").arg(closed ? QStringLiteral("CLOSED (ON)") : QStringLiteral("OPEN (OFF)")));
        emitState();
    }
}

void DanceWorker::toggleRelay()
{
    setRelay(!m_state.relayClosed);
}

void DanceWorker::pulseRelay(uint32_t durationMs)
{
    if (!m_dev) return;
    QString call;
    if (applyRelayState(true, &call)) {
        m_state.lastSdkCall = QStringLiteral("omni_relay_k1_pulse_ms(dev, %1U);").arg(durationMs);
        emitState();
        omni_sleep_ms(durationMs);
        (void)applyRelayState(false, nullptr);
        emit logMessage(DEMO_LOG_OK, QStringLiteral("Pulsed Relay K1 for %1 ms.").arg(durationMs));
        emitState();
    }
}

void DanceWorker::beepBuzzer(uint16_t durationMs)
{
    QString call;
    if (triggerBeep(durationMs, &call)) {
        m_state.lastSdkCall = call;
        emit logMessage(DEMO_LOG_INFO, QStringLiteral("Buzzer chirp (%1 ms).").arg(durationMs));
        emitState();
        QTimer::singleShot(std::max<int>(120, durationMs + 40), this, [this]() {
            m_state.buzzerActive = false;
            emitState();
        });
    }
}

void DanceWorker::setBuzzerHold(bool on)
{
    if (!m_dev) return;
    if (omni_buzzer_set(m_dev, on ? 1U : 0U) == OMNI_OK) {
        m_state.buzzerActive = on;
        m_state.lastSdkCall  = QStringLiteral("omni_buzzer_set(dev, %1U);").arg(on ? 1 : 0);
        emit logMessage(DEMO_LOG_INFO, QStringLiteral("Buzzer continuous -> %1").arg(on ? QStringLiteral("ON") : QStringLiteral("OFF")));
        emitState();
    }
}

void DanceWorker::playChime(const QString &chimeName)
{
    if (!m_dev) return;
    const bool wasDancing = m_dancing;
    if (wasDancing && m_danceTimer) m_danceTimer->stop();

    struct BeepNote { uint16_t beepMs; uint32_t gapMs; uint8_t ledMask; bool relay; };
    QVector<BeepNote> seq;

    if (chimeName == QStringLiteral("doorbell")) {
        seq = { {90, 90, 0x07, true}, {180, 50, 0x38, false} };
    } else if (chimeName == QStringLiteral("fanfare")) {
        seq = { {60, 70, 0x01, false}, {60, 70, 0x07, true}, {60, 70, 0x1F, false}, {200, 60, 0x3F, true} };
    } else if (chimeName == QStringLiteral("alert")) {
        seq = { {70, 80, 0x2A, true}, {70, 80, 0x15, false}, {70, 80, 0x3F, true} };
    } else {
        /* startup */
        seq = { {50, 60, 0x0C, false}, {70, 60, 0x1E, true}, {110, 50, 0x3F, false} };
    }

    m_state.phaseLabel = QStringLiteral("Playing chime: %1").arg(chimeName);
    emit logMessage(DEMO_LOG_OK, QStringLiteral("Playing chime sequence '%1' (LEDs + Relay + Buzzer)...").arg(chimeName));
    for (const auto &n : seq) {
        (void)applyLedMaskDelta(n.ledMask, nullptr);
        if (m_useRelay) (void)applyRelayState(n.relay, nullptr);
        if (m_useBuzzer) (void)triggerBeep(n.beepMs, &m_state.lastSdkCall);
        emitState();
        omni_sleep_ms(n.beepMs + n.gapMs);
    }
    (void)applyRelayState(false, nullptr);
    (void)applyLedMaskDelta(0x00, nullptr);
    m_state.buzzerActive = false;
    m_state.phaseLabel   = QStringLiteral("Ready");
    emitState();

    if (wasDancing && m_danceTimer) m_danceTimer->start();
}

void DanceWorker::allOutputsOff()
{
    stopDance();
    if (!m_dev) return;
    (void)omni_buzzer_set(m_dev, 0U);
    (void)omni_relay_k1_off(m_dev);
    for (uint8_t i = 0; i < 6U; ++i) {
        (void)omni_led_set(m_dev, i, 0U, nullptr);
    }
    m_state.ledMask      = 0;
    m_state.relayClosed  = false;
    m_state.buzzerActive = false;
    m_state.phaseLabel   = QStringLiteral("All Outputs OFF");
    m_state.lastSdkCall  = QStringLiteral("omni_buzzer_set(dev, 0); omni_relay_k1_off(dev); /* all LEDs OFF */");
    emit logMessage(DEMO_LOG_WARN, QStringLiteral("All outputs turned OFF (L2..L7, Relay K1, Buzzer)."));
    emitState();
}

/* ============================================================================
 * Choreographed Board Dance Engine
 * ============================================================================ */

void DanceWorker::startDance(int pattern, int tempoMs, bool enableRelay, bool enableBuzzer, int maxSteps)
{
    if (!m_dev) return;
    m_pattern   = pattern;
    m_tempoMs   = std::clamp(tempoMs, 50, 800);
    m_useRelay  = enableRelay;
    m_useBuzzer = enableBuzzer;
    m_step      = 0;
    m_maxSteps  = maxSteps;
    m_dancing   = true;

    if (!m_danceTimer) {
        m_danceTimer = new QTimer(this);
        connect(m_danceTimer, &QTimer::timeout, this, &DanceWorker::onDanceStep);
    }
    m_danceTimer->setInterval(m_tempoMs);
    m_danceTimer->start();

    emit logMessage(DEMO_LOG_OK,
                    QStringLiteral("Started '%1' (tempo=%2 ms | Relay=%3 | Buzzer=%4)")
                        .arg(patternTitle(m_pattern))
                        .arg(m_tempoMs)
                        .arg(m_useRelay ? QStringLiteral("ON") : QStringLiteral("MUTED"))
                        .arg(m_useBuzzer ? QStringLiteral("ON") : QStringLiteral("MUTED")));
    emit danceRunningChanged(true, patternTitle(m_pattern));
    onDanceStep();
}

void DanceWorker::stopDance()
{
    if (m_danceTimer) {
        m_danceTimer->stop();
    }
    if (m_dancing) {
        m_dancing = false;
        m_state.buzzerActive = false;
        m_state.phaseLabel   = QStringLiteral("Dance Paused");
        emit danceRunningChanged(false, QString());
        emitState();
        emit logMessage(DEMO_LOG_INFO, QStringLiteral("Board dance stopped."));
    }
}

void DanceWorker::updateDanceOptions(int pattern, int tempoMs, bool enableRelay, bool enableBuzzer)
{
    m_pattern   = pattern;
    m_tempoMs   = std::clamp(tempoMs, 50, 800);
    m_useRelay  = enableRelay;
    m_useBuzzer = enableBuzzer;
    if (m_danceTimer && m_danceTimer->isActive()) {
        m_danceTimer->setInterval(m_tempoMs);
    }
    if (!m_useRelay && m_dev && m_state.relayClosed) {
        (void)applyRelayState(false, nullptr);
        emitState();
    }
}

void DanceWorker::onDanceStep()
{
    if (!m_dev || !m_dancing) return;

    uint8_t  targetMask  = 0;
    bool     targetRelay = m_state.relayClosed;
    uint16_t beepMs      = 0;
    QString  phase;

    const int s = m_step;

    switch (m_pattern) {
    case DANCE_KNIGHT_RIDER: {
        static const uint8_t kScan[10] = { 0x01, 0x03, 0x06, 0x0C, 0x18, 0x30, 0x20, 0x30, 0x18, 0x0C };
        const int idx = s % 10;
        targetMask  = kScan[idx];
        targetRelay = (idx >= 5);
        if (idx == 0 || idx == 6) beepMs = 45;
        phase = QStringLiteral("Knight Rider Scanner — step %1/10").arg(idx + 1);
        break;
    }

    case DANCE_BINARY_COUNTER: {
        const uint8_t val = static_cast<uint8_t>(s & 0x3F);
        targetMask  = val;
        targetRelay = ((val & 0x08U) != 0U);
        if ((val % 16U) == 0U) beepMs = 55;
        phase = QStringLiteral("Binary Counter: %1 (0b%2)")
                    .arg(val)
                    .arg(QString::number(val, 2).rightJustified(6, QLatin1Char('0')));
        break;
    }

    case DANCE_CENTER_WAVE: {
        static const uint8_t kWave[8] = { 0x0C, 0x1E, 0x3F, 0x33, 0x21, 0x33, 0x1E, 0x0C };
        const int idx = s % 8;
        targetMask  = kWave[idx];
        targetRelay = (idx == 2 || idx == 3 || idx == 6);
        if (idx == 2) beepMs = 60;
        else if (idx == 6) beepMs = 40;
        phase = QStringLiteral("Center Bloom Wave — step %1/8").arg(idx + 1);
        break;
    }

    case DANCE_PARTY_STROBE: {
        static const uint8_t kStrobe[8] = { 0x2A, 0x15, 0x2A, 0x15, 0x07, 0x38, 0x3F, 0x00 };
        const int idx = s % 8;
        targetMask  = kStrobe[idx];
        targetRelay = ((idx % 2) == 0);
        if (idx == 0 || idx == 4) beepMs = 45;
        else if (idx == 6) beepMs = 90;
        phase = QStringLiteral("Party Strobe & Relay Beat — step %1/8").arg(idx + 1);
        break;
    }

    case DANCE_SOS_BEACON: {
        /* 20-step Morse SOS: ... --- ... */
        static const uint8_t kSosLed[20] = {
            0x3F, 0x00, 0x3F, 0x00, 0x3F, 0x00,             /* S: . . . */
            0x3F, 0x3F, 0x00, 0x3F, 0x3F, 0x00, 0x3F, 0x3F, /* O: - - - */
            0x00, 0x3F, 0x00, 0x3F, 0x00, 0x3F              /* S: . . . */
        };
        static const uint16_t kSosBeep[20] = {
            50, 0, 50, 0, 50, 0,
            130, 0, 0, 130, 0, 0, 130, 0,
            0, 50, 0, 50, 0, 50
        };
        const int idx = s % 20;
        targetMask  = kSosLed[idx];
        targetRelay = (targetMask != 0U);
        beepMs      = kSosBeep[idx];
        phase = QStringLiteral("SOS Beacon (... --- ...) — beat %1/20").arg(idx + 1);
        break;
    }

    case DANCE_GRAND_SYMPHONY:
    default: {
        /* 32-step multi-stage showcase: Knight -> Wave -> Strobe -> Cascade Finale */
        const int idx = s % 32;
        if (idx < 10) {
            static const uint8_t kA[10] = { 0x01, 0x02, 0x04, 0x08, 0x10, 0x20, 0x10, 0x08, 0x04, 0x02 };
            targetMask  = kA[idx];
            targetRelay = (idx == 5 || idx == 6 || idx == 7);
            if (idx == 0 || idx == 5) beepMs = 45;
            phase = QStringLiteral("Grand Symphony [1/4]: Knight Sweep (%1/10)").arg(idx + 1);
        } else if (idx < 18) {
            static const uint8_t kB[8] = { 0x0C, 0x1E, 0x3F, 0x21, 0x12, 0x0C, 0x1E, 0x3F };
            const int j = idx - 10;
            targetMask  = kB[j];
            targetRelay = ((j % 4) < 2);
            if (j == 2 || j == 7) beepMs = 55;
            phase = QStringLiteral("Grand Symphony [2/4]: Center Bloom (%1/8)").arg(j + 1);
        } else if (idx < 26) {
            static const uint8_t kC[8] = { 0x2A, 0x15, 0x2A, 0x15, 0x07, 0x38, 0x07, 0x38 };
            const int j = idx - 18;
            targetMask  = kC[j];
            targetRelay = ((j % 2) == 0);
            if (j == 0 || j == 4) beepMs = 45;
            phase = QStringLiteral("Grand Symphony [3/4]: Strobe & Relay Groove (%1/8)").arg(j + 1);
        } else {
            static const uint8_t kD[6] = { 0x01, 0x03, 0x07, 0x0F, 0x1F, 0x3F };
            const int j = idx - 26;
            targetMask  = kD[j];
            targetRelay = (j >= 3);
            if (j == 5) beepMs = 110;
            else if (j == 2) beepMs = 45;
            phase = QStringLiteral("Grand Symphony [4/4]: Cascade Finale (%1/6)").arg(j + 1);
        }
        break;
    }
    }

    m_state.buzzerActive = false;
    m_state.phaseLabel   = phase;
    m_state.stepIndex    = static_cast<uint32_t>(m_step + 1);

    QString lastCall;
    (void)applyLedMaskDelta(targetMask, &lastCall);

    if (m_useRelay) {
        QString rCall;
        (void)applyRelayState(targetRelay, &rCall);
        if (!rCall.isEmpty()) lastCall = rCall;
    }

    if (m_useBuzzer && beepMs > 0U) {
        QString bCall;
        (void)triggerBeep(beepMs, &bCall);
        if (!bCall.isEmpty()) lastCall = bCall;
    }

    if (!lastCall.isEmpty()) {
        m_state.lastSdkCall = lastCall;
    }
    emitState();

    m_step++;
    if (m_maxSteps > 0 && m_step >= m_maxSteps) {
        stopDance();
        allOutputsOff();
        emit demoCompleted();
    }
}
