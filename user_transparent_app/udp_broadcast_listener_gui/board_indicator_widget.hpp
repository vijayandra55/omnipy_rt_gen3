#ifndef BOARD_INDICATOR_WIDGET_HPP
#define BOARD_INDICATOR_WIDGET_HPP

#include <QRectF>
#include <QString>
#include <QWidget>
#include <cstdint>

class BoardIndicatorWidget : public QWidget
{
    Q_OBJECT

public:
    explicit BoardIndicatorWidget(QWidget *parent = nullptr);

    void setBoardState(const QString &boardIp, uint8_t ledMask, bool relayClosed, bool reachable, bool busy);
    void setDarkTheme(bool dark);

signals:
    void ledClicked(int ledIndex);
    void relayClicked();

protected:
    void paintEvent(QPaintEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void leaveEvent(QEvent *event) override;

private:
    void computeHitRects();

    QString m_boardIp;
    uint8_t m_ledMask     = 0;
    bool    m_relayClosed = false;
    bool    m_reachable   = false;
    bool    m_busy        = false;
    bool    m_dark        = false;

    int     m_hoverKind   = 0; /* 0 = none, 1 = LED, 2 = Relay K1 */
    int     m_hoverIdx    = -1;

    QRectF  m_ledPanelRect;
    QRectF  m_ledHitRects[6];
    QRectF  m_relayRect;
};

#endif /* BOARD_INDICATOR_WIDGET_HPP */
