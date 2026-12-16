#ifndef SCOPE_WIDGET_HPP
#define SCOPE_WIDGET_HPP

#include "siggen_worker.hpp"

#include <QPointF>
#include <QWidget>

enum ScopeViewMode {
    SCOPE_VIEW_TIME = 0,
    SCOPE_VIEW_FFT  = 1,
    SCOPE_VIEW_XY   = 2
};

enum ScopeTriggerMode {
    SCOPE_TRIG_RISING  = 0,
    SCOPE_TRIG_FALLING = 1,
    SCOPE_TRIG_NONE    = 2
};

class ScopeWidget : public QWidget
{
    Q_OBJECT

public:
    explicit ScopeWidget(QWidget *parent = nullptr);

    void setFrame(const ScopeCaptureFrame &frame);
    void clearFrame();

    void setDarkTheme(bool dark);
    void setViewMode(ScopeViewMode mode);
    void setShowChannel(int ch, bool show);
    void setAutoScaleY(bool autoY);
    void setShowSampleDots(bool showDots);
    void setTriggerSettings(ScopeTriggerMode mode, int sourceCh, float levelV);
    void setChannelLabels(const QString &ch0Label, const QString &ch1Label);

    ScopeViewMode viewMode() const { return m_viewMode; }

protected:
    void paintEvent(QPaintEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void leaveEvent(QEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;

signals:
    void triggerLevelDragged(float newLevelV);

private:
    QRectF plotRect() const;
    int    findTriggerIndex(const QVector<float> &src, int maxSearch) const;
    void   paintTimeDomain(QPainter &p, const QRectF &rc);
    void   paintFftSpectrum(QPainter &p, const QRectF &rc);
    void   paintXyLissajous(QPainter &p, const QRectF &rc);

    ScopeCaptureFrame m_frame;
    bool              m_hasFrame      = false;
    bool              m_darkTheme     = false;
    ScopeViewMode     m_viewMode      = SCOPE_VIEW_TIME;
    bool              m_showCh0       = true;
    bool              m_showCh1       = true;
    bool              m_autoScaleY    = false;
    bool              m_showDots      = false;
    ScopeTriggerMode  m_trigMode      = SCOPE_TRIG_RISING;
    int               m_trigSourceCh  = 0;
    float             m_trigLevelV    = 1.65f;
    QString           m_ch0Label      = QStringLiteral("ADC0 (PC0 <- DAC0)");
    QString           m_ch1Label      = QStringLiteral("ADC1 (PC1 <- DAC1)");

    bool              m_hoverActive   = false;
    QPointF           m_hoverPos;
};

#endif /* SCOPE_WIDGET_HPP */
