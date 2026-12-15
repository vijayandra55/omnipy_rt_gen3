#ifndef OMNI_FLIR_THERMAL_CANVAS_HPP
#define OMNI_FLIR_THERMAL_CANVAS_HPP

#include "thermal_worker.hpp"

#include <QImage>
#include <QPoint>
#include <QRect>
#include <QWidget>

class ThermalCanvas : public QWidget {
    Q_OBJECT
public:
    explicit ThermalCanvas(QWidget *parent = nullptr);

    void setFrame(const ThermalFramePacket &frame);
    void setPalette(thermal_palette_t palette);
    void setSmoothScaling(bool smooth);
    void setShowOverlays(bool show);
    void clearFrame();

    bool   hasFrame() const { return !m_frame.tempsC.isEmpty(); }
    QImage renderExportImage(int scale = 6) const;

signals:
    void hoverTemperatureChanged(bool valid, int px, int py, float tempC);

protected:
    void paintEvent(QPaintEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void leaveEvent(QEvent *event) override;

private:
    void rebuildImage();
    QRect computeImageRect() const;

    ThermalFramePacket m_frame;
    QImage             m_image;
    thermal_palette_t  m_palette       = THERMAL_PALETTE_CALIBRATED;
    bool               m_smoothScaling = true;
    bool               m_showOverlays  = true;
    bool               m_hasHover      = false;
    QPoint             m_hoverPixel;
    float              m_hoverTempC    = 0.0f;
};

#endif /* OMNI_FLIR_THERMAL_CANVAS_HPP */
