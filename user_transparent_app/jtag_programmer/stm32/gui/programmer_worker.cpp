#include "programmer_worker.hpp"

#include <QFile>
#include <cstring>

ProgrammerWorker::ProgrammerWorker(QObject *parent)
    : QObject(parent)
{
    stm32_prog_init(&m_ctx,
                    &ProgrammerWorker::progressTrampoline,
                    &ProgrammerWorker::logTrampoline,
                    &ProgrammerWorker::abortTrampoline,
                    this);
}

ProgrammerWorker::~ProgrammerWorker()
{
    m_abortRequested.store(true);
    if (m_ctx.connected) {
        stm32_prog_disconnect(&m_ctx);
    }
}

void ProgrammerWorker::requestAbort()
{
    m_abortRequested.store(true);
}

void ProgrammerWorker::progressTrampoline(const stm32_progress_t *progress, void *userData)
{
    auto *self = static_cast<ProgrammerWorker *>(userData);
    if (self && progress) {
        emit self->progressUpdated(*progress);
    }
}

void ProgrammerWorker::logTrampoline(stm32_log_level_t level, const char *message, void *userData)
{
    auto *self = static_cast<ProgrammerWorker *>(userData);
    if (self && message) {
        emit self->logReceived(static_cast<int>(level), QString::fromUtf8(message));
    }
}

bool ProgrammerWorker::abortTrampoline(void *userData)
{
    auto *self = static_cast<ProgrammerWorker *>(userData);
    return (self && self->m_abortRequested.load());
}

void ProgrammerWorker::connectToBoard(const QString &uri, int backend)
{
    m_abortRequested.store(false);
    QByteArray u8 = uri.toUtf8();
    omni_status_t st = stm32_prog_connect(&m_ctx, u8.constData(),
                                          static_cast<stm32_backend_t>(backend));
    if (st == OMNI_OK && m_ctx.connected) {
        emit connectionChanged(true,
                               QString::fromUtf8(m_ctx.uri),
                               QString::fromUtf8(m_ctx.board_version),
                               QString::fromUtf8(m_ctx.transport_name),
                               QString::fromLatin1(stm32_backend_name(m_ctx.active_backend)));
    } else {
        emit connectionChanged(false, uri, QString(), QString(), QString());
    }
}

void ProgrammerWorker::disconnectBoard()
{
    m_abortRequested.store(true);
    if (m_ctx.connected) {
        stm32_prog_disconnect(&m_ctx);
    }
    emit connectionChanged(false, QString(), QString(), QString(), QString());
}

void ProgrammerWorker::probeTarget(const stm32_prog_options_t &opts)
{
    m_abortRequested.store(false);
    stm32_target_info_t info;
    std::memset(&info, 0, sizeof(info));

    omni_status_t st = stm32_prog_probe(&m_ctx, &opts, &info);
    if (st == OMNI_OK && info.attached) {
        emit probeFinished(true, info, QString());
    } else {
        emit probeFinished(false, info, QString::fromLatin1(omni_status_str(st)));
    }
}

void ProgrammerWorker::programFile(const QString &filePath, const stm32_prog_options_t &opts)
{
    m_abortRequested.store(false);
    stm32_op_result_t res;
    std::memset(&res, 0, sizeof(res));

    QByteArray p8 = filePath.toUtf8();
    omni_status_t st = stm32_prog_program_file(&m_ctx, p8.constData(), &opts, &res);

    /* If probe ran during programming, update UI target info too */
    if (m_ctx.last_target.attached) {
        emit probeFinished(true, m_ctx.last_target, QString());
    }
    emit operationFinished(QStringLiteral("PROGRAM"), (st == OMNI_OK), res);
}

void ProgrammerWorker::verifyFile(const QString &filePath, const stm32_prog_options_t &opts)
{
    m_abortRequested.store(false);
    stm32_op_result_t res;
    std::memset(&res, 0, sizeof(res));

    QByteArray p8 = filePath.toUtf8();
    omni_status_t st = stm32_prog_verify_file(&m_ctx, p8.constData(), &opts, &res);
    emit operationFinished(QStringLiteral("VERIFY"), (st == OMNI_OK), res);
}

void ProgrammerWorker::eraseTarget(quint32 addr, quint32 length, bool massErase,
                                   const stm32_prog_options_t &opts)
{
    m_abortRequested.store(false);
    stm32_op_result_t res;
    std::memset(&res, 0, sizeof(res));

    omni_status_t st = stm32_prog_erase(&m_ctx, addr, length, massErase, &opts, &res);
    emit operationFinished(massErase ? QStringLiteral("MASS ERASE") : QStringLiteral("ERASE"),
                           (st == OMNI_OK), res);
}

void ProgrammerWorker::readMemory(quint32 addr, quint32 length, const QString &savePath,
                                  const stm32_prog_options_t &opts)
{
    m_abortRequested.store(false);
    stm32_op_result_t res;
    std::memset(&res, 0, sizeof(res));

    if (length == 0) length = 256;
    QByteArray buf(static_cast<int>(length), '\0');
    omni_status_t st = stm32_prog_read_memory(
        &m_ctx, addr,
        reinterpret_cast<uint8_t *>(buf.data()),
        length, &opts, &res);

    bool ok = (st == OMNI_OK);
    if (ok && !savePath.isEmpty()) {
        QFile f(savePath);
        if (!f.open(QIODevice::WriteOnly)) {
            ok = false;
            emit logReceived(STM32_LOG_ERROR,
                             QStringLiteral("Failed to save flash dump to '%1': %2")
                                 .arg(savePath, f.errorString()));
        } else {
            f.write(buf);
            f.close();
            emit logReceived(STM32_LOG_OK,
                             QStringLiteral("Saved %1 bytes to '%2'").arg(buf.size()).arg(savePath));
        }
    }

    emit memReadFinished(ok, addr, ok ? buf : QByteArray(), savePath, res);
}

void ProgrammerWorker::resetTarget(bool haltAfter, const stm32_prog_options_t &opts)
{
    m_abortRequested.store(false);
    stm32_op_result_t res;
    std::memset(&res, 0, sizeof(res));

    omni_status_t st = stm32_prog_reset(&m_ctx, haltAfter, &opts, &res);
    emit operationFinished(QStringLiteral("RESET"), (st == OMNI_OK), res);
}
