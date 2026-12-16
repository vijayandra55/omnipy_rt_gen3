#ifndef BOARD_VISUALIZER_HPP
#define BOARD_VISUALIZER_HPP

#include "dance_worker.hpp"

#include <QRectF>
#include <QWidget>

class BoardVisualizerWidget : public QWidget
{
    Q_OBJECT

public:
    explicit BoardVisualizerWidget(QWidget *parent = nullptr);

    void setBoardState(const BoardIoState &state);
    void setConnected(bool connected);
    void setDarkTheme(bool dark);

signals:
    void ledClicked(int ledIndex);
    void relayClicked();
    void buzzerClicked();

protected:
    void paintEvent(QPaintEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void leaveEvent(QEvent *event) override;

private:
    void computeHitRects();

    BoardIoState m_state;
    bool         m_connected = false;
    bool         m_dark      = false;
    int          m_hoverKind = 0; /* 0=none, 1=led, 2=relay, 3=buzzer */
    int          m_hoverIdx  = -1;

    QRectF       m_ledRects[6];
    QRectF       m_relayRect;
    QRectF       m_buzzerRect;
};

#endif /* BOARD_VISUALIZER_HPP */
