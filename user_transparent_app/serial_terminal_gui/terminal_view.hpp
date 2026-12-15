#ifndef OMNI_TERMINAL_VIEW_HPP
#define OMNI_TERMINAL_VIEW_HPP

#include "serial_port_driver.h"

#include <QByteArray>
#include <QPlainTextEdit>
#include <QString>

enum class TerminalDisplayMode {
    Ascii    = 0,
    Hex      = 1,
    HexAscii = 2
};

class TerminalView : public QPlainTextEdit {
    Q_OBJECT
public:
    explicit TerminalView(QWidget *parent = nullptr);

    void setDisplayMode(TerminalDisplayMode mode);
    void setShowTimestamps(bool show);
    void setAutoScroll(bool autoScroll);
    void setDirectTypingEnabled(bool enabled);
    void setDirectTypingEol(omni_term_eol_t eol);

    void appendData(const QByteArray &data, bool isTx);
    void appendSystemMessage(const QString &msg, bool isError = false);
    void clearTerminal();

signals:
    void rawBytesTyped(const QByteArray &bytes);

protected:
    void keyPressEvent(QKeyEvent *event) override;

private:
    void appendColoredText(const QString &text, const QColor &color);
    QString formatHexLines(const QByteArray &data, bool withAscii) const;
    QString formatAsciiChunk(const QByteArray &data) const;

    TerminalDisplayMode m_displayMode = TerminalDisplayMode::Ascii;
    bool                m_showTimestamps = true;
    bool                m_autoScroll = true;
    bool                m_directTyping = false;
    omni_term_eol_t     m_directEol = OMNI_TERM_EOL_CRLF;
    bool                m_atLineStart = true;
};

#endif /* OMNI_TERMINAL_VIEW_HPP */
