#ifndef OMNI_TERMINAL_VIEW_HPP
#define OMNI_TERMINAL_VIEW_HPP

#include "serial_port_driver.h"

#include <QByteArray>
#include <QColor>
#include <QFont>
#include <QPlainTextEdit>
#include <QString>

enum class TerminalDisplayMode {
    Vt100    = 0, /* Classic HyperTerminal VT100 / ANSI emulation */
    Ascii    = 1, /* Escaped ASCII log view */
    Hex      = 2, /* Raw HEX stream */
    HexAscii = 3  /* 16-byte HEX + ASCII dump */
};

enum class TerminalTheme {
    ClassicDark   = 0,
    PhosphorGreen = 1,
    AmberCrt      = 2,
    ClassicWhite  = 3,
    MidnightBlue  = 4
};

class TerminalView : public QPlainTextEdit {
    Q_OBJECT
public:
    explicit TerminalView(QWidget *parent = nullptr);

    void setDisplayMode(TerminalDisplayMode mode);
    TerminalDisplayMode displayMode() const { return m_displayMode; }

    void setTheme(TerminalTheme theme);
    TerminalTheme theme() const { return m_theme; }

    void setShowTimestamps(bool show);
    void setAutoScroll(bool autoScroll);
    void setDirectTypingEnabled(bool enabled);
    void setDirectTypingEol(omni_term_eol_t eol);
    void setConnectedVisual(bool connected);

    void setTerminalFont(const QFont &font);
    void zoomTerminal(int deltaPts);
    void resetZoom();

    bool findInTerminal(const QString &needle, bool backward = false);

    void appendData(const QByteArray &data, bool isTx);
    void appendSystemMessage(const QString &msg, bool isError = false);
    void clearTerminal();

signals:
    void rawBytesTyped(const QByteArray &bytes);
    void sendBreakRequested();
    void bellTriggered();

protected:
    void keyPressEvent(QKeyEvent *event) override;
    void contextMenuEvent(QContextMenuEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void wheelEvent(QWheelEvent *event) override;

private:
    enum class AnsiState {
        Normal = 0,
        Esc    = 1,
        Csi    = 2
    };

    void applyThemePalette();
    void appendColoredText(const QString &text, const QColor &fg, bool bold = false, const QColor &bg = QColor());
    void appendVt100Bytes(const QByteArray &data, bool isTx);
    void handleCsiSequence(char finalChar, const QString &params);
    QColor ansiPaletteColor(int code, bool bright) const;

    QString formatHexLines(const QByteArray &data, bool withAscii) const;
    QString formatAsciiChunk(const QByteArray &data) const;

    TerminalDisplayMode m_displayMode    = TerminalDisplayMode::Vt100;
    TerminalTheme       m_theme          = TerminalTheme::ClassicWhite;
    bool                m_showTimestamps = false;
    bool                m_autoScroll     = true;
    bool                m_directTyping   = true;
    bool                m_connectedVis   = false;
    omni_term_eol_t     m_directEol      = OMNI_TERM_EOL_CRLF;
    bool                m_atLineStart    = true;
    bool                m_pendingCr      = false;
    bool                m_pendingCrFromTx = false;
    int                 m_baseFontPts    = 11;

    /* Theme colors */
    QColor              m_bgColor;
    QColor              m_fgColor;
    QColor              m_txColor;
    QColor              m_rxColor;
    QColor              m_sysColor;
    QColor              m_errColor;

    /* VT100 / ANSI SGR state */
    AnsiState           m_ansiState = AnsiState::Normal;
    QString             m_csiParams;
    QColor              m_curAnsiFg;
    QColor              m_curAnsiBg;
    bool                m_curAnsiBold = false;
};

#endif /* OMNI_TERMINAL_VIEW_HPP */
