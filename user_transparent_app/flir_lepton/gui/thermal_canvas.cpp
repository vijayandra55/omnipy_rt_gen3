#include "thermal_canvas.hpp"

#include <QFontMetrics>
#include <QMouseEvent>
#include <QPainter>
#include <QPen>

#include <algorithm>
#include <cmath>

ThermalCanvas::ThermalCanvas(QWidget *parent)
    : QWidget(parent)
{
    setMinimumSize(480, 340);
    setMouseTracking(true);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
}

void ThermalCanvas::setFrame(const ThermalFramePacket &frame)
{
    m_frame = frame;
    rebuildImage();
    if (m_hasHover &&
        m_hoverPixel.x() >= 0 && m_hoverPixel.x() < m_frame.width &&
        m_hoverPixel.y() >= 0 && m_hoverPixel.y() < m_frame.height) {
        m_hoverTempC = m_frame.tempsC[m_hoverPixel.y() * m_frame.width + m_hoverPixel.x()];
        emit hoverTemperatureChanged(true, m_hoverPixel.x(), m_hoverPixel.y(), m_hoverTempC);
    }
    update();
}

void ThermalCanvas::setPalette(thermal_palette_t palette)
{
    m_palette = palette;
    if (hasFrame()) {
        rebuildImage();
        update();
    }
}

void ThermalCanvas::setSmoothScaling(bool smooth)
{
    m_smoothScaling = smooth;
    update();
}

void ThermalCanvas::setShowOverlays(bool show)
{
    m_showOverlays = show;
    update();
}

void ThermalCanvas::clearFrame()
{
    m_frame = ThermalFramePacket{};
    m_image = QImage();
    m_hasHover = false;
    emit hoverTemperatureChanged(false, 0, 0, 0.0f);
    update();
}

void ThermalCanvas::rebuildImage()
{
    if (m_frame.tempsC.size() < m_frame.width * m_frame.height) {
        m_image = QImage();
        return;
    }

    QImage img(m_frame.width, m_frame.height, QImage::Format_RGB888);
    const float tMin = m_frame.stats.min_c;
    const float tMax = m_frame.stats.max_c;

    for (int y = 0; y < m_frame.height; ++y) {
        uchar *line = img.scanLine(y);
        for (int x = 0; x < m_frame.width; ++x) {
            uint8_t r = 0, g = 0, b = 0;
            thermal_temp_to_rgb(m_frame.tempsC[y * m_frame.width + x],
                                tMin, tMax, m_palette, &r, &g, &b);
            line[3 * x + 0] = r;
            line[3 * x + 1] = g;
            line[3 * x + 2] = b;
        }
    }
    m_image = img;
}

QImage ThermalCanvas::renderExportImage(int scale) const
{
    if (m_image.isNull()) return QImage();
    const int s = std::max(1, scale);
    return m_image.scaled(m_image.width() * s,
                          m_image.height() * s,
                          Qt::IgnoreAspectRatio,
                          m_smoothScaling ? Qt::SmoothTransformation : Qt::FastTransformation);
}

QRect ThermalCanvas::computeImageRect() const
{
    const int margin = 12;
    const int barReserve = 78;
    const int availW = std::max(80, width() - margin * 2 - barReserve);
    const int availH = std::max(60, height() - margin * 2);

    const double imgAspect = (m_frame.height > 0)
                                 ? (static_cast<double>(m_frame.width) / static_cast<double>(m_frame.height))
                                 : (80.0 / 60.0);
    int drawW = availW;
    int drawH = static_cast<int>(std::lround(static_cast<double>(drawW) / imgAspect));
    if (drawH > availH) {
        drawH = availH;
        drawW = static_cast<int>(std::lround(static_cast<double>(drawH) * imgAspect));
    }

    const int x0 = margin + (availW - drawW) / 2;
    const int y0 = margin + (availH - drawH) / 2;
    return QRect(x0, y0, drawW, drawH);
}

void ThermalCanvas::paintEvent(QPaintEvent * /*event*/)
{
    QPainter p(this);
    p.fillRect(rect(), QColor(20, 24, 30));

    const QRect imgRect = computeImageRect();

    if (m_image.isNull()) {
        p.setPen(QPen(QColor(70, 80, 96), 1, Qt::DashLine));
        p.drawRect(imgRect);
        p.setPen(QColor(180, 192, 208));
        p.drawText(imgRect, Qt::AlignCenter,
                   QStringLiteral("OmniPy RT Gen3 — FLIR Lepton Live Thermal View\n\n"
                                  "Connect to an OmniPy board or Omnipy RT emulator\n"
                                  "to stream 80x60 thermal frames via STM32 I2C1 + SPI3."));
        return;
    }

    p.setRenderHint(QPainter::SmoothPixmapTransform, m_smoothScaling);
    p.drawImage(imgRect, m_image);

    p.setPen(QPen(QColor(95, 110, 130), 1));
    p.drawRect(imgRect);

    auto pixelToCanvas = [&](int px, int py) -> QPoint {
        const double fx = (static_cast<double>(px) + 0.5) / static_cast<double>(m_frame.width);
        const double fy = (static_cast<double>(py) + 0.5) / static_cast<double>(m_frame.height);
        return QPoint(imgRect.left() + static_cast<int>(std::lround(fx * imgRect.width())),
                      imgRect.top() + static_cast<int>(std::lround(fy * imgRect.height())));
    };

    if (m_showOverlays) {
        auto drawMarker = [&](const QPoint &pt, const QColor &col, const QString &label) {
            p.setRenderHint(QPainter::Antialiasing, true);
            p.setPen(QPen(QColor(0, 0, 0, 180), 3));
            p.drawLine(pt.x() - 7, pt.y(), pt.x() + 7, pt.y());
            p.drawLine(pt.x(), pt.y() - 7, pt.x(), pt.y() + 7);
            p.setPen(QPen(col, 1.5));
            p.drawLine(pt.x() - 7, pt.y(), pt.x() + 7, pt.y());
            p.drawLine(pt.x(), pt.y() - 7, pt.x(), pt.y() + 7);
            p.drawEllipse(pt, 4, 4);

            QFontMetrics fm(p.font());
            const QRect textBox = fm.boundingRect(label).adjusted(-4, -2, 4, 2);
            int lx = pt.x() + 10;
            int ly = pt.y() - textBox.height() / 2;
            if (lx + textBox.width() > imgRect.right() - 4) {
                lx = pt.x() - textBox.width() - 10;
            }
            ly = std::clamp(ly, imgRect.top() + 4, imgRect.bottom() - textBox.height() - 4);
            QRect bg(lx, ly, textBox.width(), textBox.height());
            p.fillRect(bg, QColor(0, 0, 0, 165));
            p.setPen(col);
            p.drawText(bg, Qt::AlignCenter, label);
        };

        /* Center reticle */
        const QPoint centerPt = pixelToCanvas(m_frame.width / 2, m_frame.height / 2);
        drawMarker(centerPt, QColor(245, 245, 245),
                   QStringLiteral("CTR %1 C").arg(m_frame.stats.center_c, 0, 'f', 1));

        /* Hotspot (MAX) */
        const QPoint maxPt = pixelToCanvas(m_frame.stats.max_x, m_frame.stats.max_y);
        drawMarker(maxPt, QColor(255, 95, 95),
                   QStringLiteral("MAX %1 C").arg(m_frame.stats.max_c, 0, 'f', 1));

        /* Coldspot (MIN) */
        const QPoint minPt = pixelToCanvas(m_frame.stats.min_x, m_frame.stats.min_y);
        drawMarker(minPt, QColor(95, 215, 255),
                   QStringLiteral("MIN %1 C").arg(m_frame.stats.min_c, 0, 'f', 1));
    }

    /* Draw interactive hover reticle */
    if (m_hasHover) {
        const QPoint hpt = pixelToCanvas(m_hoverPixel.x(), m_hoverPixel.y());
        p.setPen(QPen(QColor(255, 230, 80), 1.5));
        p.drawRect(hpt.x() - 5, hpt.y() - 5, 10, 10);
    }

    /* Draw vertical temperature colorbar on the right */
    const int barW = 18;
    const QRect barRect(imgRect.right() + 14, imgRect.top(), barW, imgRect.height());
    const float lo = (m_palette == THERMAL_PALETTE_CALIBRATED) ? 0.0f : m_frame.stats.min_c;
    const float hi = (m_palette == THERMAL_PALETTE_CALIBRATED) ? 102.3f : m_frame.stats.max_c;

    if (barRect.height() > 10) {
        QImage barImg(1, barRect.height(), QImage::Format_RGB888);
        for (int y = 0; y < barRect.height(); ++y) {
            const float frac = 1.0f - (static_cast<float>(y) / static_cast<float>(barRect.height() - 1));
            const float t = lo + frac * (hi - lo);
            uint8_t r = 0, g = 0, b = 0;
            thermal_temp_to_rgb(t, lo, hi, m_palette, &r, &g, &b);
            uchar *px = barImg.scanLine(y);
            px[0] = r; px[1] = g; px[2] = b;
        }
        p.drawImage(barRect, barImg);
        p.setPen(QColor(130, 145, 165));
        p.drawRect(barRect);

        p.setPen(QColor(220, 228, 238));
        const int tx = barRect.right() + 6;
        p.drawText(tx, barRect.top() + 12, QStringLiteral("%1 C").arg(hi, 0, 'f', 1));
        p.drawText(tx, barRect.center().y() + 4, QStringLiteral("%1 C").arg(0.5f * (lo + hi), 0, 'f', 1));
        p.drawText(tx, barRect.bottom() - 2, QStringLiteral("%1 C").arg(lo, 0, 'f', 1));
    }
}

void ThermalCanvas::mouseMoveEvent(QMouseEvent *event)
{
    if (!hasFrame()) {
        QWidget::mouseMoveEvent(event);
        return;
    }

#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
    const QPoint pos = event->position().toPoint();
#else
    const QPoint pos = event->pos();
#endif

    const QRect imgRect = computeImageRect();
    if (imgRect.contains(pos) && imgRect.width() > 0 && imgRect.height() > 0) {
        int px = ((pos.x() - imgRect.left()) * m_frame.width) / imgRect.width();
        int py = ((pos.y() - imgRect.top()) * m_frame.height) / imgRect.height();
        px = std::clamp(px, 0, m_frame.width - 1);
        py = std::clamp(py, 0, m_frame.height - 1);
        m_hasHover   = true;
        m_hoverPixel = QPoint(px, py);
        m_hoverTempC = m_frame.tempsC[py * m_frame.width + px];
        emit hoverTemperatureChanged(true, px, py, m_hoverTempC);
        update();
    } else if (m_hasHover) {
        m_hasHover = false;
        emit hoverTemperatureChanged(false, 0, 0, 0.0f);
        update();
    }
    QWidget::mouseMoveEvent(event);
}

void ThermalCanvas::leaveEvent(QEvent *event)
{
    if (m_hasHover) {
        m_hasHover = false;
        emit hoverTemperatureChanged(false, 0, 0, 0.0f);
        update();
    }
    QWidget::leaveEvent(event);
}
