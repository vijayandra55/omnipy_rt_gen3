#ifndef DANCE_WORKER_HPP
#define DANCE_WORKER_HPP

#include <QObject>
#include <QString>
#include <QTimer>
#include <cstdint>

extern "C" {
#include "omni_board_demo_sdk.h"
}

enum DemoLogLevel {
    DEMO_LOG_INFO  = 0,
    DEMO_LOG_OK    = 1,
    DEMO_LOG_WARN  = 2,
    DEMO_LOG_ERROR = 3
};

enum DancePattern {
    DANCE_GRAND_SYMPHONY = 0, /* Multi-phase: Knight Rider -> Center Wave -> Strobe -> Finale */
    DANCE_KNIGHT_RIDER   = 1, /* Bouncing L2 <-> L7 scanner with edge chirps + relay beat */
    DANCE_BINARY_COUNTER = 2, /* 6-bit binary counter 0..63 with relay every 8 & beep every 16 */
    DANCE_CENTER_WAVE    = 3, /* Expanding/contracting bloom from L4+L5 outward */
    DANCE_PARTY_STROBE   = 4, /* Alternating odd/even strobe + rhythmic relay + buzzer */
    DANCE_SOS_BEACON     = 5  /* Synchronized Morse ... --- ... on LEDs + Buzzer + Relay */
};

struct BoardIoState {
    uint8_t  ledMask      = 0;     /* bits 0..5 = L2..L7 */
    bool     relayClosed  = false; /* K1 energized (COM <-> NO) */
    bool     buzzerActive = false; /* Visual pulse indicator */
    uint32_t relayClicks  = 0;
    uint32_t buzzerBeeps  = 0;
    uint32_t stepIndex    = 0;
    QString  phaseLabel;
    QString  lastSdkCall;
};

Q_DECLARE_METATYPE(BoardIoState)

class DanceWorker : public QObject
{
    Q_OBJECT

public:
    explicit DanceWorker(QObject *parent = nullptr);
    ~DanceWorker() override;

public slots:
    void connectBoard(const QString &uri);
    void disconnectBoard();

    /* Manual I/O controls */
    void setLed(int ledIndex, bool on);
    void toggleLed(int ledIndex);
    void setLedMask(uint8_t mask);
    void setRelay(bool closed);
    void toggleRelay();
    void pulseRelay(uint32_t durationMs);
    void beepBuzzer(uint16_t durationMs);
    void setBuzzerHold(bool on);
    void playChime(const QString &chimeName);
    void allOutputsOff();

    /* Dance choreography controls */
    void startDance(int pattern, int tempoMs, bool enableRelay, bool enableBuzzer, int maxSteps = 0);
    void stopDance();
    void updateDanceOptions(int pattern, int tempoMs, bool enableRelay, bool enableBuzzer);

signals:
    void connectionChanged(bool connected, const QString &boardInfo, const QString &uri);
    void stateUpdated(const BoardIoState &state);
    void danceRunningChanged(bool running, const QString &patternName);
    void demoCompleted();
    void logMessage(int level, const QString &message);

private slots:
    void onDanceStep();

private:
    bool applyLedMaskDelta(uint8_t newMask, QString *outCall);
    bool applyRelayState(bool closed, QString *outCall);
    bool triggerBeep(uint16_t ms, QString *outCall);
    void syncStateFromHardware();
    void emitState();

    omni_device_t *m_dev          = nullptr;
    QString        m_uri;
    BoardIoState   m_state;

    QTimer        *m_danceTimer   = nullptr;
    bool           m_dancing      = false;
    int            m_pattern      = DANCE_GRAND_SYMPHONY;
    int            m_tempoMs      = 160;
    bool           m_useRelay     = true;
    bool           m_useBuzzer    = true;
    int            m_step         = 0;
    int            m_maxSteps     = 0; /* 0 = continuous */
};

#endif /* DANCE_WORKER_HPP */
