#ifndef STM32_PROGRAMMER_WORKER_HPP
#define STM32_PROGRAMMER_WORKER_HPP

#include <QByteArray>
#include <QMetaType>
#include <QObject>
#include <QString>
#include <atomic>

extern "C" {
#include "stm32_prog_engine.h"
}

Q_DECLARE_METATYPE(stm32_prog_options_t)
Q_DECLARE_METATYPE(stm32_target_info_t)
Q_DECLARE_METATYPE(stm32_progress_t)
Q_DECLARE_METATYPE(stm32_op_result_t)

class ProgrammerWorker : public QObject
{
    Q_OBJECT
public:
    explicit ProgrammerWorker(QObject *parent = nullptr);
    ~ProgrammerWorker() override;

    void requestAbort();

public slots:
    void connectToBoard(const QString &uri, int backend);
    void disconnectBoard();
    void probeTarget(const stm32_prog_options_t &opts);
    void programFile(const QString &filePath, const stm32_prog_options_t &opts);
    void verifyFile(const QString &filePath, const stm32_prog_options_t &opts);
    void eraseTarget(quint32 addr, quint32 length, bool massErase, const stm32_prog_options_t &opts);
    void readMemory(quint32 addr, quint32 length, const QString &savePath, const stm32_prog_options_t &opts);
    void resetTarget(bool haltAfter, const stm32_prog_options_t &opts);

signals:
    void connectionChanged(bool connected,
                           const QString &uri,
                           const QString &boardVer,
                           const QString &transport,
                           const QString &activeBackend);
    void probeFinished(bool ok, const stm32_target_info_t &info, const QString &err);
    void progressUpdated(const stm32_progress_t &progress);
    void operationFinished(const QString &opName, bool ok, const stm32_op_result_t &result);
    void memReadFinished(bool ok, quint32 addr, const QByteArray &data,
                         const QString &savePath, const stm32_op_result_t &result);
    void logReceived(int level, const QString &message);

private:
    static void progressTrampoline(const stm32_progress_t *progress, void *userData);
    static void logTrampoline(stm32_log_level_t level, const char *message, void *userData);
    static bool abortTrampoline(void *userData);

    stm32_prog_ctx_t  m_ctx{};
    std::atomic<bool> m_abortRequested{false};
};

#endif /* STM32_PROGRAMMER_WORKER_HPP */
