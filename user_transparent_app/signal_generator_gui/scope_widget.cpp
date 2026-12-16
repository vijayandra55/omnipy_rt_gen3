#include "scope_widget.hpp"

#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <algorithm>
#include <cmath>

ScopeWidget::ScopeWidget(QWidget *parent)
    : QWidget(parent)
{
    setMinimumSize(560, 340);
    setMouseTracking(true);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
}

void ScopeWidget::setFrame(const ScopeCaptureFrame &frame)
{
    m_frame    = frame;
    m_hasFrame = (!frame.adc0Volts.isEmpty() || !frame.adc1Volts.isEmpty());
    update();
}

void ScopeWidget::clearFrame()
{
    m_frame    = ScopeCaptureFrame{};
    m_hasFrame = false;
    update();
}

void ScopeWidget::setDarkTheme(bool dark)
{
    m_darkTheme = dark;
    update();
}

void ScopeWidget::setViewMode(ScopeViewMode mode)
{
    m_viewMode = mode;
    update();
}

void ScopeWidget::setShowChannel(int ch, bool show)
{
    if (ch == 0) m_showCh0 = show;
    else m_showCh1 = show;
    update();
}

void ScopeWidget::setAutoScaleY(bool autoY)
{
    m_autoScaleY = autoY;
    update();
}

void ScopeWidget::setShowSampleDots(bool showDots)
{
    m_showDots = showDots;
    update();
}

void ScopeWidget::setTriggerSettings(ScopeTriggerMode mode, int sourceCh, float levelV)
{
    m_trigMode     = mode;
    m_trigSourceCh = (sourceCh == 1) ? 1 : 0;
    m_trigLevelV   = std::clamp(levelV, 0.0f, 3.3f);
    update();
}

void ScopeWidget::setChannelLabels(const QString &ch0Label, const QString &ch1Label)
{
    m_ch0Label = ch0Label;
    m_ch1Label = ch1Label;
    update();
}

QRectF ScopeWidget::plotRect() const
{
    const double left   = 58.0;
    const double right  = 18.0;
    const double top    = 34.0;
    const double bottom = 36.0;
    const double w = std::max(40.0, static_cast<double>(width()) - left - right);
    const double h = std::max(40.0, static_cast<double>(height()) - top - bottom);
    return QRectF(left, top, w, h);
}

int ScopeWidget::findTriggerIndex(const QVector<float> &src, int maxSearch) const
{
    if (m_trigMode == SCOPE_TRIG_NONE || src.size() < 8) return 0;
    const int limit = std::min(maxSearch, static_cast<int>(src.size()) - 2);
    const float hyst = 0.04f;
    bool armed = false;

    for (int i = 1; i <= limit; ++i) {
        const float prev = src[i - 1];
        const float cur  = src[i];
        if (m_trigMode == SCOPE_TRIG_RISING) {
            if (prev <= m_trigLevelV - hyst) armed = true;
            if (armed && prev <= m_trigLevelV && cur >= m_trigLevelV) {
                return i;
            }
        } else if (m_trigMode == SCOPE_TRIG_FALLING) {
            if (prev >= m_trigLevelV + hyst) armed = true;
            if (armed && prev >= m_trigLevelV && cur <= m_trigLevelV) {
                return i;
            }
        }
    }
    return 0;
}

static inline QPointF mouseEventPos(const QMouseEvent *e)
{
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
    return e->position();
#else
    return e->localPos();
#endif
}

void ScopeWidget::mouseMoveEvent(QMouseEvent *event)
{
    m_hoverActive = true;
    m_hoverPos    = mouseEventPos(event);
    update();
    QWidget::mouseMoveEvent(event);
}

void ScopeWidget::leaveEvent(QEvent *event)
{
    m_hoverActive = false;
    update();
    QWidget::leaveEvent(event);
}

void ScopeWidget::mousePressEvent(QMouseEvent *event)
{
    /* Shift+Click in Time mode sets trigger voltage level right at cursor Y */
    if (m_viewMode == SCOPE_VIEW_TIME && (event->modifiers() & Qt::ShiftModifier)) {
        const QRectF rc = plotRect();
        const QPointF pos = mouseEventPos(event);
        if (rc.contains(pos)) {
            const float frac = static_cast<float>((rc.bottom() - pos.y()) / rc.height());
            const float lvl  = std::clamp(frac * 3.3f, 0.0f, 3.3f);
            m_trigLevelV = lvl;
            emit triggerLevelDragged(lvl);
            update();
            return;
        }
    }
    QWidget::mousePressEvent(event);
}

void ScopeWidget::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);

    const QColor outerBg   = m_darkTheme ? QColor(0x0f, 0x17, 0x2a) : QColor(0xf8, 0xfa, 0xfc);
    const QColor plotBg    = m_darkTheme ? QColor(0x09, 0x0e, 0x1a) : QColor(0xff, 0xff, 0xff);
    const QColor borderCol = m_darkTheme ? QColor(0x33, 0x41, 0x55) : QColor(0xcb, 0xd5, 0xe1);

    p.fillRect(rect(), outerBg);

    const QRectF rc = plotRect();
    p.fillRect(rc, plotBg);
    p.setPen(QPen(borderCol, 1.0));
    p.drawRect(rc);

    if (m_viewMode == SCOPE_VIEW_TIME) {
        paintTimeDomain(p, rc);
    } else if (m_viewMode == SCOPE_VIEW_FFT) {
        paintFftSpectrum(p, rc);
    } else {
        paintXyLissajous(p, rc);
    }
}

void ScopeWidget::paintTimeDomain(QPainter &p, const QRectF &rc)
{
    const QColor plotBg    = m_darkTheme ? QColor(0x09, 0x0e, 0x1a) : QColor(0xff, 0xff, 0xff);
    const QColor gridCol   = m_darkTheme ? QColor(0x1e, 0x29, 0x3b) : QColor(0xe2, 0xe8, 0xf0);
    const QColor midCol    = m_darkTheme ? QColor(0x33, 0x41, 0x55) : QColor(0x94, 0xa3, 0xb8);
    const QColor textCol   = m_darkTheme ? QColor(0xcb, 0xd5, 0xe1) : QColor(0x33, 0x41, 0x55);
    const QColor ch0Col    = m_darkTheme ? QColor(0x38, 0xbd, 0xf8) : QColor(0x25, 0x63, 0xeb);
    const QColor ch1Col    = m_darkTheme ? QColor(0xfb, 0x92, 0x3c) : QColor(0xea, 0x58, 0x0c);
    const QColor trigCol   = m_darkTheme ? QColor(0x4a, 0xde, 0x80) : QColor(0x16, 0xa3, 0x4a);

    /* Determine Y voltage bounds */
    float yMin = 0.0f;
    float yMax = 3.30f;
    if (m_autoScaleY && m_hasFrame) {
        float lo = 3.30f, hi = 0.0f;
        bool any = false;
        if (m_showCh0 && m_frame.stats0.valid) { lo = std::min(lo, m_frame.stats0.minV); hi = std::max(hi, m_frame.stats0.maxV); any = true; }
        if (m_showCh1 && m_frame.stats1.valid) { lo = std::min(lo, m_frame.stats1.minV); hi = std::max(hi, m_frame.stats1.maxV); any = true; }
        if (any) {
            const float span = std::max(0.20f, hi - lo);
            const float pad  = span * 0.14f;
            yMin = std::max(0.0f, lo - pad);
            yMax = std::min(3.40f, hi + pad);
            if (yMax - yMin < 0.15f) {
                yMin = std::max(0.0f, lo - 0.1f);
                yMax = std::min(3.40f, hi + 0.1f);
            }
        }
    }
    const float ySpan = std::max(0.05f, yMax - yMin);

    /* Determine triggered slice */
    const int n0 = m_frame.adc0Volts.size();
    const int n1 = m_frame.adc1Volts.size();
    const int totalSamples = std::max(n0, n1);
    int trigIdx = 0;
    int drawCount = totalSamples;

    if (m_hasFrame && totalSamples >= 16 && m_trigMode != SCOPE_TRIG_NONE) {
        const QVector<float> &trigVec = (m_trigSourceCh == 1 && !m_frame.adc1Volts.isEmpty())
                                            ? m_frame.adc1Volts
                                            : (!m_frame.adc0Volts.isEmpty() ? m_frame.adc0Volts : m_frame.adc1Volts);
        const int searchCap = std::max(8, static_cast<int>(trigVec.size()) / 2);
        trigIdx = findTriggerIndex(trigVec, searchCap);
        drawCount = std::max(16, totalSamples - searchCap);
        if (trigIdx + drawCount > totalSamples) {
            drawCount = totalSamples - trigIdx;
        }
    }

    const double rateHz = (m_frame.actualRateHz > 0U) ? static_cast<double>(m_frame.actualRateHz) : 10000.0;
    const double spanMs = (drawCount > 1) ? (static_cast<double>(drawCount - 1) * 1000.0 / rateHz) : 10.0;

    /* Draw Grid (8 vertical x 6 horizontal divisions) */
    const int hDivs = 6;
    const int vDivs = 8;
    QFont axisFont = font();
    axisFont.setPointSize(9);
    p.setFont(axisFont);

    for (int r = 0; r <= hDivs; ++r) {
        const double y = rc.top() + (rc.height() * r) / hDivs;
        p.setPen(QPen((r == hDivs / 2) ? midCol : gridCol, 1.0, (r == hDivs / 2) ? Qt::DashLine : Qt::SolidLine));
        p.drawLine(QPointF(rc.left(), y), QPointF(rc.right(), y));

        const float vLvl = yMax - (ySpan * static_cast<float>(r) / static_cast<float>(hDivs));
        p.setPen(textCol);
        p.drawText(QRectF(4.0, y - 8.0, rc.left() - 10.0, 16.0),
                   Qt::AlignRight | Qt::AlignVCenter,
                   QStringLiteral("%1 V").arg(static_cast<double>(vLvl), 0, 'f', 2));
    }

    for (int c = 0; c <= vDivs; ++c) {
        const double x = rc.left() + (rc.width() * c) / vDivs;
        p.setPen(QPen((c == vDivs / 2) ? midCol : gridCol, 1.0));
        p.drawLine(QPointF(x, rc.top()), QPointF(x, rc.bottom()));

        const double tMs = spanMs * static_cast<double>(c) / static_cast<double>(vDivs);
        QString tLbl = (spanMs < 2.0)
                           ? QStringLiteral("%1 us").arg(tMs * 1000.0, 0, 'f', 0)
                           : QStringLiteral("%1 ms").arg(tMs, 0, 'f', (spanMs < 20.0) ? 2 : 1);
        p.setPen(textCol);
        p.drawText(QRectF(x - 32.0, rc.bottom() + 4.0, 64.0, 18.0), Qt::AlignCenter, tLbl);
    }

    /* Trigger level line */
    if (m_trigMode != SCOPE_TRIG_NONE && m_trigLevelV >= yMin && m_trigLevelV <= yMax) {
        const double ty = rc.bottom() - ((static_cast<double>(m_trigLevelV) - yMin) / ySpan) * rc.height();
        p.setPen(QPen(trigCol, 1.2, Qt::DotLine));
        p.drawLine(QPointF(rc.left(), ty), QPointF(rc.right(), ty));

        /* Small trigger flag on left edge */
        p.setBrush(trigCol);
        p.setPen(Qt::NoPen);
        QPolygonF tri;
        tri << QPointF(rc.left() - 1.0, ty)
            << QPointF(rc.left() - 9.0, ty - 5.0)
            << QPointF(rc.left() - 9.0, ty + 5.0);
        p.drawPolygon(tri);
    }

    /* Header bar above plot */
    QFont hdrFont = font();
    hdrFont.setPointSize(9);
    hdrFont.setBold(true);
    p.setFont(hdrFont);

    double lx = rc.left();
    if (m_showCh0) {
        p.setPen(ch0Col);
        p.drawText(QPointF(lx, 21.0), QStringLiteral("■ %1").arg(m_ch0Label));
        lx += 185.0;
    }
    if (m_showCh1) {
        p.setPen(ch1Col);
        p.drawText(QPointF(lx, 21.0), QStringLiteral("■ %1").arg(m_ch1Label));
    }

    QString rightInfo;
    if (m_hasFrame) {
        rightInfo = QStringLiteral("%1 pts @ %2 kHz/ch | Span: %3 ms | Trig: %4 %5V")
                        .arg(drawCount)
                        .arg(rateHz / 1000.0, 0, 'f', 2)
                        .arg(spanMs, 0, 'f', 2)
                        .arg(m_trigMode == SCOPE_TRIG_NONE
                                 ? QStringLiteral("OFF")
                                 : (m_trigMode == SCOPE_TRIG_RISING ? QStringLiteral("Rise") : QStringLiteral("Fall")))
                        .arg(static_cast<double>(m_trigLevelV), 0, 'f', 2);
    } else {
        rightInfo = QStringLiteral("Connect to board (e.g. 192.168.0.8) to view live ADC0/ADC1 waveforms");
    }
    hdrFont.setBold(false);
    p.setFont(hdrFont);
    p.setPen(textCol);
    p.drawText(QRectF(rc.left(), 6.0, rc.width(), 22.0), Qt::AlignRight | Qt::AlignVCenter, rightInfo);

    if (!m_hasFrame || drawCount < 2) {
        p.setPen(midCol);
        QFont emptyFont = font();
        emptyFont.setPointSize(12);
        p.setFont(emptyFont);
        p.drawText(rc, Qt::AlignCenter,
                   QStringLiteral("No live waveform yet — click Connect to start ADC0 / ADC1 capture"));
        return;
    }

    /* Draw waveforms clipped inside plotRect */
    p.save();
    p.setClipRect(rc);

    auto drawTrace = [&](const QVector<float> &vec, const QColor &col) {
        if (vec.size() < 2) return;
        const int start = std::min(trigIdx, std::max(0, static_cast<int>(vec.size()) - 2));
        const int count = std::min(drawCount, static_cast<int>(vec.size()) - start);
        if (count < 2) return;

        QPainterPath path;
        for (int i = 0; i < count; ++i) {
            const double x = rc.left() + (rc.width() * i) / (count - 1);
            const double norm = (static_cast<double>(vec[start + i]) - yMin) / ySpan;
            const double y = rc.bottom() - norm * rc.height();
            if (i == 0) path.moveTo(x, y);
            else path.lineTo(x, y);
        }

        p.setPen(QPen(col, 2.0, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p.setBrush(Qt::NoBrush);
        p.drawPath(path);

        if (m_showDots) {
            p.setBrush(col);
            p.setPen(Qt::NoPen);
            for (int i = 0; i < count; ++i) {
                const double x = rc.left() + (rc.width() * i) / (count - 1);
                const double norm = (static_cast<double>(vec[start + i]) - yMin) / ySpan;
                const double y = rc.bottom() - norm * rc.height();
                p.drawEllipse(QPointF(x, y), 2.5, 2.5);
            }
        }
    };

    if (m_showCh0) drawTrace(m_frame.adc0Volts, ch0Col);
    if (m_showCh1) drawTrace(m_frame.adc1Volts, ch1Col);

    /* Interactive crosshair & sample readout */
    if (m_hoverActive && rc.contains(m_hoverPos)) {
        const QColor crossCol = m_darkTheme ? QColor(0x94, 0xa3, 0xb8, 160) : QColor(0x47, 0x55, 0x69, 150);
        p.setPen(QPen(crossCol, 1.0, Qt::DashLine));
        p.drawLine(QPointF(m_hoverPos.x(), rc.top()), QPointF(m_hoverPos.x(), rc.bottom()));
        p.drawLine(QPointF(rc.left(), m_hoverPos.y()), QPointF(rc.right(), m_hoverPos.y()));

        const double fracX = std::clamp((m_hoverPos.x() - rc.left()) / rc.width(), 0.0, 1.0);
        const int idxOff = static_cast<int>(std::round(fracX * (drawCount - 1)));
        const int sIdx   = trigIdx + idxOff;
        const double tMs = static_cast<double>(idxOff) * 1000.0 / rateHz;

        QString tip = QStringLiteral("t = %1 ms").arg(tMs, 0, 'f', 3);
        bool has0 = m_showCh0 && sIdx >= 0 && sIdx < m_frame.adc0Volts.size();
        bool has1 = m_showCh1 && sIdx >= 0 && sIdx < m_frame.adc1Volts.size();
        if (has0) {
            const float v0 = m_frame.adc0Volts[sIdx];
            tip += QStringLiteral("  |  ADC0: %1 V").arg(static_cast<double>(v0), 0, 'f', 3);
            const double y0 = rc.bottom() - ((static_cast<double>(v0) - yMin) / ySpan) * rc.height();
            p.setBrush(ch0Col);
            p.setPen(QPen(plotBg, 1.5));
            p.drawEllipse(QPointF(m_hoverPos.x(), y0), 4.5, 4.5);
        }
        if (has1) {
            const float v1 = m_frame.adc1Volts[sIdx];
            tip += QStringLiteral("  |  ADC1: %1 V").arg(static_cast<double>(v1), 0, 'f', 3);
            const double y1 = rc.bottom() - ((static_cast<double>(v1) - yMin) / ySpan) * rc.height();
            p.setBrush(ch1Col);
            p.setPen(QPen(plotBg, 1.5));
            p.drawEllipse(QPointF(m_hoverPos.x(), y1), 4.5, 4.5);
        }
        if (has0 && has1) {
            tip += QStringLiteral("  |  dV: %1 V").arg(static_cast<double>(m_frame.adc0Volts[sIdx] - m_frame.adc1Volts[sIdx]), 0, 'f', 3);
        }

        QFont tipFont = font();
        tipFont.setPointSize(9);
        tipFont.setBold(true);
        p.setFont(tipFont);
        const QRectF textBox = p.fontMetrics().boundingRect(tip).adjusted(-8, -4, 8, 4);
        double bx = m_hoverPos.x() + 12.0;
        double by = m_hoverPos.y() - textBox.height() - 10.0;
        if (bx + textBox.width() > rc.right() - 6.0) bx = m_hoverPos.x() - textBox.width() - 12.0;
        if (by < rc.top() + 4.0) by = m_hoverPos.y() + 12.0;

        const QRectF pill(bx, by, textBox.width(), textBox.height());
        p.setBrush(m_darkTheme ? QColor(0x1e, 0x29, 0x3b, 235) : QColor(0xff, 0xff, 0xff, 240));
        p.setPen(QPen(m_darkTheme ? QColor(0x47, 0x55, 0x69) : QColor(0x94, 0xa3, 0xb8), 1.0));
        p.drawRoundedRect(pill, 4.0, 4.0);
        p.setPen(m_darkTheme ? QColor(0xf8, 0xfa, 0xfc) : QColor(0x0f, 0x17, 0x2a));
        p.drawText(pill, Qt::AlignCenter, tip);
    }

    p.restore();
}

void ScopeWidget::paintFftSpectrum(QPainter &p, const QRectF &rc)
{
    const QColor gridCol = m_darkTheme ? QColor(0x1e, 0x29, 0x3b) : QColor(0xe2, 0xe8, 0xf0);
    const QColor textCol = m_darkTheme ? QColor(0xcb, 0xd5, 0xe1) : QColor(0x33, 0x41, 0x55);
    const QColor ch0Col  = m_darkTheme ? QColor(0x38, 0xbd, 0xf8) : QColor(0x25, 0x63, 0xeb);
    const QColor ch1Col  = m_darkTheme ? QColor(0xfb, 0x92, 0x3c) : QColor(0xea, 0x58, 0x0c);

    const float dbMin = -80.0f;
    const float dbMax =  10.0f;
    const float dbSpan = dbMax - dbMin;

    QVector<float> f0, db0, f1, db1;
    float peak0 = 0.0f, peak1 = 0.0f;
    if (m_hasFrame && m_frame.actualRateHz > 0U) {
        if (m_showCh0 && !m_frame.adc0Volts.isEmpty()) {
            computeSpectrumFFT(m_frame.adc0Volts, m_frame.actualRateHz, f0, db0, peak0);
        }
        if (m_showCh1 && !m_frame.adc1Volts.isEmpty()) {
            computeSpectrumFFT(m_frame.adc1Volts, m_frame.actualRateHz, f1, db1, peak1);
        }
    }

    const double nyquistHz = (m_frame.actualRateHz > 0U) ? (0.5 * static_cast<double>(m_frame.actualRateHz)) : 5000.0;

    QFont axisFont = font();
    axisFont.setPointSize(9);
    p.setFont(axisFont);

    const int hDivs = 6;
    const int vDivs = 8;
    for (int r = 0; r <= hDivs; ++r) {
        const double y = rc.top() + (rc.height() * r) / hDivs;
        p.setPen(QPen(gridCol, 1.0));
        p.drawLine(QPointF(rc.left(), y), QPointF(rc.right(), y));
        const float dbLvl = dbMax - dbSpan * static_cast<float>(r) / static_cast<float>(hDivs);
        p.setPen(textCol);
        p.drawText(QRectF(4.0, y - 8.0, rc.left() - 10.0, 16.0),
                   Qt::AlignRight | Qt::AlignVCenter,
                   QStringLiteral("%1 dB").arg(static_cast<int>(std::round(dbLvl))));
    }
    for (int c = 0; c <= vDivs; ++c) {
        const double x = rc.left() + (rc.width() * c) / vDivs;
        p.setPen(QPen(gridCol, 1.0));
        p.drawLine(QPointF(x, rc.top()), QPointF(x, rc.bottom()));
        const double fHz = nyquistHz * static_cast<double>(c) / static_cast<double>(vDivs);
        QString fLbl = (fHz >= 1000.0)
                           ? QStringLiteral("%1 kHz").arg(fHz / 1000.0, 0, 'f', 2)
                           : QStringLiteral("%1 Hz").arg(fHz, 0, 'f', 0);
        p.setPen(textCol);
        p.drawText(QRectF(x - 32.0, rc.bottom() + 4.0, 64.0, 18.0), Qt::AlignCenter, fLbl);
    }

    /* Header legend */
    QFont hdrFont = font();
    hdrFont.setPointSize(9);
    hdrFont.setBold(true);
    p.setFont(hdrFont);
    QString title = QStringLiteral("FFT Spectrum (Hann Window, AC-Coupled dBV)  |  ");
    if (peak0 > 0.0f) title += QStringLiteral("ADC0 Peak: %1 Hz   ").arg(static_cast<double>(peak0), 0, 'f', 1);
    if (peak1 > 0.0f) title += QStringLiteral("ADC1 Peak: %1 Hz").arg(static_cast<double>(peak1), 0, 'f', 1);
    p.setPen(textCol);
    p.drawText(QRectF(rc.left(), 6.0, rc.width(), 22.0), Qt::AlignLeft | Qt::AlignVCenter, title);

    if (f0.isEmpty() && f1.isEmpty()) {
        p.setPen(textCol);
        p.drawText(rc, Qt::AlignCenter, QStringLiteral("Waiting for ADC burst samples for FFT spectrum..."));
        return;
    }

    p.save();
    p.setClipRect(rc);

    auto drawSpec = [&](const QVector<float> &freqs, const QVector<float> &dbs, const QColor &col, float peakHz) {
        if (freqs.size() < 2) return;
        QPainterPath linePath;
        QPainterPath fillPath;
        for (int i = 1; i < freqs.size(); ++i) {
            const double x = rc.left() + (static_cast<double>(freqs[i]) / nyquistHz) * rc.width();
            const double norm = std::clamp((static_cast<double>(dbs[i]) - dbMin) / dbSpan, 0.0, 1.0);
            const double y = rc.bottom() - norm * rc.height();
            if (i == 1) {
                linePath.moveTo(x, y);
                fillPath.moveTo(x, rc.bottom());
                fillPath.lineTo(x, y);
            } else {
                linePath.lineTo(x, y);
                fillPath.lineTo(x, y);
            }
        }
        fillPath.lineTo(rc.right(), rc.bottom());
        fillPath.closeSubpath();

        QColor fillCol = col;
        fillCol.setAlpha(m_darkTheme ? 42 : 30);
        p.fillPath(fillPath, fillCol);
        p.setPen(QPen(col, 2.0));
        p.drawPath(linePath);

        /* Peak frequency indicator */
        if (peakHz > 0.0f && peakHz <= nyquistHz) {
            const double px = rc.left() + (static_cast<double>(peakHz) / nyquistHz) * rc.width();
            p.setPen(QPen(col, 1.2, Qt::DashLine));
            p.drawLine(QPointF(px, rc.top()), QPointF(px, rc.bottom()));
        }
    };

    if (!f0.isEmpty()) drawSpec(f0, db0, ch0Col, peak0);
    if (!f1.isEmpty()) drawSpec(f1, db1, ch1Col, peak1);

    if (m_hoverActive && rc.contains(m_hoverPos)) {
        const double fHz = std::clamp((m_hoverPos.x() - rc.left()) / rc.width(), 0.0, 1.0) * nyquistHz;
        const double dbVal = dbMax - std::clamp((m_hoverPos.y() - rc.top()) / rc.height(), 0.0, 1.0) * dbSpan;
        p.setPen(QPen(textCol, 1.0, Qt::DashLine));
        p.drawLine(QPointF(m_hoverPos.x(), rc.top()), QPointF(m_hoverPos.x(), rc.bottom()));
        p.drawLine(QPointF(rc.left(), m_hoverPos.y()), QPointF(rc.right(), m_hoverPos.y()));

        QString tip = QStringLiteral("f = %1 Hz  |  %2 dBV").arg(fHz, 0, 'f', 1).arg(dbVal, 0, 'f', 1);
        const QRectF tb = p.fontMetrics().boundingRect(tip).adjusted(-8, -4, 8, 4);
        double bx = std::min(m_hoverPos.x() + 10.0, rc.right() - tb.width() - 6.0);
        double by = std::max(rc.top() + 6.0, m_hoverPos.y() - tb.height() - 10.0);
        const QRectF pill(bx, by, tb.width(), tb.height());
        p.setBrush(m_darkTheme ? QColor(0x1e, 0x29, 0x3b, 235) : QColor(0xff, 0xff, 0xff, 240));
        p.setPen(QPen(textCol, 1.0));
        p.drawRoundedRect(pill, 4.0, 4.0);
        p.drawText(pill, Qt::AlignCenter, tip);
    }

    p.restore();
}

void ScopeWidget::paintXyLissajous(QPainter &p, const QRectF &rc)
{
    const QColor gridCol  = m_darkTheme ? QColor(0x1e, 0x29, 0x3b) : QColor(0xe2, 0xe8, 0xf0);
    const QColor midCol   = m_darkTheme ? QColor(0x33, 0x41, 0x55) : QColor(0x94, 0xa3, 0xb8);
    const QColor textCol  = m_darkTheme ? QColor(0xcb, 0xd5, 0xe1) : QColor(0x33, 0x41, 0x55);
    const QColor traceCol = m_darkTheme ? QColor(0x22, 0xd3, 0xee) : QColor(0x7c, 0x3a, 0xed);

    /* Centered square viewport inside rc for true 1:1 Lissajous aspect ratio */
    const double side = std::min(rc.width(), rc.height());
    const QRectF sq(rc.center().x() - side * 0.5, rc.center().y() - side * 0.5, side, side);

    QFont axisFont = font();
    axisFont.setPointSize(9);
    p.setFont(axisFont);

    const int divs = 6;
    for (int i = 0; i <= divs; ++i) {
        const double frac = static_cast<double>(i) / static_cast<double>(divs);
        const double x = sq.left() + side * frac;
        const double y = sq.top() + side * frac;
        const bool mid = (i == divs / 2);
        p.setPen(QPen(mid ? midCol : gridCol, 1.0, mid ? Qt::DashLine : Qt::SolidLine));
        p.drawLine(QPointF(x, sq.top()), QPointF(x, sq.bottom()));
        p.drawLine(QPointF(sq.left(), y), QPointF(sq.right(), y));

        const double vY = 3.3 * (1.0 - frac);
        const double vX = 3.3 * frac;
        p.setPen(textCol);
        p.drawText(QRectF(sq.left() - 50.0, y - 8.0, 44.0, 16.0),
                   Qt::AlignRight | Qt::AlignVCenter, QStringLiteral("%1V").arg(vY, 0, 'f', 2));
        p.drawText(QRectF(x - 24.0, sq.bottom() + 4.0, 48.0, 16.0),
                   Qt::AlignCenter, QStringLiteral("%1V").arg(vX, 0, 'f', 2));
    }

    p.setPen(QPen(midCol, 1.2));
    p.drawRect(sq);

    QFont hdrFont = font();
    hdrFont.setPointSize(9);
    hdrFont.setBold(true);
    p.setFont(hdrFont);
    p.setPen(textCol);
    p.drawText(QRectF(rc.left(), 6.0, rc.width(), 22.0), Qt::AlignCenter,
               QStringLiteral("X-Y Lissajous Mode — X: %1  vs  Y: %2").arg(m_ch0Label, m_ch1Label));

    const int n = std::min(m_frame.adc0Volts.size(), m_frame.adc1Volts.size());
    if (!m_hasFrame || n < 2) {
        p.setPen(midCol);
        p.drawText(sq, Qt::AlignCenter,
                   QStringLiteral("X-Y Mode requires Dual Capture (ADC0 + ADC1)"));
        return;
    }

    p.save();
    p.setClipRect(sq);

    QPainterPath path;
    double prevVx = 0.0, prevVy = 0.0;
    for (int i = 0; i < n; ++i) {
        const double vx = static_cast<double>(m_frame.adc0Volts[i]);
        const double vy = static_cast<double>(m_frame.adc1Volts[i]);
        const double nx = std::clamp(vx / 3.3, 0.0, 1.0);
        const double ny = std::clamp(vy / 3.3, 0.0, 1.0);
        const double x  = sq.left() + nx * side;
        const double y  = sq.bottom() - ny * side;
        /* Avoid drawing a spurious chord across the screen if an RTOS preemption skipped phase */
        const bool jumpGap = (i > 0) && (std::hypot(vx - prevVx, vy - prevVy) > 0.85);
        if (i == 0 || jumpGap) path.moveTo(x, y);
        else path.lineTo(x, y);
        prevVx = vx;
        prevVy = vy;
    }

    p.setPen(QPen(traceCol, 2.0, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    p.drawPath(path);

    if (m_showDots) {
        p.setBrush(traceCol);
        p.setPen(Qt::NoPen);
        for (int i = 0; i < n; ++i) {
            const double nx = std::clamp(static_cast<double>(m_frame.adc0Volts[i]) / 3.3, 0.0, 1.0);
            const double ny = std::clamp(static_cast<double>(m_frame.adc1Volts[i]) / 3.3, 0.0, 1.0);
            p.drawEllipse(QPointF(sq.left() + nx * side, sq.bottom() - ny * side), 2.3, 2.3);
        }
    }

    p.restore();
}
