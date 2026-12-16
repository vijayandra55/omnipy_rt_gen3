#include "board_visualizer.hpp"

#include <QMouseEvent>
#include <QPainter>
#include <QRadialGradient>
#include <algorithm>
#include <cmath>

static inline QPointF visMousePos(const QMouseEvent *e)
{
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
    return e->position();
#else
    return e->localPos();
#endif
}

BoardVisualizerWidget::BoardVisualizerWidget(QWidget *parent)
    : QWidget(parent)
{
    setMinimumSize(780, 260);
    setMouseTracking(true);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
}

void BoardVisualizerWidget::setBoardState(const BoardIoState &state)
{
    m_state = state;
    update();
}

void BoardVisualizerWidget::setConnected(bool connected)
{
    m_connected = connected;
    update();
}

void BoardVisualizerWidget::setDarkTheme(bool dark)
{
    m_dark = dark;
    update();
}

void BoardVisualizerWidget::computeHitRects()
{
    const double w = static_cast<double>(width());
    const double h = static_cast<double>(height());
    const double pad = 16.0;
    const double topY = 44.0;
    const double availH = std::max(140.0, h - topY - pad);

    /* Left 56% = 6 LED bank, Middle 24% = Relay K1, Right 20% = Buzzer PA6 */
    const double ledZoneW = (w - 4.0 * pad) * 0.56;
    const double relayW   = (w - 4.0 * pad) * 0.24;
    const double buzzW    = (w - 4.0 * pad) * 0.20;

    const double ledStep = ledZoneW / 6.0;
    const double ledSide = std::min(ledStep - 10.0, std::min(96.0, availH * 0.62));
    const double ledCy   = topY + availH * 0.48;

    for (int i = 0; i < 6; ++i) {
        const double cx = pad + ledStep * (static_cast<double>(i) + 0.5);
        m_ledRects[i] = QRectF(cx - ledSide * 0.5, ledCy - ledSide * 0.5, ledSide, ledSide);
    }

    const double rx = pad * 2.0 + ledZoneW;
    m_relayRect = QRectF(rx, topY + 6.0, relayW, availH - 12.0);

    const double bx = rx + relayW + pad;
    m_buzzerRect = QRectF(bx, topY + 6.0, buzzW, availH - 12.0);
}

void BoardVisualizerWidget::mouseMoveEvent(QMouseEvent *e)
{
    computeHitRects();
    const QPointF pt = visMousePos(e);
    int kind = 0, idx = -1;

    for (int i = 0; i < 6; ++i) {
        if (m_ledRects[i].adjusted(-6, -6, 6, 22).contains(pt)) {
            kind = 1; idx = i; break;
        }
    }
    if (kind == 0 && m_relayRect.contains(pt))  kind = 2;
    if (kind == 0 && m_buzzerRect.contains(pt)) kind = 3;

    if (kind != m_hoverKind || idx != m_hoverIdx) {
        m_hoverKind = kind;
        m_hoverIdx  = idx;
        setCursor((kind != 0 && m_connected) ? Qt::PointingHandCursor : Qt::ArrowCursor);
        update();
    }
    QWidget::mouseMoveEvent(e);
}

void BoardVisualizerWidget::leaveEvent(QEvent *e)
{
    m_hoverKind = 0;
    m_hoverIdx  = -1;
    setCursor(Qt::ArrowCursor);
    update();
    QWidget::leaveEvent(e);
}

void BoardVisualizerWidget::mousePressEvent(QMouseEvent *e)
{
    if (e->button() == Qt::LeftButton && m_connected) {
        computeHitRects();
        const QPointF pt = visMousePos(e);
        for (int i = 0; i < 6; ++i) {
            if (m_ledRects[i].adjusted(-6, -6, 6, 22).contains(pt)) {
                emit ledClicked(i);
                return;
            }
        }
        if (m_relayRect.contains(pt))  { emit relayClicked(); return; }
        if (m_buzzerRect.contains(pt)) { emit buzzerClicked(); return; }
    }
    QWidget::mousePressEvent(e);
}

void BoardVisualizerWidget::paintEvent(QPaintEvent *)
{
    computeHitRects();
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);

    const QColor outerBg   = m_dark ? QColor(0x0b, 0x11, 0x20) : QColor(0xf8, 0xfa, 0xfc);
    const QColor cardBg    = m_dark ? QColor(0x11, 0x1c, 0x33) : QColor(0xff, 0xff, 0xff);
    const QColor borderCol = m_dark ? QColor(0x33, 0x41, 0x55) : QColor(0xcb, 0xd5, 0xe1);
    const QColor hoverCol  = m_dark ? QColor(0x38, 0xbd, 0xf8) : QColor(0x25, 0x63, 0xeb);
    const QColor textCol   = m_dark ? QColor(0xf1, 0xf5, 0xf9) : QColor(0x0f, 0x17, 0x2a);
    const QColor subCol    = m_dark ? QColor(0x94, 0xa3, 0xb8) : QColor(0x47, 0x55, 0x69);

    p.fillRect(rect(), outerBg);
    p.setPen(QPen(borderCol, 1.0));
    p.drawRoundedRect(rect().adjusted(1, 1, -2, -2), 8, 8);

    /* Top interactive board banner */
    QFont titleFont = font();
    titleFont.setBold(true);
    titleFont.setPointSize(10);
    p.setFont(titleFont);
    p.setPen(textCol);
    const QString phaseText = m_state.phaseLabel.isEmpty()
                                  ? QStringLiteral("OmniPy STM32F429 Gen3 — Interactive Virtual Board (click LEDs, Relay K1, or Buzzer)")
                                  : QStringLiteral("Live Board State: %1").arg(m_state.phaseLabel);
    p.drawText(QRectF(16, 10, width() - 260, 26), Qt::AlignLeft | Qt::AlignVCenter, phaseText);

    QFont statFont = font();
    statFont.setPointSize(9);
    p.setFont(statFont);
    p.setPen(subCol);
    p.drawText(QRectF(width() - 250, 10, 234, 26), Qt::AlignRight | Qt::AlignVCenter,
               QStringLiteral("Mask: 0x%1 | Clicks: %2 | Beeps: %3")
                   .arg(QString::number(m_state.ledMask, 16).toUpper().rightJustified(2, QLatin1Char('0')))
                   .arg(m_state.relayClicks)
                   .arg(m_state.buzzerBeeps));

    /* ---- 1. 6-LED Bank Panel ---- */
    const QRectF ledPanel(14.0, 44.0, m_relayRect.left() - 28.0, height() - 58.0);
    p.setBrush(cardBg);
    p.setPen(QPen(borderCol, 1.0));
    p.drawRoundedRect(ledPanel, 8, 8);

    p.setFont(statFont);
    p.setPen(subCol);
    p.drawText(QRectF(ledPanel.left() + 10, ledPanel.top() + 6, ledPanel.width() - 20, 18),
               Qt::AlignLeft | Qt::AlignVCenter,
               QStringLiteral("On-Board 6-LED Array (Port D: PD15..PD10) — Click any LED to toggle"));

    static const QColor kLedColors[6] = {
        QColor(0xef, 0x44, 0x44), /* L2 Red */
        QColor(0xf9, 0x73, 0x16), /* L3 Orange */
        QColor(0xea, 0xb3, 0x08), /* L4 Amber/Yellow */
        QColor(0x22, 0xc5, 0x5e), /* L5 Green */
        QColor(0x06, 0xb6, 0xd4), /* L6 Cyan */
        QColor(0x3b, 0x82, 0xf6)  /* L7 Blue */
    };
    static const char *kLedPins[6] = { "PD15", "PD14", "PD13", "PD12", "PD11", "PD10" };

    for (int i = 0; i < 6; ++i) {
        const QRectF r = m_ledRects[i];
        const bool isOn = (m_state.ledMask & (1U << i)) != 0U;
        const bool hov  = (m_hoverKind == 1 && m_hoverIdx == i);
        const QPointF c = r.center();
        const double rad = std::min(r.width(), r.height()) * 0.40;

        /* Outer glow halo when ON */
        if (isOn) {
            QRadialGradient glow(c, rad * 1.75);
            QColor g0 = kLedColors[i]; g0.setAlpha(m_dark ? 175 : 135);
            QColor g1 = kLedColors[i]; g1.setAlpha(0);
            glow.setColorAt(0.0, g0);
            glow.setColorAt(1.0, g1);
            p.setPen(Qt::NoPen);
            p.setBrush(glow);
            p.drawEllipse(c, rad * 1.75, rad * 1.75);
        }

        /* Metallic bezel */
        p.setPen(QPen(hov ? hoverCol : borderCol, hov ? 2.2 : 1.4));
        p.setBrush(m_dark ? QColor(0x1e, 0x29, 0x3b) : QColor(0xe2, 0xe8, 0xf0));
        p.drawEllipse(c, rad + 4.0, rad + 4.0);

        /* LED Dome */
        QRadialGradient dome(QPointF(c.x() - rad * 0.3, c.y() - rad * 0.3), rad * 1.2);
        if (isOn) {
            dome.setColorAt(0.0, QColor(255, 255, 255));
            dome.setColorAt(0.35, kLedColors[i].lighter(120));
            dome.setColorAt(1.0, kLedColors[i].darker(120));
        } else {
            QColor offBase = kLedColors[i].darker(m_dark ? 380 : 210);
            offBase.setAlpha(m_dark ? 130 : 85);
            dome.setColorAt(0.0, m_dark ? QColor(0x47, 0x55, 0x69) : QColor(0xcb, 0xd5, 0xe1));
            dome.setColorAt(1.0, offBase);
        }
        p.setPen(Qt::NoPen);
        p.setBrush(dome);
        p.drawEllipse(c, rad, rad);

        /* Labels */
        QFont lf = font();
        lf.setBold(true);
        lf.setPointSize(9);
        p.setFont(lf);
        p.setPen(isOn ? kLedColors[i] : textCol);
        p.drawText(QRectF(r.left() - 8, c.y() + rad + 8, r.width() + 16, 16),
                   Qt::AlignCenter, QStringLiteral("L%1").arg(i + 2));

        lf.setBold(false);
        lf.setPointSize(8);
        p.setFont(lf);
        p.setPen(subCol);
        p.drawText(QRectF(r.left() - 8, c.y() + rad + 23, r.width() + 16, 14),
                   Qt::AlignCenter, QString::fromLatin1(kLedPins[i]));
    }

    /* ---- 2. Relay K1 Card ---- */
    const bool rClosed = m_state.relayClosed;
    const bool rHov    = (m_hoverKind == 2);
    p.setBrush(cardBg);
    p.setPen(QPen(rHov ? hoverCol : (rClosed ? QColor(0x16, 0xa3, 0x4a) : borderCol), rHov || rClosed ? 2.0 : 1.0));
    p.drawRoundedRect(m_relayRect, 8, 8);

    QFont cardTitle = font();
    cardTitle.setBold(true);
    cardTitle.setPointSize(9);
    p.setFont(cardTitle);
    p.setPen(rClosed ? QColor(0x16, 0xa3, 0x4a) : textCol);
    p.drawText(QRectF(m_relayRect.left() + 8, m_relayRect.top() + 8, m_relayRect.width() - 16, 18),
               Qt::AlignCenter, QStringLiteral("Relay K1 (PD7 / J6)"));

    /* Draw SPDT contact schematic */
    const QPointF rc = m_relayRect.center();
    const double leftX  = m_relayRect.left() + 28.0;
    const double rightX = m_relayRect.right() - 28.0;
    const double ncY    = rc.y() - 22.0;
    const double noY    = rc.y() + 22.0;
    const QPointF comPt(leftX, rc.y());
    const QPointF ncPt(rightX, ncY);
    const QPointF noPt(rightX, noY);

    /* Contact leads */
    p.setPen(QPen(subCol, 2.0));
    p.drawLine(QPointF(m_relayRect.left() + 12.0, rc.y()), comPt);
    p.drawLine(ncPt, QPointF(m_relayRect.right() - 12.0, ncY));
    p.drawLine(noPt, QPointF(m_relayRect.right() - 12.0, noY));

    /* Moving armature blade */
    const QColor activeCol = rClosed ? QColor(0x16, 0xa3, 0x4a) : QColor(0x25, 0x63, 0xeb);
    p.setPen(QPen(activeCol, 3.5, Qt::SolidLine, Qt::RoundCap));
    p.drawLine(comPt, rClosed ? noPt : ncPt);

    /* Terminal dots */
    p.setPen(QPen(textCol, 1.5));
    p.setBrush(activeCol);
    p.drawEllipse(comPt, 5.0, 5.0);
    p.setBrush(!rClosed ? QColor(0x25, 0x63, 0xeb) : cardBg);
    p.drawEllipse(ncPt, 5.0, 5.0);
    p.setBrush(rClosed ? QColor(0x16, 0xa3, 0x4a) : cardBg);
    p.drawEllipse(noPt, 5.0, 5.0);

    QFont pinFont = font();
    pinFont.setPointSize(8);
    pinFont.setBold(true);
    p.setFont(pinFont);
    p.setPen(subCol);
    p.drawText(QRectF(leftX - 18, rc.y() + 10, 38, 14), Qt::AlignCenter, QStringLiteral("COM"));
    p.drawText(QRectF(rightX - 16, ncY - 18, 34, 14), Qt::AlignCenter, QStringLiteral("NC"));
    p.drawText(QRectF(rightX - 16, noY + 8,  34, 14), Qt::AlignCenter, QStringLiteral("NO"));

    p.setPen(rClosed ? QColor(0x16, 0xa3, 0x4a) : subCol);
    p.drawText(QRectF(m_relayRect.left() + 6, m_relayRect.bottom() - 26, m_relayRect.width() - 12, 20),
               Qt::AlignCenter,
               rClosed ? QStringLiteral("CLOSED (COM ↔ NO)") : QStringLiteral("OPEN (COM ↔ NC)"));

    /* ---- 3. Buzzer PA6 Card ---- */
    const bool bOn  = m_state.buzzerActive;
    const bool bHov = (m_hoverKind == 3);
    p.setBrush(cardBg);
    p.setPen(QPen(bHov ? hoverCol : (bOn ? QColor(0xea, 0x58, 0x0c) : borderCol), bHov || bOn ? 2.0 : 1.0));
    p.drawRoundedRect(m_buzzerRect, 8, 8);

    p.setFont(cardTitle);
    p.setPen(bOn ? QColor(0xea, 0x58, 0x0c) : textCol);
    p.drawText(QRectF(m_buzzerRect.left() + 6, m_buzzerRect.top() + 8, m_buzzerRect.width() - 12, 18),
               Qt::AlignCenter, QStringLiteral("Buzzer (PA6)"));

    const QPointF bc = m_buzzerRect.center();
    const double brad = std::min(m_buzzerRect.width(), m_buzzerRect.height()) * 0.22;

    if (bOn) {
        for (int ring = 1; ring <= 3; ++ring) {
            QColor rcCol(0xf9, 0x73, 0x16, 200 - ring * 50);
            p.setPen(QPen(rcCol, 2.0));
            p.setBrush(Qt::NoBrush);
            p.drawEllipse(bc, brad + ring * 9.0, brad + ring * 9.0);
        }
    }

    p.setPen(QPen(bOn ? QColor(0xea, 0x58, 0x0c) : borderCol, 2.0));
    p.setBrush(bOn ? QColor(0xfb, 0x92, 0x3c) : (m_dark ? QColor(0x1e, 0x29, 0x3b) : QColor(0x33, 0x41, 0x55)));
    p.drawEllipse(bc, brad, brad);
    p.setBrush(bOn ? QColor(0xff, 0xff, 0xff) : (m_dark ? QColor(0x0f, 0x17, 0x2a) : QColor(0x0f, 0x17, 0x2a)));
    p.drawEllipse(bc, brad * 0.34, brad * 0.34);

    p.setFont(pinFont);
    p.setPen(bOn ? QColor(0xea, 0x58, 0x0c) : subCol);
    p.drawText(QRectF(m_buzzerRect.left() + 6, m_buzzerRect.bottom() - 26, m_buzzerRect.width() - 12, 20),
               Qt::AlignCenter,
               bOn ? QStringLiteral("BEEPING!") : QStringLiteral("Click to Chirp"));
}
