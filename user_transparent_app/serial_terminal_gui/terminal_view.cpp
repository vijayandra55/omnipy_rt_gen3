#include "terminal_view.hpp"

#include <QAction>
#include <QApplication>
#include <QClipboard>
#include <QContextMenuEvent>
#include <QDateTime>
#include <QFont>
#include <QKeyEvent>
#include <QMenu>
#include <QMouseEvent>
#include <QScrollBar>
#include <QTextBlock>
#include <QTextCharFormat>
#include <QTextCursor>
#include <QTextDocument>
#include <QWheelEvent>

TerminalView::TerminalView(QWidget *parent)
    : QPlainTextEdit(parent)
{
    setReadOnly(true);
    setMaximumBlockCount(10000);
    setUndoRedoEnabled(false);
    setLineWrapMode(QPlainTextEdit::WidgetWidth);
    setTextInteractionFlags(Qt::TextSelectableByMouse | Qt::TextSelectableByKeyboard);
    setCursorWidth(8);

#if defined(_WIN32) || defined(WIN32)
    QFont mono(QStringLiteral("Consolas"));
#elif defined(__linux__) || defined(LINUX) || defined(__unix__) || defined(__APPLE__)
    QFont mono(QStringLiteral("Monospace"));
#else
#error "Unsupported platform: define WIN32 or LINUX"
#endif
    mono.setStyleHint(QFont::Monospace);
    mono.setPointSize(m_baseFontPts);
    setFont(mono);

    applyThemePalette();
}

void TerminalView::setDisplayMode(TerminalDisplayMode mode)
{
    m_displayMode = mode;
    m_ansiState       = AnsiState::Normal;
    m_csiParams.clear();
    m_pendingCr       = false;
    m_pendingCrFromTx = false;
}

void TerminalView::setTheme(TerminalTheme theme)
{
    m_theme = theme;
    applyThemePalette();
}

void TerminalView::applyThemePalette()
{
    QString selBg = QStringLiteral("#264f78");
    QString border = QStringLiteral("#30363d");

    switch (m_theme) {
    case TerminalTheme::PhosphorGreen:
        m_bgColor  = QColor(QStringLiteral("#051108"));
        m_fgColor  = QColor(QStringLiteral("#33ff66"));
        m_rxColor  = QColor(QStringLiteral("#33ff66"));
        m_txColor  = QColor(QStringLiteral("#a8ffbe"));
        m_sysColor = QColor(QStringLiteral("#22aa44"));
        m_errColor = QColor(QStringLiteral("#ff6666"));
        selBg      = QStringLiteral("#134e26");
        border     = QStringLiteral("#1a4d28");
        break;
    case TerminalTheme::AmberCrt:
        m_bgColor  = QColor(QStringLiteral("#140d02"));
        m_fgColor  = QColor(QStringLiteral("#ffb000"));
        m_rxColor  = QColor(QStringLiteral("#ffb000"));
        m_txColor  = QColor(QStringLiteral("#ffe082"));
        m_sysColor = QColor(QStringLiteral("#cc8400"));
        m_errColor = QColor(QStringLiteral("#ff5252"));
        selBg      = QStringLiteral("#5c3a00");
        border     = QStringLiteral("#4d3100");
        break;
    case TerminalTheme::ClassicWhite:
        m_bgColor  = QColor(QStringLiteral("#ffffff"));
        m_fgColor  = QColor(QStringLiteral("#111111"));
        m_rxColor  = QColor(QStringLiteral("#111111"));
        m_txColor  = QColor(QStringLiteral("#0050b3"));
        m_sysColor = QColor(QStringLiteral("#7a5a00"));
        m_errColor = QColor(QStringLiteral("#c62828"));
        selBg      = QStringLiteral("#b3d4fc");
        border     = QStringLiteral("#999999");
        break;
    case TerminalTheme::MidnightBlue:
        m_bgColor  = QColor(QStringLiteral("#0b1628"));
        m_fgColor  = QColor(QStringLiteral("#e6edf3"));
        m_rxColor  = QColor(QStringLiteral("#7ee787"));
        m_txColor  = QColor(QStringLiteral("#79c0ff"));
        m_sysColor = QColor(QStringLiteral("#e3b341"));
        m_errColor = QColor(QStringLiteral("#ff7b72"));
        selBg      = QStringLiteral("#1f4e78");
        border     = QStringLiteral("#223a5e");
        break;
    case TerminalTheme::ClassicDark:
    default:
        m_bgColor  = QColor(QStringLiteral("#0c0f14"));
        m_fgColor  = QColor(QStringLiteral("#e6edf3"));
        m_rxColor  = QColor(QStringLiteral("#7ee787"));
        m_txColor  = QColor(QStringLiteral("#79c0ff"));
        m_sysColor = QColor(QStringLiteral("#d29922"));
        m_errColor = QColor(QStringLiteral("#ff7b72"));
        selBg      = QStringLiteral("#264f78");
        border     = QStringLiteral("#2d333b");
        break;
    }

    setStyleSheet(QStringLiteral(
        "QPlainTextEdit {"
        "  background-color: %1;"
        "  color: %2;"
        "  border: 1px solid %3;"
        "  selection-background-color: %4;"
        "}")
                      .arg(m_bgColor.name(), m_fgColor.name(), border, selBg));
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
    setCursorWidth((enabled && m_connectedVis) ? 8 : (enabled ? 2 : 0));
}

void TerminalView::setDirectTypingEol(omni_term_eol_t eol)
{
    m_directEol = eol;
}

void TerminalView::setConnectedVisual(bool connected)
{
    m_connectedVis = connected;
    setCursorWidth((m_directTyping && connected) ? 8 : (m_directTyping ? 2 : 0));
}

void TerminalView::setTerminalFont(const QFont &f)
{
    QFont mono = f;
    mono.setStyleHint(QFont::Monospace);
    if (mono.pointSize() > 0) {
        m_baseFontPts = mono.pointSize();
    }
    setFont(mono);
}

void TerminalView::zoomTerminal(int deltaPts)
{
    QFont f = font();
    int pt = f.pointSize();
    if (pt <= 0) pt = m_baseFontPts;
    pt = qBound(7, pt + deltaPts, 28);
    f.setPointSize(pt);
    setFont(f);
}

void TerminalView::resetZoom()
{
    QFont f = font();
    f.setPointSize(m_baseFontPts);
    setFont(f);
}

bool TerminalView::findInTerminal(const QString &needle, bool backward)
{
    if (needle.isEmpty()) return false;
    QTextDocument::FindFlags flags;
    if (backward) flags |= QTextDocument::FindBackward;
    bool ok = find(needle, flags);
    if (!ok) {
        QTextCursor c = textCursor();
        c.movePosition(backward ? QTextCursor::End : QTextCursor::Start);
        setTextCursor(c);
        ok = find(needle, flags);
    }
    return ok;
}

void TerminalView::clearTerminal()
{
    clear();
    m_atLineStart     = true;
    m_pendingCr       = false;
    m_pendingCrFromTx = false;
    m_ansiState       = AnsiState::Normal;
    m_csiParams.clear();
    m_curAnsiFg   = QColor();
    m_curAnsiBg   = QColor();
    m_curAnsiBold = false;
}

void TerminalView::appendColoredText(const QString &text, const QColor &fg, bool bold, const QColor &bg)
{
    if (text.isEmpty()) return;

    QTextCursor cursor = textCursor();
    cursor.movePosition(QTextCursor::End);
    QTextCharFormat fmt;
    fmt.setForeground(fg.isValid() ? fg : m_fgColor);
    fmt.setFontWeight(bold ? QFont::Bold : QFont::Normal);
    if (bg.isValid()) {
        fmt.setBackground(bg);
    }
    cursor.setCharFormat(fmt);
    cursor.insertText(text);

    m_atLineStart = text.endsWith(QLatin1Char('\n'));

    if (m_autoScroll) {
        setTextCursor(cursor);
        verticalScrollBar()->setValue(verticalScrollBar()->maximum());
    }
}

QColor TerminalView::ansiPaletteColor(int code, bool bright) const
{
    static const char *kNormal[8] = {
        "#1f2328", "#f85149", "#3fb950", "#d29922",
        "#58a6ff", "#bc8cff", "#39c5cf", "#d0d7de"
    };
    static const char *kBright[8] = {
        "#6e7681", "#ff7b72", "#56d364", "#e3b341",
        "#79c0ff", "#d2a8ff", "#56d4dd", "#ffffff"
    };
    const int idx = qBound(0, code, 7);
    return QColor(QString::fromLatin1(bright ? kBright[idx] : kNormal[idx]));
}

void TerminalView::handleCsiSequence(char finalChar, const QString &params)
{
    if (finalChar == 'm') {
        if (params.isEmpty()) {
            m_curAnsiFg   = QColor();
            m_curAnsiBg   = QColor();
            m_curAnsiBold = false;
            return;
        }
        const QStringList parts = params.split(QLatin1Char(';'));
        for (const QString &p : parts) {
            const int code = p.isEmpty() ? 0 : p.toInt();
            if (code == 0) {
                m_curAnsiFg   = QColor();
                m_curAnsiBg   = QColor();
                m_curAnsiBold = false;
            } else if (code == 1) {
                m_curAnsiBold = true;
            } else if (code == 22) {
                m_curAnsiBold = false;
            } else if (code >= 30 && code <= 37) {
                m_curAnsiFg = ansiPaletteColor(code - 30, m_curAnsiBold);
            } else if (code == 39) {
                m_curAnsiFg = QColor();
            } else if (code >= 90 && code <= 97) {
                m_curAnsiFg = ansiPaletteColor(code - 90, true);
            } else if (code >= 40 && code <= 47) {
                m_curAnsiBg = ansiPaletteColor(code - 40, false);
            } else if (code == 49) {
                m_curAnsiBg = QColor();
            } else if (code >= 100 && code <= 107) {
                m_curAnsiBg = ansiPaletteColor(code - 100, true);
            }
        }
        return;
    }

    if (finalChar == 'J') {
        const int mode = params.isEmpty() ? 0 : params.toInt();
        if (mode == 2 || mode == 3) {
            clear();
            m_atLineStart = true;
        }
        return;
    }

    if (finalChar == 'K') {
        /* Erase current line from start when CR was pending or clear trailing line */
        QTextCursor c = textCursor();
        c.movePosition(QTextCursor::End);
        if (params.toInt() == 2) {
            c.movePosition(QTextCursor::StartOfBlock, QTextCursor::KeepAnchor);
            c.removeSelectedText();
            m_atLineStart = true;
        }
        return;
    }

    /* Other cursor-movement CSI codes (H, f, A..D) are safely absorbed */
}

void TerminalView::appendVt100Bytes(const QByteArray &data, bool isTx)
{
    const QColor baseColor = isTx ? m_txColor : m_rxColor;
    const QString ts = m_showTimestamps
                           ? QDateTime::currentDateTime().toString(QStringLiteral("HH:mm:ss.zzz"))
                           : QString();
    const QString dir = isTx ? QStringLiteral("TX") : QStringLiteral("RX");

    QString pendingText;
    auto flushPending = [&]() {
        if (pendingText.isEmpty()) return;
        const QColor fg = (!isTx && m_curAnsiFg.isValid()) ? m_curAnsiFg : baseColor;
        const QColor bg = (!isTx && m_curAnsiBg.isValid()) ? m_curAnsiBg : QColor();
        const bool bold = (!isTx && m_curAnsiBold);
        appendColoredText(pendingText, fg, bold, bg);
        pendingText.clear();
    };

    for (int i = 0; i < data.size(); ++i) {
        const auto ch = static_cast<unsigned char>(data[i]);

        /* ANSI escape sequence parser (RX only so local TX echo stays clean) */
        if (!isTx && m_ansiState == AnsiState::Esc) {
            if (ch == '[') {
                m_ansiState = AnsiState::Csi;
                m_csiParams.clear();
            } else {
                m_ansiState = AnsiState::Normal;
            }
            continue;
        }
        if (!isTx && m_ansiState == AnsiState::Csi) {
            if (ch >= 0x40U && ch <= 0x7EU) {
                flushPending();
                handleCsiSequence(static_cast<char>(ch), m_csiParams);
                m_ansiState = AnsiState::Normal;
                m_csiParams.clear();
            } else if (m_csiParams.size() < 48) {
                m_csiParams.append(QLatin1Char(static_cast<char>(ch)));
            } else {
                m_ansiState = AnsiState::Normal;
                m_csiParams.clear();
            }
            continue;
        }

        if (!isTx && ch == 0x1BU) {
            flushPending();
            m_ansiState = AnsiState::Esc;
            continue;
        }

        if (ch == 0x07U) { /* BEL */
            emit bellTriggered();
            continue;
        }

        if (ch == 0x08U || ch == 0x7FU) { /* Backspace / DEL */
            flushPending();
            m_pendingCr = false;
            QTextCursor c = textCursor();
            c.movePosition(QTextCursor::End);
            if (c.positionInBlock() > 0) {
                c.deletePreviousChar();
                if (m_autoScroll) setTextCursor(c);
            }
            continue;
        }

        if (ch == '\r') {
            flushPending();
            m_pendingCr       = true;
            m_pendingCrFromTx = isTx;
            continue;
        }

        if (ch == '\n') {
            m_pendingCr       = false;
            m_pendingCrFromTx = false;
            pendingText.append(QLatin1Char('\n'));
            flushPending();
            continue;
        }

        /* Standalone CR followed by printable text:
         *  - RX following RX CR (no timestamps): VT100 overwrite current line (progress bars, prompts)
         *  - Local TX echo CR or direction change (TX -> RX): advance to new line so echoed commands aren't clobbered */
        if (m_pendingCr) {
            const bool overwriteLine = (!isTx && !m_pendingCrFromTx && !m_showTimestamps);
            m_pendingCr       = false;
            m_pendingCrFromTx = false;
            flushPending();
            if (overwriteLine) {
                QTextCursor c = textCursor();
                c.movePosition(QTextCursor::End);
                c.movePosition(QTextCursor::StartOfBlock, QTextCursor::KeepAnchor);
                c.removeSelectedText();
                m_atLineStart = true;
            } else {
                pendingText.append(QLatin1Char('\n'));
                flushPending();
            }
        }

        if (m_showTimestamps && m_atLineStart && pendingText.isEmpty()) {
            pendingText += QStringLiteral("[%1 %2] ").arg(ts, dir);
            m_atLineStart = false;
        }

        if (ch == '\t' || (ch >= 0x20U && ch <= 0x7EU)) {
            pendingText.append(QLatin1Char(static_cast<char>(ch)));
        } else if (ch >= 0x80U) {
            /* Pass through valid UTF-8 / Latin-1 printable characters cleanly */
            pendingText.append(QLatin1Char(static_cast<char>(ch)));
        }
    }

    flushPending();
}

QString TerminalView::formatAsciiChunk(const QByteArray &data) const
{
    QString out;
    out.reserve(data.size() + 16);
    for (int i = 0; i < data.size(); ++i) {
        const auto ch = static_cast<unsigned char>(data[i]);
        if (ch == '\r') {
            if (i + 1 < data.size() && data[i + 1] == '\n') {
                continue;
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

    if (m_displayMode == TerminalDisplayMode::Vt100) {
        appendVt100Bytes(data, isTx);
        return;
    }

    const QColor col = isTx ? m_txColor : m_rxColor;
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
    line += QStringLiteral("[%1 %2] %3\n")
                .arg(ts, isError ? QStringLiteral("ERR") : QStringLiteral("SYS"), msg);
    appendColoredText(line, isError ? m_errColor : m_sysColor);
}

void TerminalView::keyPressEvent(QKeyEvent *event)
{
    const Qt::KeyboardModifiers mods = event->modifiers();
    const int key = event->key();

    /* Font zoom shortcuts */
    if ((mods & Qt::ControlModifier) && (key == Qt::Key_Plus || key == Qt::Key_Equal)) {
        zoomTerminal(1);
        event->accept();
        return;
    }
    if ((mods & Qt::ControlModifier) && key == Qt::Key_Minus) {
        zoomTerminal(-1);
        event->accept();
        return;
    }
    if ((mods & Qt::ControlModifier) && key == Qt::Key_0) {
        resetZoom();
        event->accept();
        return;
    }

    /* Always support Ctrl+Shift+C (Copy) & Ctrl+Shift+V (Paste to Serial) */
    if ((mods & Qt::ControlModifier) && (mods & Qt::ShiftModifier) && key == Qt::Key_C) {
        copy();
        event->accept();
        return;
    }
    if ((mods & Qt::ControlModifier) && (mods & Qt::ShiftModifier) && key == Qt::Key_V) {
        const QString clip = QApplication::clipboard()->text();
        if (!clip.isEmpty()) emit rawBytesTyped(clip.toUtf8());
        event->accept();
        return;
    }

    if (!m_directTyping) {
        QPlainTextEdit::keyPressEvent(event);
        return;
    }

    /* Standard copy when text is selected; otherwise Ctrl+C sends 0x03 (ETX) */
    if ((mods & Qt::ControlModifier) && key == Qt::Key_C && textCursor().hasSelection()) {
        copy();
        event->accept();
        return;
    }

    /* Paste clipboard directly over serial in HyperTerminal mode */
    if ((mods & Qt::ControlModifier) && key == Qt::Key_V) {
        const QString clip = QApplication::clipboard()->text();
        if (!clip.isEmpty()) {
            emit rawBytesTyped(clip.toUtf8());
        }
        event->accept();
        return;
    }

    QByteArray out;
    if ((mods & Qt::ControlModifier) && !(mods & Qt::AltModifier) && key >= Qt::Key_A && key <= Qt::Key_Z) {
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
        case Qt::Key_PageUp:    out = "\x1B[5~";    break;
        case Qt::Key_PageDown:  out = "\x1B[6~";    break;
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

void TerminalView::mousePressEvent(QMouseEvent *event)
{
    if (event->button() == Qt::MiddleButton && m_directTyping) {
        const QString clip = QApplication::clipboard()->text();
        if (!clip.isEmpty()) {
            emit rawBytesTyped(clip.toUtf8());
            event->accept();
            return;
        }
    }
    QPlainTextEdit::mousePressEvent(event);
}

void TerminalView::wheelEvent(QWheelEvent *event)
{
    if (event->modifiers() & Qt::ControlModifier) {
        const int dy = event->angleDelta().y();
        if (dy > 0) zoomTerminal(1);
        else if (dy < 0) zoomTerminal(-1);
        event->accept();
        return;
    }
    QPlainTextEdit::wheelEvent(event);
}

void TerminalView::contextMenuEvent(QContextMenuEvent *event)
{
    QMenu menu(this);

    QAction *actCopy = menu.addAction(QStringLiteral("&Copy\tCtrl+Shift+C"));
    actCopy->setEnabled(textCursor().hasSelection());
    connect(actCopy, &QAction::triggered, this, &QPlainTextEdit::copy);

    QAction *actPaste = menu.addAction(QStringLiteral("&Paste to Serial\tCtrl+Shift+V"));
    actPaste->setEnabled(!QApplication::clipboard()->text().isEmpty());
    connect(actPaste, &QAction::triggered, this, [this]() {
        const QString clip = QApplication::clipboard()->text();
        if (!clip.isEmpty()) emit rawBytesTyped(clip.toUtf8());
    });

    QAction *actSelAll = menu.addAction(QStringLiteral("Select &All"));
    connect(actSelAll, &QAction::triggered, this, &QPlainTextEdit::selectAll);

    menu.addSeparator();

    QAction *actCtrlC = menu.addAction(QStringLiteral("Send Ctrl+C (0x03)"));
    connect(actCtrlC, &QAction::triggered, this, [this]() {
        emit rawBytesTyped(QByteArray(1, '\x03'));
    });

    QAction *actBreak = menu.addAction(QStringLiteral("Send &Break"));
    connect(actBreak, &QAction::triggered, this, &TerminalView::sendBreakRequested);

    menu.addSeparator();

    QAction *actZoomIn = menu.addAction(QStringLiteral("Zoom &In\tCtrl++"));
    connect(actZoomIn, &QAction::triggered, this, [this]() { zoomTerminal(1); });
    QAction *actZoomOut = menu.addAction(QStringLiteral("Zoom &Out\tCtrl+-"));
    connect(actZoomOut, &QAction::triggered, this, [this]() { zoomTerminal(-1); });
    QAction *actZoomReset = menu.addAction(QStringLiteral("Reset &Zoom\tCtrl+0"));
    connect(actZoomReset, &QAction::triggered, this, &TerminalView::resetZoom);

    menu.addSeparator();

    QAction *actClear = menu.addAction(QStringLiteral("Clear &Screen\tCtrl+L"));
    connect(actClear, &QAction::triggered, this, &TerminalView::clearTerminal);

    menu.exec(event->globalPos());
}
