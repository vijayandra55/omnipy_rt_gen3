#include "lut_editor_dialog.hpp"
#include "siggen_worker.hpp"

#include <QDialogButtonBox>
#include <QFile>
#include <QFileDialog>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QTextStream>
#include <QVBoxLayout>
#include <algorithm>
#include <cmath>

LutCanvasWidget::LutCanvasWidget(const QVector<uint16_t> &lut, bool dark, QWidget *parent)
    : QWidget(parent)
    , m_lut(lut)
    , m_dark(dark)
{
    if (m_lut.size() != 256) {
        m_lut = generateLutPreset(QStringLiteral("harmonic"), 256);
    }
    setMinimumSize(620, 260);
    setMouseTracking(true);
}

void LutCanvasWidget::setLut(const QVector<uint16_t> &lut)
{
    m_lut = lut;
    if (m_lut.size() < 2) m_lut = generateLutPreset(QStringLiteral("harmonic"), 256);
    update();
    emit lutChanged();
}

void LutCanvasWidget::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);

    const QColor bg     = m_dark ? QColor(0x09, 0x0e, 0x1a) : QColor(0xff, 0xff, 0xff);
    const QColor grid   = m_dark ? QColor(0x1e, 0x29, 0x3b) : QColor(0xe2, 0xe8, 0xf0);
    const QColor border = m_dark ? QColor(0x33, 0x41, 0x55) : QColor(0x94, 0xa3, 0xb8);
    const QColor text   = m_dark ? QColor(0xcb, 0xd5, 0xe1) : QColor(0x33, 0x41, 0x55);
    const QColor trace  = m_dark ? QColor(0x38, 0xbd, 0xf8) : QColor(0x25, 0x63, 0xeb);

    p.fillRect(rect(), m_dark ? QColor(0x0f, 0x17, 0x2a) : QColor(0xf8, 0xfa, 0xfc));
    const QRectF rc = plotRect();
    p.fillRect(rc, bg);

    for (int r = 0; r <= 4; ++r) {
        const double y = rc.top() + rc.height() * r / 4.0;
        p.setPen(QPen(grid, 1.0));
        p.drawLine(QPointF(rc.left(), y), QPointF(rc.right(), y));
        const double v = 3.3 * (1.0 - r / 4.0);
        p.setPen(text);
        p.drawText(QRectF(4.0, y - 8.0, rc.left() - 8.0, 16.0),
                   Qt::AlignRight | Qt::AlignVCenter,
                   QStringLiteral("%1V").arg(v, 0, 'f', 2));
    }
    for (int c = 0; c <= 8; ++c) {
        const double x = rc.left() + rc.width() * c / 8.0;
        p.setPen(QPen(grid, 1.0));
        p.drawLine(QPointF(x, rc.top()), QPointF(x, rc.bottom()));
        p.setPen(text);
        p.drawText(QRectF(x - 18.0, rc.bottom() + 2.0, 36.0, 16.0),
                   Qt::AlignCenter, QString::number((c * (m_lut.size() - 1)) / 8));
    }

    p.setPen(QPen(border, 1.0));
    p.drawRect(rc);

    if (m_lut.size() >= 2) {
        QPainterPath path;
        for (int i = 0; i < m_lut.size(); ++i) {
            const double x = rc.left() + (rc.width() * i) / (m_lut.size() - 1);
            const double y = rc.bottom() - (static_cast<double>(m_lut[i]) / 4095.0) * rc.height();
            if (i == 0) path.moveTo(x, y);
            else path.lineTo(x, y);
        }
        p.setPen(QPen(trace, 2.2));
        p.drawPath(path);
    }
}

static inline QPointF lutMousePos(const QMouseEvent *e)
{
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
    return e->position();
#else
    return e->localPos();
#endif
}

void LutCanvasWidget::mousePressEvent(QMouseEvent *e)
{
    if (e->button() == Qt::LeftButton) {
        m_drawing = true;
        m_lastIdx = -1;
        applyPoint(lutMousePos(e));
    }
}

void LutCanvasWidget::mouseMoveEvent(QMouseEvent *e)
{
    if (m_drawing) {
        applyPoint(lutMousePos(e));
    }
}

void LutCanvasWidget::mouseReleaseEvent(QMouseEvent *e)
{
    if (e->button() == Qt::LeftButton) {
        m_drawing = false;
        m_lastIdx = -1;
    }
}

QRectF LutCanvasWidget::plotRect() const
{
    return QRectF(48.0, 12.0, std::max(40.0, width() - 62.0), std::max(40.0, height() - 36.0));
}

void LutCanvasWidget::applyPoint(const QPointF &pt)
{
    const QRectF rc = plotRect();
    const int n = m_lut.size();
    if (n < 2) return;

    const double fx = std::clamp((pt.x() - rc.left()) / rc.width(), 0.0, 1.0);
    const double fy = std::clamp((rc.bottom() - pt.y()) / rc.height(), 0.0, 1.0);
    const int idx = static_cast<int>(std::round(fx * (n - 1)));
    const uint16_t raw = static_cast<uint16_t>(std::round(fy * 4095.0));

    if (m_lastIdx >= 0 && m_lastIdx != idx) {
        const int step = (idx > m_lastIdx) ? 1 : -1;
        const int span = std::abs(idx - m_lastIdx);
        for (int k = 1; k <= span; ++k) {
            const int cur = m_lastIdx + k * step;
            const double t = static_cast<double>(k) / static_cast<double>(span);
            const double interp = static_cast<double>(m_lastRaw) * (1.0 - t) + static_cast<double>(raw) * t;
            m_lut[cur] = static_cast<uint16_t>(std::clamp(std::round(interp), 0.0, 4095.0));
        }
    } else {
        m_lut[idx] = raw;
    }
    m_lastIdx = idx;
    m_lastRaw = raw;
    update();
    emit lutChanged();
}

LutEditorDialog::LutEditorDialog(const QVector<uint16_t> &initialLut,
                                 bool darkTheme,
                                 const QString &channelTitle,
                                 QWidget *parent)
    : QDialog(parent)
    , m_darkTheme(darkTheme)
{
    setWindowTitle(QStringLiteral("Custom 256-Point Arbitrary Waveform (LUT) Editor — %1").arg(channelTitle));
    resize(740, 440);

    auto *lay = new QVBoxLayout(this);
    lay->setSpacing(8);

    auto *hint = new QLabel(
        QStringLiteral("Click and drag on the canvas to draw your custom 256-point 12-bit waveform (0.00 V .. 3.30 V), or load a preset / CSV:"),
        this);
    hint->setWordWrap(true);
    lay->addWidget(hint);

    m_canvas = new LutCanvasWidget(initialLut, darkTheme, this);
    lay->addWidget(m_canvas, 1);

    /* Preset buttons row */
    auto *presetRow = new QHBoxLayout();
    presetRow->addWidget(new QLabel(QStringLiteral("Presets:"), this));
    const QList<QPair<QString, QString>> presets = {
        { QStringLiteral("Harmonic"),  QStringLiteral("harmonic") },
        { QStringLiteral("Sinc"),      QStringLiteral("sinc") },
        { QStringLiteral("ECG"),       QStringLiteral("ecg") },
        { QStringLiteral("Exp Decay"), QStringLiteral("exp") },
        { QStringLiteral("AM Burst"),  QStringLiteral("am") },
        { QStringLiteral("Chirp"),     QStringLiteral("chirp") },
        { QStringLiteral("Gaussian"),  QStringLiteral("gaussian") },
        { QStringLiteral("Staircase"), QStringLiteral("staircase") }
    };
    for (const auto &pr : presets) {
        auto *btn = new QPushButton(pr.first, this);
        connect(btn, &QPushButton::clicked, this, [this, key = pr.second]() { onApplyPreset(key); });
        presetRow->addWidget(btn);
    }
    lay->addLayout(presetRow);

    /* Transform + CSV row */
    auto *toolRow = new QHBoxLayout();
    auto *smoothBtn = new QPushButton(QStringLiteral("Smooth"), this);
    auto *invBtn    = new QPushButton(QStringLiteral("Invert"), this);
    auto *normBtn   = new QPushButton(QStringLiteral("Normalize (0.2-3.1V)"), this);
    auto *loadBtn   = new QPushButton(QStringLiteral("Load CSV..."), this);
    auto *saveBtn   = new QPushButton(QStringLiteral("Save CSV..."), this);

    connect(smoothBtn, &QPushButton::clicked, this, &LutEditorDialog::onSmoothLut);
    connect(invBtn,    &QPushButton::clicked, this, &LutEditorDialog::onInvertLut);
    connect(normBtn,   &QPushButton::clicked, this, &LutEditorDialog::onNormalizeLut);
    connect(loadBtn,   &QPushButton::clicked, this, &LutEditorDialog::onLoadCsv);
    connect(saveBtn,   &QPushButton::clicked, this, &LutEditorDialog::onSaveCsv);

    toolRow->addWidget(smoothBtn);
    toolRow->addWidget(invBtn);
    toolRow->addWidget(normBtn);
    toolRow->addStretch(1);
    toolRow->addWidget(loadBtn);
    toolRow->addWidget(saveBtn);
    lay->addLayout(toolRow);

    m_statsLbl = new QLabel(this);
    lay->addWidget(m_statsLbl);

    auto *btns = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    connect(btns, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(btns, &QDialogButtonBox::rejected, this, &QDialog::reject);
    lay->addWidget(btns);

    connect(m_canvas, &LutCanvasWidget::lutChanged, this, &LutEditorDialog::onLutStatsChanged);
    onLutStatsChanged();
}

QVector<uint16_t> LutEditorDialog::lutSamples() const
{
    return m_canvas->lut();
}

void LutEditorDialog::onApplyPreset(const QString &presetKey)
{
    m_canvas->setLut(generateLutPreset(presetKey, 256));
}

void LutEditorDialog::onSmoothLut()
{
    const QVector<uint16_t> src = m_canvas->lut();
    const int n = src.size();
    if (n < 3) return;
    QVector<uint16_t> dst(n);
    for (int i = 0; i < n; ++i) {
        const int prev = (i - 1 + n) % n;
        const int next = (i + 1) % n;
        dst[i] = static_cast<uint16_t>((src[prev] + 2U * src[i] + src[next] + 2U) / 4U);
    }
    m_canvas->setLut(dst);
}

void LutEditorDialog::onInvertLut()
{
    QVector<uint16_t> lut = m_canvas->lut();
    for (uint16_t &v : lut) {
        v = static_cast<uint16_t>(4095U - std::min<uint16_t>(v, 4095U));
    }
    m_canvas->setLut(lut);
}

void LutEditorDialog::onNormalizeLut()
{
    QVector<uint16_t> lut = m_canvas->lut();
    if (lut.isEmpty()) return;
    uint16_t mn = 4095, mx = 0;
    for (uint16_t v : lut) { mn = std::min(mn, v); mx = std::max(mx, v); }
    if (mx <= mn) return;
    const uint16_t lo = omni_dac_volts_to_raw(0.20f);
    const uint16_t hi = omni_dac_volts_to_raw(3.10f);
    for (uint16_t &v : lut) {
        const double t = static_cast<double>(v - mn) / static_cast<double>(mx - mn);
        v = static_cast<uint16_t>(std::round(lo + t * (hi - lo)));
    }
    m_canvas->setLut(lut);
}

void LutEditorDialog::onLoadCsv()
{
    const QString path = QFileDialog::getOpenFileName(
        this, QStringLiteral("Load LUT Waveform (CSV/TXT)"), QString(),
        QStringLiteral("Waveform Files (*.csv *.txt);;All Files (*)"));
    if (path.isEmpty()) return;

    QFile f(path);
    if (!f.open(QIODevice::ReadOnly | QIODevice::Text)) {
        QMessageBox::warning(this, QStringLiteral("Open Failed"), f.errorString());
        return;
    }

    QVector<uint16_t> loaded;
    QTextStream ts(&f);
    while (!ts.atEnd() && loaded.size() < 256) {
        QString line = ts.readLine().trimmed();
        if (line.isEmpty() || line.startsWith(QLatin1Char('#'))) continue;
        /* Accept either single value per line or last comma-separated numeric column */
        const QStringList cols = line.split(QLatin1Char(','));
        bool ok = false;
        double val = cols.last().trimmed().toDouble(&ok);
        if (!ok) {
            val = cols.first().trimmed().toDouble(&ok);
        }
        if (!ok) continue;

        if (val <= 3.35 && (cols.last().contains(QLatin1Char('.')) || val <= 3.30)) {
            loaded.push_back(omni_dac_volts_to_raw(static_cast<float>(val)));
        } else {
            loaded.push_back(static_cast<uint16_t>(std::clamp(std::round(val), 0.0, 4095.0)));
        }
    }
    f.close();

    if (loaded.size() < 2) {
        QMessageBox::warning(this, QStringLiteral("Invalid LUT"),
                             QStringLiteral("Could not parse at least 2 numeric samples from %1").arg(path));
        return;
    }
    m_canvas->setLut(loaded);
}

void LutEditorDialog::onSaveCsv()
{
    const QString path = QFileDialog::getSaveFileName(
        this, QStringLiteral("Save LUT Waveform CSV"), QStringLiteral("custom_lut.csv"),
        QStringLiteral("CSV Files (*.csv);;All Files (*)"));
    if (path.isEmpty()) return;

    QFile f(path);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Text)) {
        QMessageBox::warning(this, QStringLiteral("Save Failed"), f.errorString());
        return;
    }
    QTextStream ts(&f);
    ts << "# OmniPy 12-bit DAC Custom LUT (index,raw_12bit,volts)\n";
    const QVector<uint16_t> &lut = m_canvas->lut();
    for (int i = 0; i < lut.size(); ++i) {
        ts << i << ',' << lut[i] << ',' << QString::number(omni_dac_raw_to_volts(lut[i]), 'f', 4) << '\n';
    }
    f.close();
}

void LutEditorDialog::onLutStatsChanged()
{
    const QVector<uint16_t> &lut = m_canvas->lut();
    if (lut.isEmpty()) return;
    uint16_t mn = 4095, mx = 0;
    double sum = 0.0;
    for (uint16_t v : lut) {
        mn = std::min(mn, v);
        mx = std::max(mx, v);
        sum += omni_dac_raw_to_volts(v);
    }
    const float vmin = omni_dac_raw_to_volts(mn);
    const float vmax = omni_dac_raw_to_volts(mx);
    const double mean = sum / lut.size();
    m_statsLbl->setText(QStringLiteral("Points: %1  |  Min: %2 V (%3)  |  Max: %4 V (%5)  |  Vpp: %6 V  |  Mean: %7 V")
                            .arg(lut.size())
                            .arg(static_cast<double>(vmin), 0, 'f', 3).arg(mn)
                            .arg(static_cast<double>(vmax), 0, 'f', 3).arg(mx)
                            .arg(static_cast<double>(vmax - vmin), 0, 'f', 3)
                            .arg(mean, 0, 'f', 3));
}
