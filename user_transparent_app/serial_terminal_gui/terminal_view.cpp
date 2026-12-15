#include "terminal_view.hpp"

#include <QApplication>
#include <QClipboard>
#include <QDateTime>
#include <QFont>
#include <QKeyEvent>
#include <QScrollBar>
#include <QTextCharFormat>
#include <QTextCursor>

TerminalView::TerminalView(QWidget *parent)
    : QPlainTextEdit(parent)
{
    setReadOnly(true);
    setMaximumBlockCount(5000);
    setUndoRedoEnabled(false);
    setLineWrapMode(QPlainTextEdit::WidgetWidth);

    QFont mono(QStringLiteral("Monospace"));
    mono.setStyleHint(QFont::Monospace);
    mono.setPointSize(10);
    setFont(mono);

    setStyleSheet(QStringLiteral(
        "QPlainTextEdit {"
        "  background-color: #0d1117;"
        "  color: #e6edf3;"
        "  border: 1px solid #30363d;"
        "  border-radius: 4px;"
        "  selection-background-color: #264f78;"
        "}"));
}

void TerminalView::setDisplayMode(TerminalDisplayMode mode)
{
    m_displayMode = mode;
}

void TerminalView::setShowTimestamps(bool show)
{
    m_showTimestamps = show;
}

void TerminalView::setAutoScroll(bool autoScroll)
{
    m_autoScroll = autoScroll;
}

void TerminalView::setDirectTypingEnabled(bool enabled)
{
    m_directTyping = enabled;
    setCursorWidth(enabled ? 8 : 0);
}

void TerminalView::setDirectTypingEol(omni_term_eol_t eol)
{
    m_directEol = eol;
}

void TerminalView::clearTerminal()
{
    clear();
    m_atLineStart = true;
}

void TerminalView::appendColoredText(const QString &text, const QColor &color)
{
    if (text.isEmpty()) return;

    QTextCursor cursor = textCursor();
    cursor.movePosition(QTextCursor::End);
    QTextCharFormat fmt;
    fmt.setForeground(color);
    cursor.setCharFormat(fmt);
    cursor.insertText(text);

    m_atLineStart = text.endsWith(QLatin1Char('\n'));

    if (m_autoScroll) {
        setTextCursor(cursor);
        verticalScrollBar()->setValue(verticalScrollBar()->maximum());
    }
}

QString TerminalView::formatAsciiChunk(const QByteArray &data) const
{
    QString out;
    out.reserve(data.size() + 16);
    for (int i = 0; i < data.size(); ++i) {
        const auto ch = static_cast<unsigned char>(data[i]);
        if (ch == '\r') {
            if (i + 1 < data.size() && data[i + 1] == '\n') {
                continue; /* Collapse CRLF to single LF for QPlainTextEdit */
            }
            out.append(QLatin1Char('\n'));
        } else if (ch == '\n' || ch == '\t') {
            out.append(QLatin1Char(static_cast<char>(ch)));
        } else if (ch >= 0x20U && ch <= 0x7EU) {
            out.append(QLatin1Char(static_cast<char>(ch)));
        } else {
            out.append(QStringLiteral("\\x%1").arg(ch, 2, 16, QLatin1Char('0')).toUpper());
        }
    }
    return out;
}

QString TerminalView::formatHexLines(const QByteArray &data, bool withAscii) const
{
    QString out;
    const int n = data.size();
    if (!withAscii) {
        for (int i = 0; i < n; ++i) {
            if (i > 0) out.append(QLatin1Char(' '));
            out.append(QStringLiteral("%1").arg(static_cast<unsigned char>(data[i]), 2, 16, QLatin1Char('0')).toUpper());
        }
        out.append(QLatin1Char('\n'));
        return out;
    }

    for (int off = 0; off < n; off += 16) {
        out.append(QStringLiteral("  %1: ").arg(off, 4, 16, QLatin1Char('0')).toUpper());
        for (int i = 0; i < 16; ++i) {
            if (off + i < n) {
                out.append(QStringLiteral("%1 ").arg(static_cast<unsigned char>(data[off + i]), 2, 16, QLatin1Char('0')).toUpper());
            } else {
                out.append(QStringLiteral("   "));
            }
            if (i == 7) out.append(QLatin1Char(' '));
        }
        out.append(QStringLiteral(" |"));
        for (int i = 0; i < 16 && off + i < n; ++i) {
            const auto ch = static_cast<unsigned char>(data[off + i]);
            out.append((ch >= 0x20U && ch <= 0x7EU) ? QLatin1Char(static_cast<char>(ch)) : QLatin1Char('.'));
        }
        out.append(QStringLiteral("|\n"));
    }
    return out;
}

void TerminalView::appendData(const QByteArray &data, bool isTx)
{
    if (data.isEmpty()) return;

    const QColor col = isTx ? QColor(121, 192, 255) : QColor(126, 231, 135);
    const QString ts = QDateTime::currentDateTime().toString(QStringLiteral("HH:mm:ss.zzz"));
    const QString dir = isTx ? QStringLiteral("TX") : QStringLiteral("RX");

    if (m_displayMode == TerminalDisplayMode::Ascii) {
        QString chunk;
        if (m_showTimestamps && m_atLineStart) {
            chunk = QStringLiteral("[%1 %2] ").arg(ts, dir);
        }
        chunk += formatAsciiChunk(data);
        appendColoredText(chunk, col);
        return;
    }

    QString header;
    if (!m_atLineStart) header.append(QLatin1Char('\n'));
    if (m_showTimestamps) {
        header += QStringLiteral("[%1] ").arg(ts);
    }
    header += QStringLiteral("%1 (%2 B):").arg(dir).arg(data.size());
    if (m_displayMode == TerminalDisplayMode::Hex) {
        header += QLatin1Char(' ');
    } else {
        header += QLatin1Char('\n');
    }
    appendColoredText(header + formatHexLines(data, m_displayMode == TerminalDisplayMode::HexAscii), col);
}

void TerminalView::appendSystemMessage(const QString &msg, bool isError)
{
    const QString ts = QDateTime::currentDateTime().toString(QStringLiteral("HH:mm:ss.zzz"));
    QString line;
    if (!m_atLineStart) line.append(QLatin1Char('\n'));
    line += QStringLiteral("[%1 %2] %3\n").arg(ts, isError ? QStringLiteral("ERR") : QStringLiteral("SYS"), msg);
    appendColoredText(line, isError ? QColor(255, 123, 114) : QColor(210, 153, 34));
}

void TerminalView::keyPressEvent(QKeyEvent *event)
{
    if (!m_directTyping) {
        QPlainTextEdit::keyPressEvent(event);
        return;
    }

    const Qt::KeyboardModifiers mods = event->modifiers();
    const int key = event->key();

    /* Allow standard copy when text is selected */
    if ((mods & Qt::ControlModifier) && key == Qt::Key_C && textCursor().hasSelection()) {
        copy();
        return;
    }

    /* Paste clipboard directly over serial in live keystroke mode */
    if ((mods & Qt::ControlModifier) && key == Qt::Key_V) {
        const QString clip = QApplication::clipboard()->text();
        if (!clip.isEmpty()) {
            emit rawBytesTyped(clip.toUtf8());
        }
        return;
    }

    QByteArray out;
    if ((mods & Qt::ControlModifier) && key >= Qt::Key_A && key <= Qt::Key_Z) {
        out.append(static_cast<char>(key - Qt::Key_A + 1)); /* Ctrl+A=0x01 .. Ctrl+C=0x03 .. Ctrl+Z=0x1A */
    } else {
        switch (key) {
        case Qt::Key_Return:
        case Qt::Key_Enter:
            if (m_directEol == OMNI_TERM_EOL_CR)        out = "\r";
            else if (m_directEol == OMNI_TERM_EOL_LF)   out = "\n";
            else if (m_directEol == OMNI_TERM_EOL_CRLF) out = "\r\n";
            else                                        out = "\r";
            break;
        case Qt::Key_Backspace: out.append('\x08'); break;
        case Qt::Key_Delete:    out.append('\x7F'); break;
        case Qt::Key_Tab:       out.append('\t');   break;
        case Qt::Key_Escape:    out.append('\x1B'); break;
        case Qt::Key_Up:        out = "\x1B[A";     break;
        case Qt::Key_Down:      out = "\x1B[B";     break;
        case Qt::Key_Right:     out = "\x1B[C";     break;
        case Qt::Key_Left:      out = "\x1B[D";     break;
        case Qt::Key_Home:      out = "\x1B[H";     break;
        case Qt::Key_End:       out = "\x1B[F";     break;
        default:
            if (!event->text().isEmpty()) {
                out = event->text().toUtf8();
            }
            break;
        }
    }

    if (!out.isEmpty()) {
        emit rawBytesTyped(out);
        event->accept();
        return;
    }

    QPlainTextEdit::keyPressEvent(event);
}
