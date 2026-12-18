#include "board_indicator_widget.hpp"

#include <QMouseEvent>
#include <QPainter>
#include <QRadialGradient>
#include <algorithm>

static inline QPointF indicatorMousePos(const QMouseEvent *e)
{
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
    return e->position();
#else
    return e->localPos();
#endif
}

BoardIndicatorWidget::BoardIndicatorWidget(QWidget *parent)
    : QWidget(parent)
{
    setMinimumHeight(66);
    setMaximumHeight(74);
    setMouseTracking(true);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    setToolTip(QStringLiteral("Click any LED (L2..L7) or Relay K1 to toggle directly on the selected board."));
}

void BoardIndicatorWidget::setBoardState(const QString &boardIp, uint8_t ledMask,
                                         bool relayClosed, bool reachable, bool busy)
{
    m_boardIp     = boardIp;
    m_ledMask     = static_cast<uint8_t>(ledMask & 0x3FU);
    m_relayClosed = relayClosed;
    m_reachable   = reachable;
    m_busy        = busy;
    update();
}

void BoardIndicatorWidget::setDarkTheme(bool dark)
{
    m_dark = dark;
    update();
}

void BoardIndicatorWidget::computeHitRects()
{
    const double w = static_cast<double>(width());
    const double h = static_cast<double>(height());
    const double pad = 4.0;
    const double gap = 10.0;

    const double innerW  = std::max(300.0, w - 2.0 * pad - gap);
    const double ledW    = innerW * 0.65;
    const double relayW  = innerW - ledW;

    m_ledPanelRect = QRectF(pad, pad, ledW, h - 2.0 * pad);
    m_relayRect    = QRectF(m_ledPanelRect.right() + gap, pad, relayW, h - 2.0 * pad);

    const double cellPadX = 8.0;
    const double availW   = std::max(120.0, m_ledPanelRect.width() - 2.0 * cellPadX);
    const double step     = availW / 6.0;

    for (int i = 0; i < 6; ++i) {
        m_ledHitRects[i] = QRectF(m_ledPanelRect.left() + cellPadX + step * static_cast<double>(i),
                                  m_ledPanelRect.top() + 4.0,
                                  step,
                                  m_ledPanelRect.height() - 8.0);
    }
}

void BoardIndicatorWidget::mouseMoveEvent(QMouseEvent *e)
{
    computeHitRects();
    const QPointF pt = indicatorMousePos(e);
    int kind = 0;
    int idx  = -1;

    if (!m_boardIp.isEmpty()) {
        for (int i = 0; i < 6; ++i) {
            if (m_ledHitRects[i].contains(pt)) {
                kind = 1;
                idx  = i;
                break;
            }
        }
        if (kind == 0 && m_relayRect.contains(pt)) {
            kind = 2;
        }
    }

    if (kind != m_hoverKind || idx != m_hoverIdx) {
        m_hoverKind = kind;
        m_hoverIdx  = idx;
        setCursor((kind != 0) ? Qt::PointingHandCursor : Qt::ArrowCursor);
        update();
    }
    QWidget::mouseMoveEvent(e);
}

void BoardIndicatorWidget::leaveEvent(QEvent *e)
{
    m_hoverKind = 0;
    m_hoverIdx  = -1;
    setCursor(Qt::ArrowCursor);
    update();
    QWidget::leaveEvent(e);
}

void BoardIndicatorWidget::mousePressEvent(QMouseEvent *e)
{
    if (e->button() == Qt::LeftButton && !m_boardIp.isEmpty()) {
        computeHitRects();
        const QPointF pt = indicatorMousePos(e);
        for (int i = 0; i < 6; ++i) {
            if (m_ledHitRects[i].contains(pt)) {
                emit ledClicked(i);
                return;
            }
        }
        if (m_relayRect.contains(pt)) {
            emit relayClicked();
            return;
        }
    }
    QWidget::mousePressEvent(e);
}

void BoardIndicatorWidget::paintEvent(QPaintEvent *)
{
    computeHitRects();
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);

    const bool hasBoard = !m_boardIp.isEmpty();

    const QColor cardBg    = m_dark ? QColor(0x0b, 0x12, 0x20) : QColor(0xf8, 0xfa, 0xfc);
    const QColor borderCol = m_dark ? QColor(0x33, 0x41, 0x55) : QColor(0xcb, 0xd5, 0xe1);
    const QColor hoverCol  = m_dark ? QColor(0x38, 0xbd, 0xf8) : QColor(0x25, 0x63, 0xeb);
    const QColor textCol   = m_dark ? QColor(0xf1, 0xf5, 0xf9) : QColor(0x0f, 0x17, 0x2a);
    const QColor subCol    = m_dark ? QColor(0x94, 0xa3, 0xb8) : QColor(0x64, 0x74, 0x8b);
    const QColor mutedCol  = m_dark ? QColor(0x47, 0x55, 0x69) : QColor(0x94, 0xa3, 0xb8);

    /* ---- 1. On-Board 6-LED Array Card (L2..L7 on PD15..PD10) ---- */
    const bool anyLedOn = (m_ledMask != 0U);
    p.setBrush(cardBg);
    p.setPen(QPen(anyLedOn ? QColor(0x25, 0x63, 0xeb) : borderCol, anyLedOn ? 1.5 : 1.0));
    p.drawRoundedRect(m_ledPanelRect, 6, 6);

    static const QColor kLedColors[6] = {
        QColor(0xef, 0x44, 0x44), /* L2 Red */
        QColor(0xf9, 0x73, 0x16), /* L3 Orange */
        QColor(0xea, 0xb3, 0x08), /* L4 Amber/Yellow */
        QColor(0x22, 0xc5, 0x5e), /* L5 Green */
        QColor(0x06, 0xb6, 0xd4), /* L6 Cyan */
        QColor(0x3b, 0x82, 0xf6)  /* L7 Blue */
    };
    static const char *kLedPins[6] = { "PD15", "PD14", "PD13", "PD12", "PD11", "PD10" };

    QFont labelFont = font();
    labelFont.setBold(true);
    labelFont.setPointSize(9);

    QFont pinFont = font();
    pinFont.setBold(false);
    pinFont.setPointSize(8);

    for (int i = 0; i < 6; ++i) {
        const QRectF cell = m_ledHitRects[i];
        const bool isOn = hasBoard && ((m_ledMask & (1U << i)) != 0U);
        const bool hov  = hasBoard && (m_hoverKind == 1 && m_hoverIdx == i);

        /* Subtle cell hover backdrop */
        if (hov) {
            QColor hbg = hoverCol;
            hbg.setAlpha(m_dark ? 35 : 22);
            p.setPen(QPen(hoverCol, 1.0));
            p.setBrush(hbg);
            p.drawRoundedRect(cell.adjusted(2, 1, -2, -1), 5, 5);
        }

        const double rad = std::min(13.0, (cell.height() - 12.0) * 0.34);
        const double cx  = cell.left() + std::min(24.0, cell.width() * 0.30);
        const double cy  = cell.center().y();
        const QPointF c(cx, cy);

        /* Radiant glow halo when ON */
        if (isOn) {
            QRadialGradient glow(c, rad * 1.95);
            QColor g0 = kLedColors[i]; g0.setAlpha(m_dark ? 190 : 150);
            QColor g1 = kLedColors[i]; g1.setAlpha(0);
            glow.setColorAt(0.0, g0);
            glow.setColorAt(1.0, g1);
            p.setPen(Qt::NoPen);
            p.setBrush(glow);
            p.drawEllipse(c, rad * 1.95, rad * 1.95);
        }

        /* Metallic bezel */
        p.setPen(QPen(hov ? hoverCol : borderCol, hov ? 1.8 : 1.2));
        p.setBrush(m_dark ? QColor(0x1e, 0x29, 0x3b) : QColor(0xe2, 0xe8, 0xf0));
        p.drawEllipse(c, rad + 2.5, rad + 2.5);

        /* 3D LED Dome */
        QRadialGradient dome(QPointF(c.x() - rad * 0.30, c.y() - rad * 0.30), rad * 1.25);
        if (isOn) {
            dome.setColorAt(0.0, QColor(255, 255, 255));
            dome.setColorAt(0.35, kLedColors[i].lighter(120));
            dome.setColorAt(1.0, kLedColors[i].darker(120));
        } else {
            QColor offBase = kLedColors[i].darker(m_dark ? 380 : 210);
            offBase.setAlpha(hasBoard ? (m_dark ? 135 : 95) : 55);
            dome.setColorAt(0.0, m_dark ? QColor(0x47, 0x55, 0x69) : QColor(0xcb, 0xd5, 0xe1));
            dome.setColorAt(1.0, offBase);
        }
        p.setPen(Qt::NoPen);
        p.setBrush(dome);
        p.drawEllipse(c, rad, rad);

        /* Label (L2..L7) + Pin (PD15..PD10) to the right of the LED dome */
        const double textX = cx + rad + 8.0;
        const double textW = std::max(28.0, cell.right() - textX - 4.0);

        p.setFont(labelFont);
        p.setPen(!hasBoard ? mutedCol : (isOn ? kLedColors[i] : textCol));
        p.drawText(QRectF(textX, cy - 15.0, textW, 15.0),
                   Qt::AlignLeft | Qt::AlignVCenter,
                   QStringLiteral("L%1 %2").arg(i + 2).arg(isOn ? QStringLiteral("ON") : QString()));

        p.setFont(pinFont);
        p.setPen(!hasBoard ? mutedCol : subCol);
        p.drawText(QRectF(textX, cy + 1.0, textW, 14.0),
                   Qt::AlignLeft | Qt::AlignVCenter,
                   QString::fromLatin1(kLedPins[i]));
    }

    /* ---- 2. Relay K1 (PD7 / J6) Card ---- */
    const bool rClosed = hasBoard && m_relayClosed;
    const bool rHov    = hasBoard && (m_hoverKind == 2);
    const QColor relayOnCol(0x16, 0xa3, 0x4a);

    p.setBrush(cardBg);
    p.setPen(QPen(rHov ? hoverCol : (rClosed ? relayOnCol : borderCol), (rHov || rClosed) ? 1.8 : 1.0));
    p.drawRoundedRect(m_relayRect, 6, 6);

    /* Glowing relay coil indicator LED on far left of Relay card */
    const double rLedRad = 10.0;
    const QPointF rLedC(m_relayRect.left() + 22.0, m_relayRect.center().y());
    if (rClosed) {
        QRadialGradient rGlow(rLedC, rLedRad * 2.0);
        QColor g0 = relayOnCol; g0.setAlpha(m_dark ? 190 : 145);
        QColor g1 = relayOnCol; g1.setAlpha(0);
        rGlow.setColorAt(0.0, g0);
        rGlow.setColorAt(1.0, g1);
        p.setPen(Qt::NoPen);
        p.setBrush(rGlow);
        p.drawEllipse(rLedC, rLedRad * 2.0, rLedRad * 2.0);
    }
    p.setPen(QPen(borderCol, 1.1));
    p.setBrush(m_dark ? QColor(0x1e, 0x29, 0x3b) : QColor(0xe2, 0xe8, 0xf0));
    p.drawEllipse(rLedC, rLedRad + 2.0, rLedRad + 2.0);

    QRadialGradient rDome(QPointF(rLedC.x() - 3.0, rLedC.y() - 3.0), rLedRad * 1.25);
    if (rClosed) {
        rDome.setColorAt(0.0, QColor(255, 255, 255));
        rDome.setColorAt(0.35, QColor(0x4a, 0xde, 0x80));
        rDome.setColorAt(1.0, relayOnCol.darker(115));
    } else {
        rDome.setColorAt(0.0, m_dark ? QColor(0x47, 0x55, 0x69) : QColor(0xcb, 0xd5, 0xe1));
        rDome.setColorAt(1.0, m_dark ? QColor(0x1e, 0x29, 0x3b) : QColor(0x94, 0xa3, 0xb8));
    }
    p.setPen(Qt::NoPen);
    p.setBrush(rDome);
    p.drawEllipse(rLedC, rLedRad, rLedRad);

    /* Compact SPDT switch schematic next to coil LED */
    const double swLeft  = rLedC.x() + 24.0;
    const double swRight = swLeft + 44.0;
    const double swMidY  = m_relayRect.center().y();
    const QPointF comPt(swLeft, swMidY);
    const QPointF ncPt(swRight, swMidY - 12.0);
    const QPointF noPt(swRight, swMidY + 12.0);

    const QColor bladeCol = !hasBoard ? mutedCol : (rClosed ? relayOnCol : QColor(0x25, 0x63, 0xeb));
    p.setPen(QPen(bladeCol, 2.6, Qt::SolidLine, Qt::RoundCap));
    p.drawLine(comPt, rClosed ? noPt : ncPt);

    p.setPen(QPen(hasBoard ? textCol : mutedCol, 1.1));
    p.setBrush(bladeCol);
    p.drawEllipse(comPt, 3.2, 3.2);
    p.setBrush((hasBoard && !rClosed) ? QColor(0x25, 0x63, 0xeb) : cardBg);
    p.drawEllipse(ncPt, 3.2, 3.2);
    p.setBrush(rClosed ? relayOnCol : cardBg);
    p.drawEllipse(noPt, 3.2, 3.2);

    /* Relay title & live state text */
    const double rTextX = swRight + 14.0;
    const double rTextW = std::max(80.0, m_relayRect.right() - rTextX - 8.0);

    p.setFont(labelFont);
    p.setPen(!hasBoard ? mutedCol : (rClosed ? relayOnCol : textCol));
    p.drawText(QRectF(rTextX, swMidY - 17.0, rTextW, 17.0),
               Qt::AlignLeft | Qt::AlignVCenter,
               QStringLiteral("Relay K1 (PD7 / J6)"));

    p.setFont(pinFont);
    p.setPen(!hasBoard ? mutedCol : (rClosed ? relayOnCol : subCol));
    QString stateStr;
    if (!hasBoard) {
        stateStr = QStringLiteral("No board selected");
    } else if (m_busy) {
        stateStr = QStringLiteral("Syncing with %1...").arg(m_boardIp);
    } else if (rClosed) {
        stateStr = QStringLiteral("CLOSED (COM ↔ NO) — ENERGIZED");
    } else {
        stateStr = QStringLiteral("OPEN (COM ↔ NC) — Click to toggle");
    }
    p.drawText(QRectF(rTextX, swMidY + 1.0, rTextW, 16.0),
               Qt::AlignLeft | Qt::AlignVCenter,
               stateStr);
}
