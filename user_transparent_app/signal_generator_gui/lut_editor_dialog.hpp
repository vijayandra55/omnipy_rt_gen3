#ifndef LUT_EDITOR_DIALOG_HPP
#define LUT_EDITOR_DIALOG_HPP

#include <QDialog>
#include <QVector>
#include <cstdint>

class QLabel;

class LutCanvasWidget : public QWidget
{
    Q_OBJECT

public:
    explicit LutCanvasWidget(const QVector<uint16_t> &lut, bool dark, QWidget *parent = nullptr);

    const QVector<uint16_t> &lut() const { return m_lut; }
    void setLut(const QVector<uint16_t> &lut);

signals:
    void lutChanged();

protected:
    void paintEvent(QPaintEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;

private:
    QRectF plotRect() const;
    void   applyPoint(const QPointF &pt);

    QVector<uint16_t> m_lut;
    bool              m_dark    = false;
    bool              m_drawing = false;
    int               m_lastIdx = -1;
    uint16_t          m_lastRaw = 2048;
};

class LutEditorDialog : public QDialog
{
    Q_OBJECT

public:
    explicit LutEditorDialog(const QVector<uint16_t> &initialLut,
                             bool darkTheme,
                             const QString &channelTitle,
                             QWidget *parent = nullptr);

    QVector<uint16_t> lutSamples() const;

private slots:
    void onApplyPreset(const QString &presetKey);
    void onSmoothLut();
    void onInvertLut();
    void onNormalizeLut();
    void onLoadCsv();
    void onSaveCsv();
    void onLutStatsChanged();

private:
    LutCanvasWidget *m_canvas   = nullptr;
    QLabel          *m_statsLbl = nullptr;
    bool             m_darkTheme = false;
};

#endif /* LUT_EDITOR_DIALOG_HPP */
