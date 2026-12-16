#if defined(_WIN32) || defined(WIN32)
  #ifndef _CRT_SECURE_NO_WARNINGS
    #define _CRT_SECURE_NO_WARNINGS
  #endif
  #ifndef WIN32_LEAN_AND_MEAN
    #define WIN32_LEAN_AND_MEAN
  #endif
  #ifndef NOMINMAX
    #define NOMINMAX
  #endif
#elif defined(__linux__) || defined(LINUX) || defined(__unix__) || defined(__APPLE__)
  /* POSIX / Linux */
#else
  #error "Unsupported platform: define WIN32 or LINUX"
#endif

#include "mainwindow.hpp"

#include <QAction>
#include <QActionGroup>
#include <QApplication>
#include <QCheckBox>
#include <QClipboard>
#include <QComboBox>
#include <QDateTime>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QDockWidget>
#include <QEvent>
#include <QFileDialog>
#include <QFileInfo>
#include <QFontDialog>
#include <QFormLayout>
#include <QFrame>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QKeyEvent>
#include <QKeySequence>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSettings>
#include <QSpinBox>
#include <QStatusBar>
#include <QStyle>
#include <QTimer>
#include <QToolBar>
#include <QVBoxLayout>
#include <QWidget>

#include <algorithm>
#include <cstring>

#if defined(_WIN32) || defined(WIN32)
  #include <windows.h>
#endif

namespace {

const QStringList &standardBaudRates()
{
    static const QStringList kBauds = {
        QStringLiteral("1200"),    QStringLiteral("2400"),    QStringLiteral("4800"),
        QStringLiteral("9600"),    QStringLiteral("19200"),   QStringLiteral("38400"),
        QStringLiteral("57600"),   QStringLiteral("115200"),  QStringLiteral("230400"),
        QStringLiteral("460800"),  QStringLiteral("921600"),  QStringLiteral("1000000"),
        QStringLiteral("2000000"), QStringLiteral("3000000"), QStringLiteral("6000000"),
        QStringLiteral("6300000")
    };
    return kBauds;
}

QString formatByteCount(uint64_t bytes)
{
    if (bytes >= 1024ULL * 1024ULL) {
        return QStringLiteral("%1 MB").arg(static_cast<double>(bytes) / (1024.0 * 1024.0), 0, 'f', 2);
    }
    if (bytes >= 1024ULL) {
        return QStringLiteral("%1 KB").arg(static_cast<double>(bytes) / 1024.0, 0, 'f', 1);
    }
    return QStringLiteral("%1 B").arg(bytes);
}

struct SerialPortEntry {
    QString label;
    QString path;
    bool    isOmniPy = false;
    bool    isFtdi   = false;
};

#if defined(__linux__) || defined(LINUX) || defined(__unix__) || defined(__APPLE__)
QString readSysfsFile(const QString &path)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly | QIODevice::Text)) return QString();
    return QString::fromLatin1(f.readAll()).trimmed();
}
#endif

QVector<SerialPortEntry> enumerateHostSerialPorts()
{
    QVector<SerialPortEntry> out;
#if defined(_WIN32) || defined(WIN32)
    QVector<int> comNums;
    QByteArray devBuf(65536, '\0');
    DWORD nChars = ::QueryDosDeviceA(nullptr, devBuf.data(), static_cast<DWORD>(devBuf.size()));
    if (nChars > 0) {
        const char *p = devBuf.constData();
        const char *end = p + nChars;
        while (p < end && *p != '\0') {
            const QString name = QString::fromLatin1(p);
            if (name.startsWith(QStringLiteral("COM"), Qt::CaseInsensitive)) {
                bool ok = false;
                int num = name.mid(3).toInt(&ok);
                if (ok && num > 0 && !comNums.contains(num)) {
                    comNums.append(num);
                }
            }
            p += std::strlen(p) + 1;
        }
    }
    std::sort(comNums.begin(), comNums.end());
    for (int num : comNums) {
        SerialPortEntry e;
        e.path  = QStringLiteral("COM%1").arg(num);
        e.label = e.path;
        out.append(e);
    }
#elif defined(__linux__) || defined(LINUX) || defined(__unix__) || defined(__APPLE__)
    QDir devDir(QStringLiteral("/dev"));
    const QStringList entries = devDir.entryList(
        { QStringLiteral("ttyUSB*"), QStringLiteral("ttyACM*") },
        QDir::System | QDir::Readable | QDir::Writable,
        QDir::Name);
    for (const QString &name : entries) {
        SerialPortEntry e;
        e.path = QStringLiteral("/dev/") + name;
        const QString sysDev = QStringLiteral("/sys/class/tty/%1/device").arg(name);
        const QString vid  = readSysfsFile(sysDev + QStringLiteral("/../idVendor")).toLower();
        const QString pid  = readSysfsFile(sysDev + QStringLiteral("/../idProduct")).toLower();
        const QString prod = readSysfsFile(sysDev + QStringLiteral("/../product"));
        e.isOmniPy = (vid == QStringLiteral("2429") && pid == QStringLiteral("0041"));
        e.isFtdi   = (vid == QStringLiteral("0403"));
        if (e.isOmniPy) {
            e.label = QStringLiteral("%1  [OmniPy USB-CDC]").arg(e.path);
        } else if (e.isFtdi) {
            e.label = QStringLiteral("%1  [FTDI %2]").arg(e.path, prod.isEmpty() ? QStringLiteral("USB-Serial/RS485") : prod);
        } else if (!prod.isEmpty()) {
            e.label = QStringLiteral("%1  [%2]").arg(e.path, prod);
        } else {
            e.label = e.path;
        }
        out.append(e);
    }
#endif
    return out;
}

} // namespace

MainWindow::MainWindow(QWidget *parent)
    : QMainWindow(parent)
    , m_worker(new SerialWorker(this))
    , m_repeatTimer(new QTimer(this))
    , m_clockTimer(new QTimer(this))
    , m_txLedTimer(new QTimer(this))
    , m_rxLedTimer(new QTimer(this))
{
    resize(1120, 720);

    omni_custom_ctx_init(&m_customCtx, OMNI_DECODER_USER_CUSTOM);
    buildUi();
    buildMacrosDock();
    buildMenus();
    buildToolBar();
    buildStatusBar();
    loadSettings();
    applyWindowStyle();
    loadDefaultMacros();

    m_clockTimer->setInterval(1000);
    m_txLedTimer->setSingleShot(true);
    m_txLedTimer->setInterval(160);
    m_rxLedTimer->setSingleShot(true);
    m_rxLedTimer->setInterval(160);

    connect(m_worker, &SerialWorker::connectedChanged, this, &MainWindow::onConnectedChanged);
    connect(m_worker, &SerialWorker::configApplied,    this, &MainWindow::onConfigApplied);
    connect(m_worker, &SerialWorker::rxReceived,       this, &MainWindow::onRxReceived);
    connect(m_worker, &SerialWorker::txSent,           this, &MainWindow::onTxSent);
    connect(m_worker, &SerialWorker::statusMessage,    this, &MainWindow::onStatusMessage);
    connect(m_worker, &SerialWorker::errorOccurred,    this, &MainWindow::onErrorOccurred);
    connect(m_worker, &SerialWorker::loopbackFinished, this, &MainWindow::onLoopbackFinished);

    connect(m_repeatTimer, &QTimer::timeout, this, &MainWindow::onRepeatTimeout);
    connect(m_clockTimer,  &QTimer::timeout, this, &MainWindow::onUpdateElapsedClock);
    connect(m_txLedTimer,  &QTimer::timeout, this, [this]() {
        const QString ledOff = m_darkAppTheme
            ? QStringLiteral("QLabel { background: #21262d; color: #6e7681; border: 1px solid #30363d; "
                             "border-radius: 3px; padding: 1px 6px; font-weight: bold; font-size: 8pt; }")
            : QStringLiteral("QLabel { background: #e2e8f0; color: #64748b; border: 1px solid #cbd5e1; "
                             "border-radius: 3px; padding: 1px 6px; font-weight: bold; font-size: 8pt; }");
        m_lblTxLed->setStyleSheet(ledOff);
    });
    connect(m_rxLedTimer,  &QTimer::timeout, this, [this]() {
        const QString ledOff = m_darkAppTheme
            ? QStringLiteral("QLabel { background: #21262d; color: #6e7681; border: 1px solid #30363d; "
                             "border-radius: 3px; padding: 1px 6px; font-weight: bold; font-size: 8pt; }")
            : QStringLiteral("QLabel { background: #e2e8f0; color: #64748b; border: 1px solid #cbd5e1; "
                             "border-radius: 3px; padding: 1px 6px; font-weight: bold; font-size: 8pt; }");
        m_lblRxLed->setStyleSheet(ledOff);
    });

    connect(m_terminal, &TerminalView::rawBytesTyped,      this, &MainWindow::onDirectBytesTyped);
    connect(m_terminal, &TerminalView::sendBreakRequested, this, &MainWindow::onSendBreakClicked);
    connect(m_terminal, &TerminalView::bellTriggered,      this, &MainWindow::onBellTriggered);

    syncMenuChecks();
    updateControlStates();
    updateByteCounters();
    updateStatusIndicators();
    updateWindowTitle();

    m_terminal->appendSystemMessage(
        QStringLiteral("OmniPy HyperTerminal ready. Click Connect (F5) or press Ctrl+P for Port Properties.\n"
                       "Type directly inside the terminal screen once connected (VT100/ANSI, ASCII, HEX, or HEX+ASCII)."));
}

MainWindow::~MainWindow()
{
    saveSettings();
    stopCapture();
    m_repeatTimer->stop();
    m_clockTimer->stop();
    m_worker->stopAndDisconnect();
}

void MainWindow::onToggleAppTheme()
{
    applyAppTheme(!m_darkAppTheme);
}

void MainWindow::applyAppTheme(bool dark)
{
    m_darkAppTheme = dark;
    /* Sync default terminal theme when switching between Light and Dark app modes */
    if (m_themeCombo && m_terminal) {
        const TerminalTheme cur = m_terminal->theme();
        if (dark && cur == TerminalTheme::ClassicWhite) {
            int idx = m_themeCombo->findData(static_cast<int>(TerminalTheme::ClassicDark));
            if (idx >= 0) m_themeCombo->setCurrentIndex(idx);
        } else if (!dark && cur == TerminalTheme::ClassicDark) {
            int idx = m_themeCombo->findData(static_cast<int>(TerminalTheme::ClassicWhite));
            if (idx >= 0) m_themeCombo->setCurrentIndex(idx);
        }
    }
    applyWindowStyle();
    saveSettings();
}

void MainWindow::applyWindowStyle()
{
    if (m_actToggleAppTheme) {
        m_actToggleAppTheme->setText(m_darkAppTheme ? QStringLiteral("Light Theme") : QStringLiteral("Dark Theme"));
        m_actToggleAppTheme->setIconText(m_darkAppTheme ? QStringLiteral("Light Theme") : QStringLiteral("Dark Theme"));
    }

    if (m_darkAppTheme) {
        setStyleSheet(QStringLiteral(
            "QMainWindow, QDialog { background: #111827; color: #e2e8f0; }"
            "QWidget { color: #e2e8f0; }"
            "QMenuBar { background: #0f172a; color: #e2e8f0; border-bottom: 1px solid #263449; }"
            "QMenuBar::item:selected { background: #1e3a8a; color: #ffffff; }"
            "QMenu { background: #1e293b; color: #e2e8f0; border: 1px solid #334155; }"
            "QMenu::item:selected { background: #2563eb; color: #ffffff; }"
            "QToolBar { background: #162033; spacing: 4px; padding: 3px 6px; border-bottom: 1px solid #263449; }"
            "QToolButton { background: transparent; color: #e2e8f0; border: 1px solid transparent; border-radius: 4px; padding: 3px 6px; }"
            "QToolButton:hover { background: #243550; border-color: #3b5377; }"
            "QToolButton:checked { background: #1d4ed8; color: #ffffff; border-color: #60a5fa; }"
            "QGroupBox { border: 1px solid #263449; border-radius: 5px; margin-top: 8px; padding-top: 6px; font-weight: bold; color: #93c5fd; background: #162033; }"
            "QGroupBox::title { subcontrol-origin: margin; left: 8px; padding: 0 4px; }"
            "QLineEdit, QComboBox, QSpinBox, QTableWidget, QListWidget { background: #0b1220; border: 1px solid #334155; border-radius: 4px; padding: 3px 6px; color: #f8fafc; }"
            "QComboBox QAbstractItemView { background: #0f172a; color: #f8fafc; selection-background-color: #2563eb; }"
            "QTableWidget { alternate-background-color: #131d31; gridline-color: #263449; }"
            "QHeaderView::section { background: #1e293b; color: #cbd5e1; padding: 4px; border: 1px solid #334155; font-weight: bold; }"
            "QPushButton { background: #1f304a; border: 1px solid #3b5377; border-radius: 4px; padding: 4px 10px; color: #f8fafc; font-weight: bold; }"
            "QPushButton:hover { background: #294061; }"
            "QPushButton:disabled { background: #1a2234; color: #64748b; border-color: #253042; }"
            "QTabWidget::pane { border: 1px solid #263449; background: #162033; }"
            "QTabBar::tab { background: #1e293b; color: #cbd5e1; padding: 5px 10px; border: 1px solid #263449; border-bottom: none; }"
            "QTabBar::tab:selected { background: #2563eb; color: #ffffff; font-weight: bold; }"
            "QDockWidget { color: #e2e8f0; }"
            "QDockWidget::title { background: #1e293b; color: #93c5fd; padding: 5px 8px; font-weight: bold; border-bottom: 1px solid #334155; }"
            "QStatusBar { background: #0f172a; color: #cbd5e1; border-top: 1px solid #263449; }"
            "QStatusBar::item { border: none; }"
        ));
    } else {
        setStyleSheet(QStringLiteral(
            "QMainWindow, QDialog { background: #f4f6f9; color: #0f172a; }"
            "QWidget { color: #0f172a; }"
            "QMenuBar { background: #ffffff; color: #0f172a; border-bottom: 1px solid #cbd5e1; }"
            "QMenuBar::item:selected { background: #dbeafe; color: #1e3a8a; }"
            "QMenu { background: #ffffff; color: #0f172a; border: 1px solid #cbd5e1; }"
            "QMenu::item:selected { background: #2563eb; color: #ffffff; }"
            "QToolBar { background: #ffffff; spacing: 4px; padding: 3px 6px; border-bottom: 1px solid #cbd5e1; }"
            "QToolButton { background: transparent; color: #0f172a; border: 1px solid transparent; border-radius: 4px; padding: 3px 6px; }"
            "QToolButton:hover { background: #e2e8f0; border-color: #94a3b8; }"
            "QToolButton:checked { background: #2563eb; color: #ffffff; border-color: #1d4ed8; }"
            "QGroupBox { border: 1px solid #cbd5e1; border-radius: 5px; margin-top: 8px; padding-top: 6px; font-weight: bold; color: #1d4ed8; background: #ffffff; }"
            "QGroupBox::title { subcontrol-origin: margin; left: 8px; padding: 0 4px; }"
            "QLineEdit, QComboBox, QSpinBox, QTableWidget, QListWidget { background: #ffffff; border: 1px solid #94a3b8; border-radius: 4px; padding: 3px 6px; color: #0f172a; }"
            "QComboBox QAbstractItemView { background: #ffffff; color: #0f172a; selection-background-color: #2563eb; selection-color: #ffffff; }"
            "QTableWidget { alternate-background-color: #f8fafc; gridline-color: #e2e8f0; }"
            "QHeaderView::section { background: #e2e8f0; color: #1e293b; padding: 4px; border: 1px solid #cbd5e1; font-weight: bold; }"
            "QPushButton { background: #e2e8f0; border: 1px solid #94a3b8; border-radius: 4px; padding: 4px 10px; color: #0f172a; font-weight: bold; }"
            "QPushButton:hover { background: #cbd5e1; }"
            "QPushButton:disabled { background: #f1f5f9; color: #94a3b8; border-color: #cbd5e1; }"
            "QTabWidget::pane { border: 1px solid #cbd5e1; background: #ffffff; }"
            "QTabBar::tab { background: #e2e8f0; color: #334155; padding: 5px 10px; border: 1px solid #cbd5e1; border-bottom: none; }"
            "QTabBar::tab:selected { background: #2563eb; color: #ffffff; font-weight: bold; }"
            "QDockWidget { color: #0f172a; }"
            "QDockWidget::title { background: #e2e8f0; color: #1e293b; padding: 5px 8px; font-weight: bold; border-bottom: 1px solid #cbd5e1; }"
            "QStatusBar { background: #e2e8f0; color: #334155; border-top: 1px solid #cbd5e1; }"
            "QStatusBar::item { border: none; }"
        ));
    }

    if (m_decodedBox) {
        if (m_darkAppTheme) {
            m_decodedBox->setStyleSheet(QStringLiteral(
                "QPlainTextEdit { background-color: #10161f; color: #a5d6ff; "
                "font-family: monospace; font-size: 9pt; border: 1px solid #30363d; }"));
        } else {
            m_decodedBox->setStyleSheet(QStringLiteral(
                "QPlainTextEdit { background-color: #ffffff; color: #0f172a; "
                "font-family: monospace; font-size: 9pt; border: 1px solid #94a3b8; }"));
        }
    }
    if (m_lblTxLed && m_lblRxLed) {
        const QString ledOff = m_darkAppTheme
            ? QStringLiteral("QLabel { background: #21262d; color: #6e7681; border: 1px solid #30363d; "
                             "border-radius: 3px; padding: 1px 6px; font-weight: bold; font-size: 8pt; }")
            : QStringLiteral("QLabel { background: #e2e8f0; color: #64748b; border: 1px solid #cbd5e1; "
                             "border-radius: 3px; padding: 1px 6px; font-weight: bold; font-size: 8pt; }");
        if (!m_txLedTimer || !m_txLedTimer->isActive()) m_lblTxLed->setStyleSheet(ledOff);
        if (!m_rxLedTimer || !m_rxLedTimer->isActive()) m_lblRxLed->setStyleSheet(ledOff);
    }
    if (m_lblModeBadge && m_lblEchoBadge && m_lblCapBadge) {
        updateStatusIndicators();
    }
}

void MainWindow::updateWindowTitle()
{
    const QString state = m_connected ? QStringLiteral("Connected") : QStringLiteral("Disconnected");
    QString titlePrefix = m_sessionName;
    if (titlePrefix.isEmpty() || titlePrefix == QStringLiteral("New Connection")) {
        const omni_term_port_cfg_t cfg = currentPortConfig();
        const QString uri = currentTargetUri();
        if (cfg.port == OMNI_TERM_PORT_LOCAL_SERIAL) {
            titlePrefix = QStringLiteral("PC/FTDI RS485 [%1]").arg(uri.isEmpty() ? QStringLiteral("Serial") : uri);
        } else if (cfg.port == OMNI_TERM_PORT_RS485_UART2) {
            titlePrefix = QStringLiteral("STM32 RS485 [%1]").arg(uri.isEmpty() ? QStringLiteral("USART2") : uri);
        } else {
            titlePrefix = QStringLiteral("STM32 UART1 [%1]").arg(uri.isEmpty() ? QStringLiteral("USART1") : uri);
        }
    }
    setWindowTitle(QStringLiteral("%1 — OmniPy HyperTerminal (%2)").arg(titlePrefix, state));
}

void MainWindow::buildMenus()
{
    /* ---- File Menu (Classic HyperTerminal) ---- */
    QMenu *fileMenu = menuBar()->addMenu(QStringLiteral("&File"));

    QAction *actNew = fileMenu->addAction(QStringLiteral("&New Connection..."));
    actNew->setShortcut(QKeySequence::New);
    connect(actNew, &QAction::triggered, this, [this]() { onOpenPortSetupDialog(true); });

    QAction *actOpen = fileMenu->addAction(QStringLiteral("&Open Session..."));
    actOpen->setShortcut(QKeySequence::Open);
    connect(actOpen, &QAction::triggered, this, &MainWindow::onOpenSessionClicked);

    QAction *actSave = fileMenu->addAction(QStringLiteral("&Save Session"));
    actSave->setShortcut(QKeySequence::Save);
    connect(actSave, &QAction::triggered, this, &MainWindow::onSaveSessionClicked);

    QAction *actSaveAs = fileMenu->addAction(QStringLiteral("Save Session &As..."));
    actSaveAs->setShortcut(QKeySequence::SaveAs);
    connect(actSaveAs, &QAction::triggered, this, &MainWindow::onSaveSessionAsClicked);

    fileMenu->addSeparator();
    m_actProperties = fileMenu->addAction(QStringLiteral("&Properties..."));
    m_actProperties->setShortcuts({ QKeySequence(QStringLiteral("Alt+Return")), QKeySequence(QStringLiteral("Ctrl+P")) });
    connect(m_actProperties, &QAction::triggered, this, [this]() { onOpenPortSetupDialog(false); });

    fileMenu->addSeparator();
    QAction *actExit = fileMenu->addAction(QStringLiteral("E&xit"));
    actExit->setShortcut(QKeySequence::Quit);
    connect(actExit, &QAction::triggered, this, &QWidget::close);

    /* ---- Edit Menu ---- */
    QMenu *editMenu = menuBar()->addMenu(QStringLiteral("&Edit"));
    QAction *actCopy = editMenu->addAction(QStringLiteral("&Copy"));
    actCopy->setShortcut(QKeySequence(QStringLiteral("Ctrl+Shift+C")));
    connect(actCopy, &QAction::triggered, m_terminal, &QPlainTextEdit::copy);

    QAction *actPaste = editMenu->addAction(QStringLiteral("&Paste to Host"));
    actPaste->setShortcut(QKeySequence(QStringLiteral("Ctrl+Shift+V")));
    connect(actPaste, &QAction::triggered, this, [this]() {
        const QString clip = QApplication::clipboard()->text();
        if (!clip.isEmpty()) onDirectBytesTyped(clip.toUtf8());
    });

    QAction *actSelAll = editMenu->addAction(QStringLiteral("Select &All"));
    connect(actSelAll, &QAction::triggered, m_terminal, &QPlainTextEdit::selectAll);

    editMenu->addSeparator();
    QAction *actFind = editMenu->addAction(QStringLiteral("&Find in Terminal..."));
    actFind->setShortcut(QKeySequence::Find);
    connect(actFind, &QAction::triggered, this, &MainWindow::onToggleFindBar);

    editMenu->addSeparator();
    QAction *actClear = editMenu->addAction(QStringLiteral("Clear &Screen"));
    actClear->setShortcut(QKeySequence(QStringLiteral("Ctrl+L")));
    connect(actClear, &QAction::triggered, this, [this]() {
        m_terminal->clearTerminal();
        m_rawRxCapture.clear();
    });

    QAction *actResetCnt = editMenu->addAction(QStringLiteral("&Reset TX/RX Counters"));
    connect(actResetCnt, &QAction::triggered, this, &MainWindow::onResetCountersClicked);

    /* ---- Call Menu (Classic HyperTerminal Call/Hangup) ---- */
    QMenu *callMenu = menuBar()->addMenu(QStringLiteral("&Call"));
    m_actConnect = callMenu->addAction(QStringLiteral("&Connect (Call)"));
    m_actConnect->setShortcut(QKeySequence(Qt::Key_F5));
    connect(m_actConnect, &QAction::triggered, this, &MainWindow::onConnectClicked);

    m_actDisconnect = callMenu->addAction(QStringLiteral("&Disconnect (Hang Up)"));
    m_actDisconnect->setShortcut(QKeySequence(Qt::SHIFT | Qt::Key_F5));
    connect(m_actDisconnect, &QAction::triggered, this, &MainWindow::onDisconnectClicked);

    m_actReconnect = callMenu->addAction(QStringLiteral("&Reconnect"));
    connect(m_actReconnect, &QAction::triggered, this, &MainWindow::onReconnectClicked);

    callMenu->addSeparator();
    m_actPauseRx = callMenu->addAction(QStringLiteral("&Pause RX Display"));
    m_actPauseRx->setCheckable(true);
    m_actPauseRx->setShortcut(QKeySequence(Qt::Key_F6));
    connect(m_actPauseRx, &QAction::toggled, this, [this](bool paused) {
        m_rxPaused = paused;
        m_worker->setRxPaused(paused);
        updateStatusIndicators();
    });

    m_actSendBreak = callMenu->addAction(QStringLiteral("Send &Break"));
    connect(m_actSendBreak, &QAction::triggered, this, &MainWindow::onSendBreakClicked);

    m_actFlush = callMenu->addAction(QStringLiteral("&Flush Hardware Buffers"));
    connect(m_actFlush, &QAction::triggered, this, &MainWindow::onFlushClicked);

    callMenu->addSeparator();
    m_actLoopback = callMenu->addAction(QStringLiteral("Run STM32F4 USART1 &Loopback Test (K3)"));
    connect(m_actLoopback, &QAction::triggered, this, &MainWindow::onLoopbackClicked);

    /* ---- Transfer Menu (Classic HyperTerminal File Transfer & Live Capture) ---- */
    QMenu *xferMenu = menuBar()->addMenu(QStringLiteral("&Transfer"));

    m_actSendTextFile = xferMenu->addAction(QStringLiteral("Send &Text File..."));
    connect(m_actSendTextFile, &QAction::triggered, this, &MainWindow::onSendTextFileClicked);

    m_actSendBinFile = xferMenu->addAction(QStringLiteral("Send &Binary File..."));
    connect(m_actSendBinFile, &QAction::triggered, this, &MainWindow::onSendBinaryFileClicked);

    xferMenu->addSeparator();
    m_actCaptureText = xferMenu->addAction(QStringLiteral("&Capture Text to File..."));
    m_actCaptureText->setCheckable(true);
    connect(m_actCaptureText, &QAction::triggered, this, &MainWindow::onToggleCaptureTextClicked);

    m_actCaptureRaw = xferMenu->addAction(QStringLiteral("Capture &Raw Binary to File..."));
    m_actCaptureRaw->setCheckable(true);
    connect(m_actCaptureRaw, &QAction::triggered, this, &MainWindow::onToggleCaptureRawClicked);

    xferMenu->addSeparator();
    QAction *actSaveLog = xferMenu->addAction(QStringLiteral("&Save Scrollback Buffer..."));
    connect(actSaveLog, &QAction::triggered, this, &MainWindow::onSaveLogClicked);

    /* ---- View Menu ---- */
    QMenu *viewMenu = menuBar()->addMenu(QStringLiteral("&View"));

    QMenu *emulMenu = viewMenu->addMenu(QStringLiteral("&Terminal Mode"));
    m_viewMenuGroup = new QActionGroup(this);
    const struct { const char *name; TerminalDisplayMode mode; } kViews[] = {
        { "&VT100 / ANSI (Classic HyperTerminal)", TerminalDisplayMode::Vt100 },
        { "&ASCII (Escaped Log)",                  TerminalDisplayMode::Ascii },
        { "&HEX Stream",                           TerminalDisplayMode::Hex },
        { "HEX + A&SCII Dump",                     TerminalDisplayMode::HexAscii }
    };
    for (int i = 0; i < 4; ++i) {
        QAction *va = emulMenu->addAction(QString::fromLatin1(kViews[i].name));
        va->setCheckable(true);
        va->setData(static_cast<int>(kViews[i].mode));
        m_viewMenuGroup->addAction(va);
        connect(va, &QAction::triggered, this, [this, i]() {
            m_displayModeCombo->setCurrentIndex(i);
        });
    }

    QMenu *appThemeMenu = viewMenu->addMenu(QStringLiteral("&Application Theme"));
    QAction *actAppLight = appThemeMenu->addAction(QStringLiteral("&Light Theme"));
    QAction *actAppDark  = appThemeMenu->addAction(QStringLiteral("&Dark Theme"));
    connect(actAppLight, &QAction::triggered, this, [this]() { applyAppTheme(false); });
    connect(actAppDark,  &QAction::triggered, this, [this]() { applyAppTheme(true); });

    QMenu *themeMenu = viewMenu->addMenu(QStringLiteral("Terminal &Color Theme"));
    m_themeMenuGroup = new QActionGroup(this);
    const struct { const char *name; TerminalTheme th; } kThemes[] = {
        { "Classic &Light Paper", TerminalTheme::ClassicWhite },
        { "Classic &Dark",        TerminalTheme::ClassicDark },
        { "Phosphor &Green CRT",  TerminalTheme::PhosphorGreen },
        { "&Amber CRT",           TerminalTheme::AmberCrt },
        { "&Midnight Blue",       TerminalTheme::MidnightBlue }
    };
    for (int i = 0; i < 5; ++i) {
        QAction *ta = themeMenu->addAction(QString::fromLatin1(kThemes[i].name));
        ta->setCheckable(true);
        ta->setData(static_cast<int>(kThemes[i].th));
        m_themeMenuGroup->addAction(ta);
        connect(ta, &QAction::triggered, this, [this, i]() {
            m_themeCombo->setCurrentIndex(i);
        });
    }

    QAction *actFont = viewMenu->addAction(QStringLiteral("&Font..."));
    connect(actFont, &QAction::triggered, this, &MainWindow::onChooseFontClicked);

    viewMenu->addSeparator();
    m_actDirectType = viewMenu->addAction(QStringLiteral("&Direct Keyboard Input (HyperTerminal Mode)"));
    m_actDirectType->setCheckable(true);
    m_actDirectType->setChecked(m_directTyping);
    connect(m_actDirectType, &QAction::toggled, this, [this](bool en) {
        m_directTyping = en;
        m_terminal->setDirectTypingEnabled(en);
        if (en) m_terminal->setFocus();
        updateStatusIndicators();
    });

    m_actLocalEcho = viewMenu->addAction(QStringLiteral("Local &Echo Typed Characters"));
    m_actLocalEcho->setCheckable(true);
    m_actLocalEcho->setChecked(m_localEcho);
    connect(m_actLocalEcho, &QAction::toggled, this, [this](bool en) {
        m_localEcho = en;
        updateStatusIndicators();
    });

    m_actTimestamps = viewMenu->addAction(QStringLiteral("Show &Timestamps"));
    m_actTimestamps->setCheckable(true);
    m_actTimestamps->setChecked(m_showTimestamps);
    connect(m_actTimestamps, &QAction::toggled, this, [this](bool en) {
        m_showTimestamps = en;
        m_terminal->setShowTimestamps(en);
    });

    m_actAutoScroll = viewMenu->addAction(QStringLiteral("Auto-&Scroll"));
    m_actAutoScroll->setCheckable(true);
    m_actAutoScroll->setChecked(m_autoScroll);
    connect(m_actAutoScroll, &QAction::toggled, this, [this](bool en) {
        m_autoScroll = en;
        m_terminal->setAutoScroll(en);
    });

    viewMenu->addSeparator();
    m_actShowQuickBar = viewMenu->addAction(QStringLiteral("Show &Quick-Connect Bar"));
    m_actShowQuickBar->setCheckable(true);
    m_actShowQuickBar->setChecked(true);
    connect(m_actShowQuickBar, &QAction::toggled, m_quickBar, &QWidget::setVisible);

    m_actShowTxBar = viewMenu->addAction(QStringLiteral("Show &Command Transmit Bar"));
    m_actShowTxBar->setCheckable(true);
    m_actShowTxBar->setChecked(true);
    connect(m_actShowTxBar, &QAction::toggled, m_txBar, &QWidget::setVisible);

    m_actShowDock = m_sideDock->toggleViewAction();
    m_actShowDock->setText(QStringLiteral("Show &Macros && Protocol Decoder Panel"));
    m_actShowDock->setShortcut(QKeySequence(Qt::Key_F9));
    viewMenu->addAction(m_actShowDock);

    /* ---- Port Menu (Quick Hardware Configuration) ---- */
    QMenu *portMenu = menuBar()->addMenu(QStringLiteral("&Port"));
    auto *portGroup = new QActionGroup(this);

    m_actPortRs485 = portMenu->addAction(QStringLiteral("STM32F4 &RS485 USART2 (J2: SP3481)"));
    m_actPortRs485->setCheckable(true);
    portGroup->addAction(m_actPortRs485);
    connect(m_actPortRs485, &QAction::triggered, this, [this]() {
        for (int i = 0; i < m_portCombo->count(); ++i) {
            if (m_portCombo->itemData(i).toInt() == static_cast<int>(OMNI_TERM_PORT_RS485_UART2)) {
                m_portCombo->setCurrentIndex(i);
                break;
            }
        }
    });

    m_actPortUart1 = portMenu->addAction(QStringLiteral("STM32F4 &TTL UART1 (K3: PA9/PA10)"));
    m_actPortUart1->setCheckable(true);
    portGroup->addAction(m_actPortUart1);
    connect(m_actPortUart1, &QAction::triggered, this, [this]() {
        for (int i = 0; i < m_portCombo->count(); ++i) {
            if (m_portCombo->itemData(i).toInt() == static_cast<int>(OMNI_TERM_PORT_TTL_UART1)) {
                m_portCombo->setCurrentIndex(i);
                break;
            }
        }
    });

    m_actPortLocal = portMenu->addAction(QStringLiteral("&PC Serial / FTDI RS485 Port"));
    m_actPortLocal->setCheckable(true);
    portGroup->addAction(m_actPortLocal);
    connect(m_actPortLocal, &QAction::triggered, this, [this]() {
        for (int i = 0; i < m_portCombo->count(); ++i) {
            if (m_portCombo->itemData(i).toInt() == static_cast<int>(OMNI_TERM_PORT_LOCAL_SERIAL)) {
                m_portCombo->setCurrentIndex(i);
                break;
            }
        }
    });

    portMenu->addSeparator();
    QMenu *baudSub = portMenu->addMenu(QStringLiteral("&Baud Rate"));
    m_baudMenuGroup = new QActionGroup(this);
    for (const QString &b : standardBaudRates()) {
        QAction *ba = baudSub->addAction(QStringLiteral("%1 bps").arg(b));
        ba->setCheckable(true);
        ba->setData(b);
        m_baudMenuGroup->addAction(ba);
        connect(ba, &QAction::triggered, this, [this, b]() {
            m_baudCombo->setCurrentText(b);
            if (m_connected) onApplyPortConfigClicked();
            syncMenuChecks();
        });
    }

    QMenu *parSub = portMenu->addMenu(QStringLiteral("P&arity"));
    auto *parGroup = new QActionGroup(this);
    m_actParityNone = parSub->addAction(QStringLiteral("&None (N)"));
    m_actParityEven = parSub->addAction(QStringLiteral("&Even (E)"));
    m_actParityOdd  = parSub->addAction(QStringLiteral("&Odd (O)"));
    m_actParityNone->setCheckable(true);
    m_actParityEven->setCheckable(true);
    m_actParityOdd->setCheckable(true);
    parGroup->addAction(m_actParityNone);
    parGroup->addAction(m_actParityEven);
    parGroup->addAction(m_actParityOdd);
    connect(m_actParityNone, &QAction::triggered, this, [this]() {
        m_parity = OMNI_UART_PARITY_NONE;
        if (m_connected) onApplyPortConfigClicked();
        else applyConfigToControls(currentPortConfig());
    });
    connect(m_actParityEven, &QAction::triggered, this, [this]() {
        m_parity = OMNI_UART_PARITY_EVEN;
        if (m_connected) onApplyPortConfigClicked();
        else applyConfigToControls(currentPortConfig());
    });
    connect(m_actParityOdd, &QAction::triggered, this, [this]() {
        m_parity = OMNI_UART_PARITY_ODD;
        if (m_connected) onApplyPortConfigClicked();
        else applyConfigToControls(currentPortConfig());
    });

    QMenu *eolSub = portMenu->addMenu(QStringLiteral("&Enter Key Line Ending"));
    m_eolMenuGroup = new QActionGroup(this);
    const struct { const char *label; omni_term_eol_t eol; } kEols[] = {
        { "None",      OMNI_TERM_EOL_NONE },
        { "CR (\\r)",  OMNI_TERM_EOL_CR },
        { "LF (\\n)",  OMNI_TERM_EOL_LF },
        { "CR+LF",     OMNI_TERM_EOL_CRLF }
    };
    for (int i = 0; i < 4; ++i) {
        QAction *ea = eolSub->addAction(QString::fromLatin1(kEols[i].label));
        ea->setCheckable(true);
        ea->setData(static_cast<int>(kEols[i].eol));
        m_eolMenuGroup->addAction(ea);
        connect(ea, &QAction::triggered, this, [this, i]() {
            m_eolCombo->setCurrentIndex(i);
        });
    }

    portMenu->addSeparator();
    m_actStartupDlg = portMenu->addAction(QStringLiteral("Show Connection Setup Dialog on &Startup"));
    m_actStartupDlg->setCheckable(true);
    m_actStartupDlg->setChecked(m_showSetupOnStartup);
    connect(m_actStartupDlg, &QAction::toggled, this, [this](bool en) {
        m_showSetupOnStartup = en;
        saveSettings();
    });

    /* ---- Help Menu ---- */
    QMenu *helpMenu = menuBar()->addMenu(QStringLiteral("&Help"));
    QAction *actPinout = helpMenu->addAction(QStringLiteral("STM32F4 && FTDI RS485 &Wiring Guide..."));
    connect(actPinout, &QAction::triggered, this, &MainWindow::onShowPinoutHelp);
    QAction *actCustomHelp = helpMenu->addAction(QStringLiteral("Custom Protocol &Hooks Guide..."));
    connect(actCustomHelp, &QAction::triggered, this, &MainWindow::onShowCustomAppHelp);
    helpMenu->addSeparator();
    QAction *actAbout = helpMenu->addAction(QStringLiteral("&About OmniPy HyperTerminal..."));
    connect(actAbout, &QAction::triggered, this, &MainWindow::onShowAbout);
}

void MainWindow::buildToolBar()
{
    m_toolBar = addToolBar(QStringLiteral("HyperTerminal Toolbar"));
    m_toolBar->setMovable(false);
    m_toolBar->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    m_toolBar->setIconSize(QSize(16, 16));

    QStyle *st = style();

    QAction *tbNew = m_toolBar->addAction(st->standardIcon(QStyle::SP_FileIcon), QStringLiteral("New"));
    tbNew->setToolTip(QStringLiteral("New Connection / Session Setup (Ctrl+N)"));
    connect(tbNew, &QAction::triggered, this, [this]() { onOpenPortSetupDialog(true); });

    QAction *tbOpen = m_toolBar->addAction(st->standardIcon(QStyle::SP_DirOpenIcon), QStringLiteral("Open"));
    tbOpen->setToolTip(QStringLiteral("Open Saved Session (Ctrl+O)"));
    connect(tbOpen, &QAction::triggered, this, &MainWindow::onOpenSessionClicked);

    QAction *tbSave = m_toolBar->addAction(st->standardIcon(QStyle::SP_DialogSaveButton), QStringLiteral("Save"));
    tbSave->setToolTip(QStringLiteral("Save Session (Ctrl+S)"));
    connect(tbSave, &QAction::triggered, this, &MainWindow::onSaveSessionClicked);

    m_toolBar->addSeparator();

    m_actConnect->setIcon(st->standardIcon(QStyle::SP_MediaPlay));
    m_actConnect->setIconText(QStringLiteral("Connect"));
    m_toolBar->addAction(m_actConnect);

    m_actDisconnect->setIcon(st->standardIcon(QStyle::SP_MediaStop));
    m_actDisconnect->setIconText(QStringLiteral("Disconnect"));
    m_toolBar->addAction(m_actDisconnect);

    m_actProperties->setIcon(st->standardIcon(QStyle::SP_FileDialogDetailedView));
    m_actProperties->setIconText(QStringLiteral("Properties"));
    m_toolBar->addAction(m_actProperties);

    m_toolBar->addSeparator();

    m_actSendTextFile->setIcon(st->standardIcon(QStyle::SP_ArrowUp));
    m_actSendTextFile->setIconText(QStringLiteral("Send File"));
    m_toolBar->addAction(m_actSendTextFile);

    m_actCaptureText->setIcon(st->standardIcon(QStyle::SP_DriveFDIcon));
    m_actCaptureText->setIconText(QStringLiteral("Capture"));
    m_toolBar->addAction(m_actCaptureText);

    QAction *tbClear = m_toolBar->addAction(st->standardIcon(QStyle::SP_TrashIcon), QStringLiteral("Clear"));
    tbClear->setToolTip(QStringLiteral("Clear Terminal Screen (Ctrl+L)"));
    connect(tbClear, &QAction::triggered, this, [this]() {
        m_terminal->clearTerminal();
        m_rawRxCapture.clear();
    });

    m_toolBar->addSeparator();

    m_actLocalEcho->setIconText(QStringLiteral("Echo"));
    m_toolBar->addAction(m_actLocalEcho);

    m_actPauseRx->setIcon(st->standardIcon(QStyle::SP_MediaPause));
    m_actPauseRx->setIconText(QStringLiteral("Pause"));
    m_toolBar->addAction(m_actPauseRx);

    m_actShowDock->setIcon(st->standardIcon(QStyle::SP_ToolBarHorizontalExtensionButton));
    m_actShowDock->setIconText(QStringLiteral("Macros/Hooks"));
    m_toolBar->addAction(m_actShowDock);

    m_toolBar->addSeparator();
    m_actToggleAppTheme = m_toolBar->addAction(QStringLiteral("Dark Theme"));
    m_actToggleAppTheme->setToolTip(QStringLiteral("Switch between Light and Dark application themes"));
    connect(m_actToggleAppTheme, &QAction::triggered, this, &MainWindow::onToggleAppTheme);
}

void MainWindow::buildUi()
{
    auto *central = new QWidget(this);
    auto *root = new QVBoxLayout(central);
    root->setSpacing(4);
    root->setContentsMargins(6, 4, 6, 4);

    /* ---- 1. Compact Quick-Connect Bar ---- */
    m_quickBar = new QWidget(central);
    auto *qbLayout = new QHBoxLayout(m_quickBar);
    qbLayout->setContentsMargins(2, 2, 2, 2);
    qbLayout->setSpacing(5);

    qbLayout->addWidget(new QLabel(QStringLiteral("Port:"), m_quickBar));
    m_portCombo = new QComboBox(m_quickBar);
    m_portCombo->addItem(QStringLiteral("STM32 RS485 (USART2 / J2)"), static_cast<int>(OMNI_TERM_PORT_RS485_UART2));
    m_portCombo->addItem(QStringLiteral("STM32 TTL UART1 (K3)"),      static_cast<int>(OMNI_TERM_PORT_TTL_UART1));
    m_portCombo->addItem(QStringLiteral("PC Serial / FTDI RS485"),    static_cast<int>(OMNI_TERM_PORT_LOCAL_SERIAL));
    qbLayout->addWidget(m_portCombo);

    qbLayout->addWidget(new QLabel(QStringLiteral("Target:"), m_quickBar));
    m_uriCombo = new QComboBox(m_quickBar);
    m_uriCombo->setEditable(true);
    m_uriCombo->setMinimumWidth(220);
    m_uriCombo->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    qbLayout->addWidget(m_uriCombo, 2);

    m_refreshPortsBtn = new QPushButton(QStringLiteral("Scan"), m_quickBar);
    m_refreshPortsBtn->setToolTip(QStringLiteral("Rescan attached PC serial / FTDI / OmniPy USB-CDC ports"));
    m_refreshPortsBtn->setMaximumWidth(52);
    qbLayout->addWidget(m_refreshPortsBtn);

    qbLayout->addWidget(new QLabel(QStringLiteral("Baud:"), m_quickBar));
    m_baudCombo = new QComboBox(m_quickBar);
    m_baudCombo->setEditable(true);
    m_baudCombo->addItems(standardBaudRates());
    m_baudCombo->setCurrentText(QStringLiteral("115200"));
    m_baudCombo->setMinimumWidth(88);
    qbLayout->addWidget(m_baudCombo);

    m_rtsCombo = new QComboBox(m_quickBar);
    m_rtsCombo->addItem(QStringLiteral("RTS: None (RX/RS232)"),  static_cast<int>(OMNI_RS485_RTS_NONE));
    m_rtsCombo->addItem(QStringLiteral("FTDI RS485 (RTS=0 TX)"), static_cast<int>(OMNI_RS485_RTS_ACTIVE_LOW));
    m_rtsCombo->addItem(QStringLiteral("Inv. RS485 (RTS=1 TX)"), static_cast<int>(OMNI_RS485_RTS_ACTIVE_HIGH));
    m_rtsCombo->setCurrentIndex(1);
    m_rtsCombo->setToolTip(QStringLiteral("Half-duplex RS485 TX/RX direction control on PC/FTDI serial ports.\n"
                                          "Use 'FTDI RS485 (RTS=0 TX)' for FT4232H RS485 boards."));
    m_rtsCombo->setVisible(false);
    qbLayout->addWidget(m_rtsCombo);

    m_framingBtn = new QPushButton(QStringLiteral("8-N-1"), m_quickBar);
    m_framingBtn->setToolTip(QStringLiteral("Click to open Port Properties (data bits, parity, stop bits, RS485 RTS)"));
    m_framingBtn->setMaximumWidth(62);
    qbLayout->addWidget(m_framingBtn);

    m_applyBtn = new QPushButton(QStringLiteral("Apply"), m_quickBar);
    m_applyBtn->setToolTip(QStringLiteral("Apply baud / port changes live while connected"));
    m_applyBtn->setMaximumWidth(56);
    qbLayout->addWidget(m_applyBtn);

    qbLayout->addWidget(new QLabel(QStringLiteral("Mode:"), m_quickBar));
    m_displayModeCombo = new QComboBox(m_quickBar);
    m_displayModeCombo->addItem(QStringLiteral("VT100"),    static_cast<int>(TerminalDisplayMode::Vt100));
    m_displayModeCombo->addItem(QStringLiteral("ASCII"),    static_cast<int>(TerminalDisplayMode::Ascii));
    m_displayModeCombo->addItem(QStringLiteral("HEX"),      static_cast<int>(TerminalDisplayMode::Hex));
    m_displayModeCombo->addItem(QStringLiteral("HEX+ASC"),  static_cast<int>(TerminalDisplayMode::HexAscii));
    qbLayout->addWidget(m_displayModeCombo);

    m_themeCombo = new QComboBox(m_quickBar);
    m_themeCombo->addItem(QStringLiteral("Light"),     static_cast<int>(TerminalTheme::ClassicWhite));
    m_themeCombo->addItem(QStringLiteral("Dark"),      static_cast<int>(TerminalTheme::ClassicDark));
    m_themeCombo->addItem(QStringLiteral("Green CRT"), static_cast<int>(TerminalTheme::PhosphorGreen));
    m_themeCombo->addItem(QStringLiteral("Amber CRT"), static_cast<int>(TerminalTheme::AmberCrt));
    m_themeCombo->addItem(QStringLiteral("Navy"),      static_cast<int>(TerminalTheme::MidnightBlue));
    qbLayout->addWidget(m_themeCombo);

    root->addWidget(m_quickBar);

    /* ---- 2. Inline Find Bar (Ctrl+F, hidden by default) ---- */
    m_findBar = new QWidget(central);
    m_findBar->setVisible(false);
    auto *fbLayout = new QHBoxLayout(m_findBar);
    fbLayout->setContentsMargins(2, 2, 2, 2);
    fbLayout->setSpacing(4);
    fbLayout->addWidget(new QLabel(QStringLiteral("Find:"), m_findBar));
    m_findEdit = new QLineEdit(m_findBar);
    m_findEdit->setPlaceholderText(QStringLiteral("Search terminal scrollback..."));
    m_findEdit->installEventFilter(this);
    fbLayout->addWidget(m_findEdit, 1);
    auto *btnFindPrev  = new QPushButton(QStringLiteral("Prev"), m_findBar);
    auto *btnFindNext  = new QPushButton(QStringLiteral("Next"), m_findBar);
    auto *btnFindClose = new QPushButton(QStringLiteral("×"), m_findBar);
    btnFindClose->setMaximumWidth(28);
    fbLayout->addWidget(btnFindPrev);
    fbLayout->addWidget(btnFindNext);
    fbLayout->addWidget(btnFindClose);
    root->addWidget(m_findBar);

    connect(m_findEdit,   &QLineEdit::returnPressed, this, &MainWindow::onFindNext);
    connect(btnFindNext,  &QPushButton::clicked,     this, &MainWindow::onFindNext);
    connect(btnFindPrev,  &QPushButton::clicked,     this, &MainWindow::onFindPrev);
    connect(btnFindClose, &QPushButton::clicked,     this, [this]() {
        m_findBar->setVisible(false);
        m_terminal->setFocus();
    });

    /* ---- 3. Full-Bleed HyperTerminal Screen ---- */
    m_terminal = new TerminalView(central);
    root->addWidget(m_terminal, 1);

    /* ---- 4. Compact Bottom Command Transmit Strip ---- */
    m_txBar = new QWidget(central);
    auto *txLayout = new QHBoxLayout(m_txBar);
    txLayout->setContentsMargins(2, 2, 2, 2);
    txLayout->setSpacing(5);

    m_txFormatCombo = new QComboBox(m_txBar);
    m_txFormatCombo->addItem(QStringLiteral("ASCII"), 0);
    m_txFormatCombo->addItem(QStringLiteral("HEX"),   1);
    txLayout->addWidget(m_txFormatCombo);

    m_txEdit = new QLineEdit(m_txBar);
    m_txEdit->setPlaceholderText(QStringLiteral("Send line / hex frame (Up/Down for history), or click terminal screen above to type live..."));
    m_txEdit->installEventFilter(this);
    txLayout->addWidget(m_txEdit, 1);

    m_eolCombo = new QComboBox(m_txBar);
    m_eolCombo->addItem(QStringLiteral("No EOL"), static_cast<int>(OMNI_TERM_EOL_NONE));
    m_eolCombo->addItem(QStringLiteral("CR"),     static_cast<int>(OMNI_TERM_EOL_CR));
    m_eolCombo->addItem(QStringLiteral("LF"),     static_cast<int>(OMNI_TERM_EOL_LF));
    m_eolCombo->addItem(QStringLiteral("CR+LF"),  static_cast<int>(OMNI_TERM_EOL_CRLF));
    m_eolCombo->setCurrentIndex(3);
    m_eolCombo->setToolTip(QStringLiteral("Line ending appended to Enter key and Send button"));
    txLayout->addWidget(m_eolCombo);

    m_crcCombo = new QComboBox(m_txBar);
    m_crcCombo->addItem(QStringLiteral("No CRC"),      static_cast<int>(OMNI_TERM_CRC_NONE));
    m_crcCombo->addItem(QStringLiteral("Modbus CRC"),  static_cast<int>(OMNI_TERM_CRC_MODBUS_LE));
    m_crcCombo->addItem(QStringLiteral("OSDP CRC"),    static_cast<int>(OMNI_TERM_CRC_OSDP_LE));
    m_crcCombo->addItem(QStringLiteral("XOR8"),        static_cast<int>(OMNI_TERM_CRC_XOR8));
    txLayout->addWidget(m_crcCombo);

    m_transactCheck = new QCheckBox(QStringLiteral("Req-Reply"), m_txBar);
    m_transactCheck->setToolTip(QStringLiteral("Half-duplex RS485 transact: flush RX, transmit, and wait for reply"));
    txLayout->addWidget(m_transactCheck);

    m_transactMsSpin = new QSpinBox(m_txBar);
    m_transactMsSpin->setRange(20, 5000);
    m_transactMsSpin->setValue(350);
    m_transactMsSpin->setSuffix(QStringLiteral("ms"));
    m_transactMsSpin->setMaximumWidth(74);
    txLayout->addWidget(m_transactMsSpin);

    m_repeatCheck = new QCheckBox(QStringLiteral("Repeat"), m_txBar);
    txLayout->addWidget(m_repeatCheck);

    m_repeatMsSpin = new QSpinBox(m_txBar);
    m_repeatMsSpin->setRange(50, 60000);
    m_repeatMsSpin->setSingleStep(100);
    m_repeatMsSpin->setValue(1000);
    m_repeatMsSpin->setSuffix(QStringLiteral("ms"));
    m_repeatMsSpin->setMaximumWidth(82);
    txLayout->addWidget(m_repeatMsSpin);

    m_sendBtn = new QPushButton(QStringLiteral("Send"), m_txBar);
    m_sendBtn->setMinimumWidth(70);
    txLayout->addWidget(m_sendBtn);

    root->addWidget(m_txBar);
    setCentralWidget(central);

    /* ---- Signals ---- */
    connect(m_portCombo, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, &MainWindow::onPortChanged);
    connect(m_refreshPortsBtn, &QPushButton::clicked, this, &MainWindow::onRefreshTargetsClicked);
    connect(m_framingBtn,      &QPushButton::clicked, this, [this]() { onOpenPortSetupDialog(false); });
    connect(m_applyBtn,        &QPushButton::clicked, this, &MainWindow::onApplyPortConfigClicked);
    connect(m_baudCombo,       &QComboBox::currentTextChanged, this, [this](const QString &) {
        syncMenuChecks();
        updateStatusIndicators();
    });
    connect(m_rtsCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this](int) {
        m_localRtsMode = static_cast<omni_rs485_rts_mode_t>(m_rtsCombo->currentData().toInt());
        applyConfigToControls(currentPortConfig());
        saveSettings();
        if (m_connected && currentPortConfig().port == OMNI_TERM_PORT_LOCAL_SERIAL) {
            onApplyPortConfigClicked();
        }
    });

    connect(m_displayModeCombo, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, &MainWindow::onDisplayModeChanged);
    connect(m_themeCombo, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, &MainWindow::onThemeChanged);
    connect(m_eolCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this](int) {
        m_terminal->setDirectTypingEol(static_cast<omni_term_eol_t>(m_eolCombo->currentData().toInt()));
        syncMenuChecks();
    });

    connect(m_sendBtn, &QPushButton::clicked,     this, &MainWindow::onSendClicked);
    connect(m_txEdit,  &QLineEdit::returnPressed, this, &MainWindow::onSendClicked);
    connect(m_repeatCheck, &QCheckBox::toggled,   this, &MainWindow::onRepeatToggled);
    connect(m_repeatMsSpin, QOverload<int>::of(&QSpinBox::valueChanged), this, [this](int ms) {
        if (m_repeatTimer->isActive()) m_repeatTimer->setInterval(ms);
    });
}

void MainWindow::buildMacrosDock()
{
    m_sideDock = new QDockWidget(QStringLiteral("Macros && Protocol Decoder"), this);
    m_sideDock->setAllowedAreas(Qt::RightDockWidgetArea | Qt::LeftDockWidgetArea);

    auto *panel = new QWidget(m_sideDock);
    panel->setMinimumWidth(310);
    auto *layout = new QVBoxLayout(panel);
    layout->setContentsMargins(6, 6, 6, 6);
    layout->setSpacing(6);

    auto *macroBox = new QGroupBox(QStringLiteral("Command Macros (Double-Click to Send)"), panel);
    auto *macroLayout = new QVBoxLayout(macroBox);
    macroLayout->setSpacing(4);

    m_macroList = new QListWidget(macroBox);
    m_macroList->setAlternatingRowColors(true);
    macroLayout->addWidget(m_macroList, 1);

    auto *row1 = new QHBoxLayout();
    m_macroSendBtn = new QPushButton(QStringLiteral("Send"), macroBox);
    m_macroAddBtn  = new QPushButton(QStringLiteral("Add..."), macroBox);
    m_macroEditBtn = new QPushButton(QStringLiteral("Edit..."), macroBox);
    m_macroDelBtn  = new QPushButton(QStringLiteral("Del"), macroBox);
    row1->addWidget(m_macroSendBtn);
    row1->addWidget(m_macroAddBtn);
    row1->addWidget(m_macroEditBtn);
    row1->addWidget(m_macroDelBtn);
    macroLayout->addLayout(row1);

    auto *row2 = new QHBoxLayout();
    m_macroSaveBtn = new QPushButton(QStringLiteral("Export JSON..."), macroBox);
    m_macroLoadBtn = new QPushButton(QStringLiteral("Import JSON..."), macroBox);
    row2->addWidget(m_macroSaveBtn);
    row2->addWidget(m_macroLoadBtn);
    macroLayout->addLayout(row2);
    layout->addWidget(macroBox, 1);

    auto *customBox = new QGroupBox(QStringLiteral("Protocol Decoder (custom_app_hooks.c)"), panel);
    auto *customLayout = new QVBoxLayout(customBox);
    customLayout->setSpacing(4);

    auto *decRow = new QHBoxLayout();
    decRow->addWidget(new QLabel(QStringLiteral("Decoder:"), customBox));
    m_decoderCombo = new QComboBox(customBox);
    m_decoderCombo->addItem(QStringLiteral("None (Off)"),             static_cast<int>(OMNI_DECODER_NONE));
    m_decoderCombo->addItem(QStringLiteral("ASCII / AT / NMEA"),      static_cast<int>(OMNI_DECODER_LINE_ASCII));
    m_decoderCombo->addItem(QStringLiteral("Modbus RTU Validator"),   static_cast<int>(OMNI_DECODER_MODBUS_RTU));
    m_decoderCombo->addItem(QStringLiteral("Custom User Hook"),       static_cast<int>(OMNI_DECODER_USER_CUSTOM));
    m_decoderCombo->setCurrentIndex(3);
    decRow->addWidget(m_decoderCombo, 1);

    auto *clearDecBtn = new QPushButton(QStringLiteral("Clear"), customBox);
    decRow->addWidget(clearDecBtn);
    customLayout->addLayout(decRow);

    m_decodedBox = new QPlainTextEdit(customBox);
    m_decodedBox->setReadOnly(true);
    m_decodedBox->setMaximumBlockCount(1000);
    m_decodedBox->setStyleSheet(QStringLiteral(
        "QPlainTextEdit { background-color: #10161f; color: #a5d6ff; "
        "font-family: monospace; font-size: 9pt; border: 1px solid #30363d; }"));
    m_decodedBox->setPlaceholderText(QStringLiteral("Decoded protocol frames from custom_app_hooks.c appear here."));
    customLayout->addWidget(m_decodedBox, 1);
    layout->addWidget(customBox, 1);

    m_sideDock->setWidget(panel);
    addDockWidget(Qt::RightDockWidgetArea, m_sideDock);
    /* Start hidden so the classic HyperTerminal screen owns the window; toggle anytime via toolbar or F9 */
    m_sideDock->setVisible(false);

    connect(m_macroList,    &QListWidget::itemDoubleClicked, this, [this](QListWidgetItem *) { onMacroDoubleClicked(); });
    connect(m_macroSendBtn, &QPushButton::clicked, this, &MainWindow::onMacroSendSelected);
    connect(m_macroAddBtn,  &QPushButton::clicked, this, &MainWindow::onMacroAddClicked);
    connect(m_macroEditBtn, &QPushButton::clicked, this, &MainWindow::onMacroEditClicked);
    connect(m_macroDelBtn,  &QPushButton::clicked, this, &MainWindow::onMacroRemoveClicked);
    connect(m_macroSaveBtn, &QPushButton::clicked, this, &MainWindow::onMacroSaveJsonClicked);
    connect(m_macroLoadBtn, &QPushButton::clicked, this, &MainWindow::onMacroLoadJsonClicked);

    connect(m_decoderCombo, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, &MainWindow::onDecoderModeChanged);
    connect(clearDecBtn, &QPushButton::clicked, this, [this]() {
        m_decodedBox->clear();
        omni_custom_ctx_reset(&m_customCtx);
    });
}

void MainWindow::buildStatusBar()
{
    /* Classic HyperTerminal segmented bottom bar */
    m_lblConnState = new QLabel(QStringLiteral("○ Disconnected"), this);
    m_lblConnState->setMinimumWidth(185);
    m_lblConnState->setStyleSheet(QStringLiteral("QLabel { font-weight: bold; padding: 1px 6px; }"));

    m_btnPortStatus = new QPushButton(QStringLiteral("STM32 RS485 (USART2 / J2) | 115200 8-N-1"), this);
    m_btnPortStatus->setFlat(true);
    m_btnPortStatus->setToolTip(QStringLiteral("Click to open Port Properties"));
    connect(m_btnPortStatus, &QPushButton::clicked, this, [this]() { onOpenPortSetupDialog(false); });

    m_lblTxLed = new QLabel(QStringLiteral("TX"), this);
    m_lblRxLed = new QLabel(QStringLiteral("RX"), this);
    const QString ledOff = QStringLiteral(
        "QLabel { background: #21262d; color: #6e7681; border: 1px solid #30363d; "
        "border-radius: 3px; padding: 1px 6px; font-weight: bold; font-size: 8pt; }");
    m_lblTxLed->setStyleSheet(ledOff);
    m_lblRxLed->setStyleSheet(ledOff);

    m_lblCounters = new QLabel(QStringLiteral("TX: 0 B | RX: 0 B"), this);
    m_lblCounters->setStyleSheet(QStringLiteral("QLabel { padding: 0 6px; }"));

    m_resetCntBtn = new QPushButton(QStringLiteral("Reset"), this);
    m_resetCntBtn->setMaximumHeight(20);
    connect(m_resetCntBtn, &QPushButton::clicked, this, &MainWindow::onResetCountersClicked);

    m_lblModeBadge = new QLabel(QStringLiteral("VT100"), this);
    m_lblEchoBadge = new QLabel(QStringLiteral("ECHO"), this);
    m_lblCapBadge  = new QLabel(QStringLiteral("CAP"), this);

    statusBar()->addWidget(m_lblConnState);
    statusBar()->addWidget(m_btnPortStatus, 1);
    statusBar()->addPermanentWidget(m_lblTxLed);
    statusBar()->addPermanentWidget(m_lblRxLed);
    statusBar()->addPermanentWidget(m_lblCounters);
    statusBar()->addPermanentWidget(m_resetCntBtn);
    statusBar()->addPermanentWidget(m_lblModeBadge);
    statusBar()->addPermanentWidget(m_lblEchoBadge);
    statusBar()->addPermanentWidget(m_lblCapBadge);
}

void MainWindow::populateTargetCombo(QComboBox *combo, omni_term_port_t port, const QString &preserveText)
{
    if (!combo) return;
    combo->blockSignals(true);
    combo->clear();

    const QVector<SerialPortEntry> hostPorts = enumerateHostSerialPorts();

    if (port == OMNI_TERM_PORT_LOCAL_SERIAL) {
        int preferredIdx = -1;
        for (const auto &e : hostPorts) {
            if (e.isFtdi && preferredIdx < 0) preferredIdx = combo->count();
            combo->addItem(e.label, e.path);
        }
        if (combo->count() == 0) {
#if defined(_WIN32) || defined(WIN32)
            combo->addItem(QStringLiteral("COM3"), QStringLiteral("COM3"));
#elif defined(__linux__) || defined(LINUX) || defined(__unix__) || defined(__APPLE__)
            combo->addItem(QStringLiteral("/dev/ttyUSB0"), QStringLiteral("/dev/ttyUSB0"));
#endif
        }
        if (!preserveText.isEmpty() && !preserveText.contains(QStringLiteral("://"))) {
            int found = combo->findData(preserveText);
            if (found >= 0) combo->setCurrentIndex(found);
            else            combo->setCurrentText(preserveText);
        } else if (preferredIdx >= 0) {
            combo->setCurrentIndex(preferredIdx);
        }
    } else {
        combo->addItem(QStringLiteral("zudp://192.168.0.8:15555"), QStringLiteral("zudp://192.168.0.8:15555"));
        combo->addItem(QStringLiteral("zudp://192.168.0.7:15555"), QStringLiteral("zudp://192.168.0.7:15555"));
        combo->addItem(QStringLiteral("ztcp://192.168.0.8:15555"), QStringLiteral("ztcp://192.168.0.8:15555"));
        for (const auto &e : hostPorts) {
            if (e.isOmniPy) {
                combo->addItem(e.label, QStringLiteral("serial://") + e.path);
            }
        }
        if (!preserveText.isEmpty()) {
            int found = combo->findData(preserveText);
            if (found >= 0) combo->setCurrentIndex(found);
            else            combo->setCurrentText(preserveText);
        }
    }
    combo->blockSignals(false);
}

QString MainWindow::currentTargetUri() const
{
    const QString text = m_uriCombo->currentText().trimmed();
    const int idx = m_uriCombo->currentIndex();
    if (idx >= 0 && m_uriCombo->itemText(idx) == text && !m_uriCombo->itemData(idx).toString().isEmpty()) {
        return m_uriCombo->itemData(idx).toString();
    }
    return text;
}

void MainWindow::loadSettings()
{
    QSettings s;
    omni_term_port_cfg_t cfg;
    cfg.port      = static_cast<omni_term_port_t>(s.value(QStringLiteral("port/id"), static_cast<int>(OMNI_TERM_PORT_RS485_UART2)).toInt());
    cfg.baud_rate = s.value(QStringLiteral("port/baud"), 115200U).toUInt();
    cfg.data_bits = static_cast<uint8_t>(s.value(QStringLiteral("port/bits"), 8U).toUInt());
    cfg.parity    = static_cast<omni_uart_parity_t>(s.value(QStringLiteral("port/parity"), static_cast<int>(OMNI_UART_PARITY_NONE)).toInt());
    cfg.stop_bits = static_cast<uint8_t>(s.value(QStringLiteral("port/stop"), 1U).toUInt());
    m_localRtsMode = static_cast<omni_rs485_rts_mode_t>(
        s.value(QStringLiteral("port/localRtsMode"), static_cast<int>(OMNI_RS485_RTS_ACTIVE_LOW)).toInt());
    cfg.rts_mode  = (cfg.port == OMNI_TERM_PORT_LOCAL_SERIAL) ? m_localRtsMode : OMNI_RS485_RTS_NONE;

    const QString uri = s.value(QStringLiteral("connection/uri"), QStringLiteral("zudp://192.168.0.8:15555")).toString();
    populateTargetCombo(m_uriCombo, cfg.port, uri);
    applyConfigToControls(cfg);

    const int dispIdx  = qBound(0, s.value(QStringLiteral("ui/displayMode"), 0).toInt(), m_displayModeCombo->count() - 1);
    const int themeIdx = qBound(0, s.value(QStringLiteral("ui/theme"), 0).toInt(), m_themeCombo->count() - 1);
    m_displayModeCombo->setCurrentIndex(dispIdx);
    m_themeCombo->setCurrentIndex(themeIdx);

    m_localEcho          = s.value(QStringLiteral("ui/localEcho"), true).toBool();
    m_showTimestamps     = s.value(QStringLiteral("ui/timestamps"), false).toBool();
    m_autoScroll         = s.value(QStringLiteral("ui/autoScroll"), true).toBool();
    m_directTyping       = s.value(QStringLiteral("ui/directTyping"), true).toBool();
    m_showSetupOnStartup = s.value(QStringLiteral("ui/showSetupOnStartup"), true).toBool();

    m_terminal->setShowTimestamps(m_showTimestamps);
    m_terminal->setAutoScroll(m_autoScroll);
    m_terminal->setDirectTypingEnabled(m_directTyping);
    m_terminal->setDirectTypingEol(static_cast<omni_term_eol_t>(m_eolCombo->currentData().toInt()));

    if (m_actLocalEcho)  m_actLocalEcho->setChecked(m_localEcho);
    if (m_actTimestamps) m_actTimestamps->setChecked(m_showTimestamps);
    if (m_actAutoScroll) m_actAutoScroll->setChecked(m_autoScroll);
    if (m_actDirectType) m_actDirectType->setChecked(m_directTyping);
    if (m_actStartupDlg) {
        m_actStartupDlg->blockSignals(true);
        m_actStartupDlg->setChecked(m_showSetupOnStartup);
        m_actStartupDlg->blockSignals(false);
    }
    m_darkAppTheme = s.value(QStringLiteral("ui/darkAppTheme"), false).toBool();
}

void MainWindow::saveSettings() const
{
    QSettings s;
    const omni_term_port_cfg_t cfg = currentPortConfig();
    s.setValue(QStringLiteral("connection/uri"), currentTargetUri());
    s.setValue(QStringLiteral("port/id"),        static_cast<int>(cfg.port));
    s.setValue(QStringLiteral("port/baud"),      cfg.baud_rate);
    s.setValue(QStringLiteral("port/bits"),      static_cast<unsigned>(cfg.data_bits));
    s.setValue(QStringLiteral("port/parity"),    static_cast<int>(cfg.parity));
    s.setValue(QStringLiteral("port/stop"),      static_cast<unsigned>(cfg.stop_bits));
    if (cfg.port == OMNI_TERM_PORT_LOCAL_SERIAL) {
        s.setValue(QStringLiteral("port/localRtsMode"), static_cast<int>(m_localRtsMode));
    }
    s.setValue(QStringLiteral("ui/displayMode"), m_displayModeCombo->currentIndex());
    s.setValue(QStringLiteral("ui/theme"),        m_themeCombo->currentIndex());
    s.setValue(QStringLiteral("ui/darkAppTheme"), m_darkAppTheme);
    s.setValue(QStringLiteral("ui/localEcho"),    m_localEcho);
    s.setValue(QStringLiteral("ui/timestamps"),  m_showTimestamps);
    s.setValue(QStringLiteral("ui/autoScroll"),  m_autoScroll);
    s.setValue(QStringLiteral("ui/directTyping"), m_directTyping);
    s.setValue(QStringLiteral("ui/showSetupOnStartup"), m_showSetupOnStartup);
}

void MainWindow::applyConfigToControls(const omni_term_port_cfg_t &cfg)
{
    m_portCombo->blockSignals(true);
    for (int i = 0; i < m_portCombo->count(); ++i) {
        if (m_portCombo->itemData(i).toInt() == static_cast<int>(cfg.port)) {
            m_portCombo->setCurrentIndex(i);
            break;
        }
    }
    m_portCombo->blockSignals(false);

    if (cfg.baud_rate >= 300U) {
        m_baudCombo->setCurrentText(QString::number(cfg.baud_rate));
    }

    m_dataBits = (cfg.data_bits == 9U) ? 9U : 8U;
    m_stopBits = (cfg.stop_bits == 2U) ? 2U : 1U;
    m_parity   = cfg.parity;
    if (cfg.port == OMNI_TERM_PORT_LOCAL_SERIAL) {
        m_localRtsMode = cfg.rts_mode;
    }

    if (m_rtsCombo) {
        m_rtsCombo->blockSignals(true);
        for (int i = 0; i < m_rtsCombo->count(); ++i) {
            if (m_rtsCombo->itemData(i).toInt() == static_cast<int>(m_localRtsMode)) {
                m_rtsCombo->setCurrentIndex(i);
                break;
            }
        }
        m_rtsCombo->setVisible(cfg.port == OMNI_TERM_PORT_LOCAL_SERIAL);
        m_rtsCombo->blockSignals(false);
    }

    const char parChar = (m_parity == OMNI_UART_PARITY_EVEN) ? 'E'
                       : (m_parity == OMNI_UART_PARITY_ODD)  ? 'O' : 'N';
    m_framingBtn->setText(QStringLiteral("%1-%2-%3").arg(m_dataBits).arg(QLatin1Char(parChar)).arg(m_stopBits));

    char fmt[48] = { 0 };
    omni_term_format_framing(&cfg, fmt, sizeof(fmt));
    if (cfg.port == OMNI_TERM_PORT_LOCAL_SERIAL) {
        m_btnPortStatus->setText(QStringLiteral("%1 | %2 | %3")
                                     .arg(currentTargetUri(), QString::fromUtf8(fmt),
                                          QString::fromUtf8(omni_term_rts_mode_name(m_localRtsMode))));
    } else {
        m_btnPortStatus->setText(QStringLiteral("%1 | %2")
                                     .arg(QString::fromUtf8(omni_term_port_name(cfg.port)),
                                          QString::fromUtf8(fmt)));
    }
    syncMenuChecks();
    updateWindowTitle();
}

void MainWindow::syncMenuChecks()
{
    if (!m_actPortUart1 || !m_actPortRs485 || !m_actPortLocal) return;
    const omni_term_port_cfg_t cfg = currentPortConfig();
    m_actPortUart1->setChecked(cfg.port == OMNI_TERM_PORT_TTL_UART1);
    m_actPortRs485->setChecked(cfg.port == OMNI_TERM_PORT_RS485_UART2);
    m_actPortLocal->setChecked(cfg.port == OMNI_TERM_PORT_LOCAL_SERIAL);

    if (m_actParityNone) m_actParityNone->setChecked(cfg.parity == OMNI_UART_PARITY_NONE);
    if (m_actParityEven) m_actParityEven->setChecked(cfg.parity == OMNI_UART_PARITY_EVEN);
    if (m_actParityOdd)  m_actParityOdd->setChecked(cfg.parity == OMNI_UART_PARITY_ODD);

    if (m_baudMenuGroup) {
        const QString curBaud = QString::number(cfg.baud_rate);
        for (QAction *a : m_baudMenuGroup->actions()) {
            a->setChecked(a->data().toString() == curBaud);
        }
    }
    if (m_viewMenuGroup) {
        const int curMode = m_displayModeCombo->currentData().toInt();
        for (QAction *a : m_viewMenuGroup->actions()) {
            a->setChecked(a->data().toInt() == curMode);
        }
    }
    if (m_themeMenuGroup) {
        const int curTheme = m_themeCombo->currentData().toInt();
        for (QAction *a : m_themeMenuGroup->actions()) {
            a->setChecked(a->data().toInt() == curTheme);
        }
    }
    if (m_eolMenuGroup) {
        const int curEol = m_eolCombo->currentData().toInt();
        for (QAction *a : m_eolMenuGroup->actions()) {
            a->setChecked(a->data().toInt() == curEol);
        }
    }
}

void MainWindow::setInitialOptions(const QString &uri,
                                   const omni_term_port_cfg_t &cfg,
                                   bool hasExplicitPort,
                                   bool hasExplicitBaud,
                                   bool hasExplicitFraming,
                                   bool autoConnect,
                                   bool showStartupDialog,
                                   bool hasExplicitRts)
{
    omni_term_port_cfg_t merged = currentPortConfig();
    if (hasExplicitPort) {
        merged.port = cfg.port;
        if (cfg.port == OMNI_TERM_PORT_LOCAL_SERIAL) {
            merged.rts_mode = cfg.rts_mode;
        }
    }
    if (hasExplicitRts) {
        m_localRtsMode  = cfg.rts_mode;
        merged.rts_mode = cfg.rts_mode;
    }
    if (hasExplicitBaud && cfg.baud_rate >= 300U) {
        merged.baud_rate = cfg.baud_rate;
    }
    if (hasExplicitFraming) {
        merged.data_bits = cfg.data_bits;
        merged.parity    = cfg.parity;
        merged.stop_bits = cfg.stop_bits;
    }

    populateTargetCombo(m_uriCombo, merged.port, uri.isEmpty() ? currentTargetUri() : uri);
    applyConfigToControls(merged);

    if (autoConnect) {
        onConnectClicked();
    } else if (showStartupDialog && m_showSetupOnStartup) {
        QTimer::singleShot(120, this, [this]() { onOpenPortSetupDialog(true); });
    }
}

void MainWindow::onOpenPortSetupDialog(bool connectOnAccept)
{
    QDialog dlg(this);
    dlg.setWindowTitle(connectOnAccept
                           ? QStringLiteral("New Connection — OmniPy HyperTerminal")
                           : QStringLiteral("Connection Properties — OmniPy HyperTerminal"));
    dlg.setMinimumWidth(490);

    auto *vBox = new QVBoxLayout(&dlg);
    auto *info = new QLabel(
        QStringLiteral("<b>Select Serial Connection &amp; Framing</b><br>"
                       "• <b>STM32F4 RS485 (USART2 / J2)</b>: Half-duplex SP3481CN (auto DE/~RE) over Wi-Fi / USB-CDC<br>"
                       "• <b>STM32F4 TTL UART1 (K3)</b>: Full-duplex PA9/PA10 up to 6.3 Mbps over Wi-Fi / USB-CDC<br>"
                       "• <b>PC Serial / FTDI RS485</b>: Direct host port (e.g. /dev/ttyUSB3 or COM3) with optional RTS direction"),
        &dlg);
    info->setWordWrap(true);
    vBox->addWidget(info);

    const omni_term_port_cfg_t cur = currentPortConfig();

    auto *form = new QFormLayout();

    auto *edName = new QLineEdit(m_sessionName, &dlg);
    form->addRow(QStringLiteral("Session Name:"), edName);

    auto *cbPort = new QComboBox(&dlg);
    cbPort->addItem(QStringLiteral("STM32F4 RS485 USART2 (J2: SP3481)"), static_cast<int>(OMNI_TERM_PORT_RS485_UART2));
    cbPort->addItem(QStringLiteral("STM32F4 TTL UART1 (K3: PA9/PA10)"),  static_cast<int>(OMNI_TERM_PORT_TTL_UART1));
    cbPort->addItem(QStringLiteral("PC Serial / FTDI RS485 (Direct)"),   static_cast<int>(OMNI_TERM_PORT_LOCAL_SERIAL));
    for (int i = 0; i < cbPort->count(); ++i) {
        if (cbPort->itemData(i).toInt() == static_cast<int>(cur.port)) {
            cbPort->setCurrentIndex(i);
            break;
        }
    }
    form->addRow(QStringLiteral("Connect Using:"), cbPort);

    auto *targetRow = new QHBoxLayout();
    auto *cbUri = new QComboBox(&dlg);
    cbUri->setEditable(true);
    populateTargetCombo(cbUri, cur.port, currentTargetUri());
    auto *btnScan = new QPushButton(QStringLiteral("Scan"), &dlg);
    btnScan->setMaximumWidth(56);
    targetRow->addWidget(cbUri, 1);
    targetRow->addWidget(btnScan);
    form->addRow(QStringLiteral("Board URI / Port:"), targetRow);

    auto *cbBaud = new QComboBox(&dlg);
    cbBaud->setEditable(true);
    cbBaud->addItems(standardBaudRates());
    cbBaud->setCurrentText(QString::number(cur.baud_rate));
    form->addRow(QStringLiteral("Bits per Second:"), cbBaud);

    auto *cbBits = new QComboBox(&dlg);
    cbBits->addItem(QStringLiteral("8"), 8);
    cbBits->addItem(QStringLiteral("9 (STM32 only)"), 9);
    cbBits->setCurrentIndex((cur.data_bits == 9U) ? 1 : 0);
    form->addRow(QStringLiteral("Data Bits:"), cbBits);

    auto *cbParity = new QComboBox(&dlg);
    cbParity->addItem(QStringLiteral("None"), static_cast<int>(OMNI_UART_PARITY_NONE));
    cbParity->addItem(QStringLiteral("Even"), static_cast<int>(OMNI_UART_PARITY_EVEN));
    cbParity->addItem(QStringLiteral("Odd"),  static_cast<int>(OMNI_UART_PARITY_ODD));
    cbParity->setCurrentIndex(static_cast<int>(cur.parity));
    form->addRow(QStringLiteral("Parity:"), cbParity);

    auto *cbStop = new QComboBox(&dlg);
    cbStop->addItem(QStringLiteral("1"), 1);
    cbStop->addItem(QStringLiteral("2"), 2);
    cbStop->setCurrentIndex((cur.stop_bits == 2U) ? 1 : 0);
    form->addRow(QStringLiteral("Stop Bits:"), cbStop);

    auto *cbRts = new QComboBox(&dlg);
    cbRts->addItem(QStringLiteral("None / Auto-Direction"),             static_cast<int>(OMNI_RS485_RTS_NONE));
    cbRts->addItem(QStringLiteral("FTDI RS485 Half-Duplex (RTS=0 TX)"), static_cast<int>(OMNI_RS485_RTS_ACTIVE_LOW));
    cbRts->addItem(QStringLiteral("RS485 Half-Duplex (RTS=1 TX)"),      static_cast<int>(OMNI_RS485_RTS_ACTIVE_HIGH));
    cbRts->setCurrentIndex(static_cast<int>(m_localRtsMode));
    cbRts->setEnabled(cur.port == OMNI_TERM_PORT_LOCAL_SERIAL);
    form->addRow(QStringLiteral("PC RS485 RTS Dir:"), cbRts);

    auto *cbEol = new QComboBox(&dlg);
    cbEol->addItem(QStringLiteral("CR+LF (\\r\\n)"), static_cast<int>(OMNI_TERM_EOL_CRLF));
    cbEol->addItem(QStringLiteral("CR (\\r)"),       static_cast<int>(OMNI_TERM_EOL_CR));
    cbEol->addItem(QStringLiteral("LF (\\n)"),       static_cast<int>(OMNI_TERM_EOL_LF));
    cbEol->addItem(QStringLiteral("None"),           static_cast<int>(OMNI_TERM_EOL_NONE));
    for (int i = 0; i < cbEol->count(); ++i) {
        if (cbEol->itemData(i).toInt() == m_eolCombo->currentData().toInt()) {
            cbEol->setCurrentIndex(i);
            break;
        }
    }
    form->addRow(QStringLiteral("Enter Key Sends:"), cbEol);

    auto *chkEcho = new QCheckBox(QStringLiteral("Echo typed characters locally (recommended for RS485 half-duplex)"), &dlg);
    chkEcho->setChecked(m_localEcho);
    form->addRow(QString(), chkEcho);

    auto *chkStartup = new QCheckBox(QStringLiteral("Show Connection Setup dialog on startup"), &dlg);
    chkStartup->setChecked(m_showSetupOnStartup);
    form->addRow(QString(), chkStartup);

    connect(cbPort, QOverload<int>::of(&QComboBox::currentIndexChanged), &dlg, [this, cbPort, cbUri, cbRts](int) {
        const auto p = static_cast<omni_term_port_t>(cbPort->currentData().toInt());
        cbRts->setEnabled(p == OMNI_TERM_PORT_LOCAL_SERIAL);
        populateTargetCombo(cbUri, p, QString());
    });
    connect(btnScan, &QPushButton::clicked, &dlg, [this, cbPort, cbUri]() {
        const auto p = static_cast<omni_term_port_t>(cbPort->currentData().toInt());
        populateTargetCombo(cbUri, p, cbUri->currentText().trimmed());
    });

    vBox->addLayout(form);

    auto *btns = new QDialogButtonBox(&dlg);
    btns->addButton(connectOnAccept ? QStringLiteral("Connect") : QStringLiteral("OK"),
                    QDialogButtonBox::AcceptRole);
    btns->addButton(QDialogButtonBox::Cancel);
    vBox->addWidget(btns);

    connect(btns, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    connect(btns, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);

    if (dlg.exec() != QDialog::Accepted) return;

    if (!edName->text().trimmed().isEmpty()) {
        m_sessionName = edName->text().trimmed();
    }

    m_showSetupOnStartup = chkStartup->isChecked();
    if (m_actStartupDlg) {
        m_actStartupDlg->blockSignals(true);
        m_actStartupDlg->setChecked(m_showSetupOnStartup);
        m_actStartupDlg->blockSignals(false);
    }

    m_localEcho = chkEcho->isChecked();
    if (m_actLocalEcho) m_actLocalEcho->setChecked(m_localEcho);

    const int eolVal = cbEol->currentData().toInt();
    for (int i = 0; i < m_eolCombo->count(); ++i) {
        if (m_eolCombo->itemData(i).toInt() == eolVal) {
            m_eolCombo->setCurrentIndex(i);
            break;
        }
    }

    omni_term_port_cfg_t newCfg;
    newCfg.port      = static_cast<omni_term_port_t>(cbPort->currentData().toInt());
    bool baudOk = false;
    uint32_t b = cbBaud->currentText().trimmed().toUInt(&baudOk);
    newCfg.baud_rate = (baudOk && b >= 300U) ? b : 115200U;
    newCfg.data_bits = static_cast<uint8_t>(cbBits->currentData().toUInt());
    newCfg.parity    = static_cast<omni_uart_parity_t>(cbParity->currentData().toInt());
    newCfg.stop_bits = static_cast<uint8_t>(cbStop->currentData().toUInt());
    newCfg.rts_mode  = static_cast<omni_rs485_rts_mode_t>(cbRts->currentData().toInt());

    QString chosenUri = cbUri->currentText().trimmed();
    const int uIdx = cbUri->currentIndex();
    if (uIdx >= 0 && cbUri->itemText(uIdx) == chosenUri && !cbUri->itemData(uIdx).toString().isEmpty()) {
        chosenUri = cbUri->itemData(uIdx).toString();
    }

    const QString prevUri = currentTargetUri();
    const bool backendOrUriChanged = (newCfg.port != cur.port) || (chosenUri != prevUri);

    populateTargetCombo(m_uriCombo, newCfg.port, chosenUri);
    applyConfigToControls(newCfg);
    updateWindowTitle();
    saveSettings();

    if (m_connected) {
        if (backendOrUriChanged) {
            onReconnectClicked();
        } else {
            onApplyPortConfigClicked();
        }
    } else if (connectOnAccept && !currentTargetUri().isEmpty()) {
        onConnectClicked();
    }
}

bool MainWindow::saveSessionToPath(const QString &path)
{
    const omni_term_port_cfg_t cfg = currentPortConfig();
    QJsonObject root;
    root[QStringLiteral("name")]        = m_sessionName;
    root[QStringLiteral("uri")]         = currentTargetUri();
    root[QStringLiteral("port")]        = static_cast<int>(cfg.port);
    root[QStringLiteral("baud")]        = static_cast<qint64>(cfg.baud_rate);
    root[QStringLiteral("bits")]        = static_cast<int>(cfg.data_bits);
    root[QStringLiteral("parity")]      = static_cast<int>(cfg.parity);
    root[QStringLiteral("stop")]        = static_cast<int>(cfg.stop_bits);
    root[QStringLiteral("rtsMode")]     = static_cast<int>(cfg.rts_mode);
    root[QStringLiteral("displayMode")] = m_displayModeCombo->currentIndex();
    root[QStringLiteral("theme")]       = m_themeCombo->currentIndex();
    root[QStringLiteral("eol")]         = m_eolCombo->currentData().toInt();
    root[QStringLiteral("localEcho")]   = m_localEcho;
    root[QStringLiteral("timestamps")]  = m_showTimestamps;

    QJsonArray macArr;
    for (const auto &m : m_macros) {
        QJsonObject obj;
        obj[QStringLiteral("label")]   = m.label;
        obj[QStringLiteral("payload")] = m.payload;
        obj[QStringLiteral("isHex")]   = m.isHex;
        obj[QStringLiteral("eol")]     = static_cast<int>(m.eol);
        obj[QStringLiteral("crcMode")] = static_cast<int>(m.crcMode);
        obj[QStringLiteral("tooltip")] = m.tooltip;
        macArr.append(obj);
    }
    root[QStringLiteral("macros")] = macArr;

    QFile f(path);
    if (!f.open(QIODevice::WriteOnly)) {
        QMessageBox::warning(this, QStringLiteral("Save Session Failed"),
                             QStringLiteral("Could not write %1").arg(path));
        return false;
    }
    f.write(QJsonDocument(root).toJson(QJsonDocument::Indented));
    m_sessionPath = path;
    m_sessionName = QFileInfo(path).completeBaseName();
    updateWindowTitle();
    m_terminal->appendSystemMessage(QStringLiteral("Saved HyperTerminal session to %1").arg(path));
    return true;
}

bool MainWindow::loadSessionFromPath(const QString &path)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) {
        QMessageBox::warning(this, QStringLiteral("Open Session Failed"),
                             QStringLiteral("Could not read %1").arg(path));
        return false;
    }
    const QJsonDocument doc = QJsonDocument::fromJson(f.readAll());
    if (!doc.isObject()) {
        QMessageBox::warning(this, QStringLiteral("Invalid Session"),
                             QStringLiteral("File is not a valid OmniPy HyperTerminal session JSON."));
        return false;
    }

    const QJsonObject root = doc.object();
    m_sessionPath = path;
    m_sessionName = root.value(QStringLiteral("name")).toString(QFileInfo(path).completeBaseName());

    omni_term_port_cfg_t cfg = currentPortConfig();
    cfg.port      = static_cast<omni_term_port_t>(root.value(QStringLiteral("port")).toInt(static_cast<int>(cfg.port)));
    cfg.baud_rate = static_cast<uint32_t>(root.value(QStringLiteral("baud")).toInt(static_cast<int>(cfg.baud_rate)));
    cfg.data_bits = static_cast<uint8_t>(root.value(QStringLiteral("bits")).toInt(8));
    cfg.parity    = static_cast<omni_uart_parity_t>(root.value(QStringLiteral("parity")).toInt(0));
    cfg.stop_bits = static_cast<uint8_t>(root.value(QStringLiteral("stop")).toInt(1));
    cfg.rts_mode  = static_cast<omni_rs485_rts_mode_t>(root.value(QStringLiteral("rtsMode")).toInt(0));

    populateTargetCombo(m_uriCombo, cfg.port, root.value(QStringLiteral("uri")).toString());
    applyConfigToControls(cfg);

    const int dm = root.value(QStringLiteral("displayMode")).toInt(0);
    if (dm >= 0 && dm < m_displayModeCombo->count()) m_displayModeCombo->setCurrentIndex(dm);
    const int th = root.value(QStringLiteral("theme")).toInt(0);
    if (th >= 0 && th < m_themeCombo->count()) m_themeCombo->setCurrentIndex(th);

    const int eolVal = root.value(QStringLiteral("eol")).toInt(static_cast<int>(OMNI_TERM_EOL_CRLF));
    for (int i = 0; i < m_eolCombo->count(); ++i) {
        if (m_eolCombo->itemData(i).toInt() == eolVal) {
            m_eolCombo->setCurrentIndex(i);
            break;
        }
    }

    m_localEcho      = root.value(QStringLiteral("localEcho")).toBool(true);
    m_showTimestamps = root.value(QStringLiteral("timestamps")).toBool(false);
    if (m_actLocalEcho)  m_actLocalEcho->setChecked(m_localEcho);
    if (m_actTimestamps) m_actTimestamps->setChecked(m_showTimestamps);

    if (root.value(QStringLiteral("macros")).isArray()) {
        QVector<MacroCommand> loaded;
        for (const auto &v : root.value(QStringLiteral("macros")).toArray()) {
            if (!v.isObject()) continue;
            const QJsonObject obj = v.toObject();
            MacroCommand m;
            m.label   = obj.value(QStringLiteral("label")).toString();
            m.payload = obj.value(QStringLiteral("payload")).toString();
            m.isHex   = obj.value(QStringLiteral("isHex")).toBool(false);
            m.eol     = static_cast<omni_term_eol_t>(obj.value(QStringLiteral("eol")).toInt(0));
            m.crcMode = static_cast<omni_term_crc_t>(obj.value(QStringLiteral("crcMode")).toInt(0));
            m.tooltip = obj.value(QStringLiteral("tooltip")).toString();
            if (!m.label.isEmpty()) loaded.append(m);
        }
        if (!loaded.isEmpty()) {
            m_macros = loaded;
            refreshMacroList();
        }
    }

    updateWindowTitle();
    m_terminal->appendSystemMessage(QStringLiteral("Loaded HyperTerminal session '%1' (%2)").arg(m_sessionName, path));
    return true;
}

void MainWindow::onOpenSessionClicked()
{
    const QString path = QFileDialog::getOpenFileName(
        this, QStringLiteral("Open HyperTerminal Session"), QString(),
        QStringLiteral("OmniPy HyperTerminal Session (*.omniht *.json);;All Files (*)"));
    if (path.isEmpty()) return;
    if (loadSessionFromPath(path) && !m_connected) {
        onConnectClicked();
    }
}

void MainWindow::onSaveSessionClicked()
{
    if (m_sessionPath.isEmpty()) {
        onSaveSessionAsClicked();
    } else {
        saveSessionToPath(m_sessionPath);
    }
}

void MainWindow::onSaveSessionAsClicked()
{
    const QString defName = m_sessionName.isEmpty()
                                ? QStringLiteral("session.omniht")
                                : (m_sessionName + QStringLiteral(".omniht"));
    const QString path = QFileDialog::getSaveFileName(
        this, QStringLiteral("Save HyperTerminal Session As"), defName,
        QStringLiteral("OmniPy HyperTerminal Session (*.omniht *.json);;All Files (*)"));
    if (path.isEmpty()) return;
    saveSessionToPath(path);
}

void MainWindow::onShowPinoutHelp()
{
    QMessageBox::information(
        this,
        QStringLiteral("STM32F429 & FTDI RS485 Wiring Guide"),
        QStringLiteral(
            "1. STM32F4 USART2 — Half-Duplex RS485 (Connector J2, SP3481CN):\n"
            "   • J2 Pin 1 : +12V output\n"
            "   • J2 Pin 2 : A / F+ (RS485 differential +)\n"
            "   • J2 Pin 3 : B / F- (RS485 differential -)\n"
            "   • J2 Pin 4 : GND\n"
            "   • Direction DE (PD4) & ~RE (PD3) are auto-switched by STM32F4 firmware.\n\n"
            "2. STM32F4 USART1 — TTL UART (Connector K3, up to 6.3 Mbps):\n"
            "   • K3 Pin 3 : PA9  (USART1_TX)\n"
            "   • K3 Pin 2 : PA10 (USART1_RX)\n"
            "   • K3 Pin 6 : GND\n\n"
            "3. Direct PC FTDI RS485 Testing:\n"
            "   • Select 'PC Serial / FTDI RS485' to open your host FTDI port (e.g. /dev/ttyUSB3 or COM3).\n"
            "   • Set 'PC RS485 RTS Dir' to 'FTDI RS485 Half-Duplex (RTS=0 TX)' for FT4232H RS485 boards.\n"
            "   • You can run two HyperTerminal windows side-by-side (STM32 RS485 <-> FTDI RS485)!"));
}

void MainWindow::onShowCustomAppHelp()
{
    QMessageBox::information(
        this,
        QStringLiteral("Custom Protocol Hooks (custom_app_hooks.c)"),
        QStringLiteral(
            "Press F9 (or click 'Macros/Hooks' on the toolbar) to open the side drawer:\n\n"
            "1. Macro Command Bank: Double-click any macro to send, or Add/Edit/Export/Import JSON.\n"
            "2. Protocol Decoder (custom_app_hooks.c): Built-in ASCII/AT/NMEA and Modbus RTU validators,\n"
            "   plus decode_user_custom() where you can parse your own custom binary/ASCII protocol."));
}

void MainWindow::onShowAbout()
{
    QMessageBox::about(
        this,
        QStringLiteral("About OmniPy HyperTerminal"),
        QStringLiteral(
            "<h3>OmniPy RT Gen3 HyperTerminal</h3>"
            "<p>Cross-platform (Linux &amp; Windows) VT100/ANSI Serial &amp; RS485 HyperTerminal.</p>"
            "<p>Supports STM32F429 <b>USART2 RS485 (J2)</b> and <b>USART1 TTL UART (K3)</b> over Wi-Fi Z-Protocol / USB-CDC, "
            "plus direct host <b>PC Serial / FTDI RS485</b> ports with RTS half-duplex control.</p>"));
}

void MainWindow::loadDefaultMacros()
{
    m_macros.clear();
    size_t count = 0U;
    const omni_custom_preset_t *presets = omni_custom_default_presets(&count);
    for (size_t i = 0; i < count; ++i) {
        MacroCommand m;
        m.label   = QString::fromUtf8(presets[i].label);
        m.payload = QString::fromUtf8(presets[i].payload);
        m.isHex   = presets[i].is_hex;
        m.eol     = presets[i].eol;
        m.crcMode = presets[i].crc_mode;
        m.tooltip = QString::fromUtf8(presets[i].tooltip);
        m_macros.append(m);
    }
    refreshMacroList();
}

void MainWindow::refreshMacroList()
{
    m_macroList->clear();
    for (const auto &m : m_macros) {
        const QString tag = m.isHex ? QStringLiteral("[HEX]") : QStringLiteral("[ASC]");
        auto *item = new QListWidgetItem(QStringLiteral("%1 %2  ->  %3").arg(tag, m.label, m.payload));
        item->setToolTip(m.tooltip.isEmpty() ? m.payload : m.tooltip);
        m_macroList->addItem(item);
    }
}

omni_term_port_cfg_t MainWindow::currentPortConfig() const
{
    omni_term_port_cfg_t cfg;
    cfg.port      = static_cast<omni_term_port_t>(m_portCombo->currentData().toInt());
    bool ok = false;
    uint32_t baud = m_baudCombo->currentText().trimmed().toUInt(&ok);
    cfg.baud_rate = (ok && baud >= 300U) ? baud : 115200U;
    cfg.data_bits = m_dataBits;
    cfg.stop_bits = m_stopBits;
    cfg.parity    = m_parity;
    cfg.rts_mode  = (cfg.port == OMNI_TERM_PORT_LOCAL_SERIAL) ? m_localRtsMode : OMNI_RS485_RTS_NONE;
    return cfg;
}

void MainWindow::updateControlStates()
{
    m_portCombo->setEnabled(!m_connected);
    m_uriCombo->setEnabled(!m_connected);
    m_refreshPortsBtn->setEnabled(!m_connected);

    if (m_actPortRs485)    m_actPortRs485->setEnabled(!m_connected);
    if (m_actPortUart1)    m_actPortUart1->setEnabled(!m_connected);
    if (m_actPortLocal)    m_actPortLocal->setEnabled(!m_connected);

    if (m_actConnect)      m_actConnect->setEnabled(!m_connected);
    if (m_actDisconnect)   m_actDisconnect->setEnabled(m_connected);
    if (m_actReconnect)    m_actReconnect->setEnabled(m_connected);
    if (m_actSendBreak)    m_actSendBreak->setEnabled(m_connected);
    if (m_actFlush)        m_actFlush->setEnabled(m_connected);
    if (m_actLoopback)     m_actLoopback->setEnabled(m_connected && currentPortConfig().port != OMNI_TERM_PORT_LOCAL_SERIAL);
    if (m_actSendTextFile) m_actSendTextFile->setEnabled(m_connected);
    if (m_actSendBinFile)  m_actSendBinFile->setEnabled(m_connected);

    m_applyBtn->setEnabled(m_connected);
    m_sendBtn->setEnabled(m_connected);
    m_macroSendBtn->setEnabled(m_connected);
    m_terminal->setConnectedVisual(m_connected);

    if (!m_connected && m_repeatCheck->isChecked()) {
        m_repeatCheck->setChecked(false);
    }
}

void MainWindow::updateByteCounters()
{
    m_lblCounters->setText(QStringLiteral("TX: %1 | RX: %2")
                               .arg(formatByteCount(m_txTotal), formatByteCount(m_rxTotal)));
}

void MainWindow::updateStatusIndicators()
{
    const auto mode = static_cast<TerminalDisplayMode>(m_displayModeCombo->currentData().toInt());
    switch (mode) {
    case TerminalDisplayMode::Vt100:    m_lblModeBadge->setText(QStringLiteral("VT100")); break;
    case TerminalDisplayMode::Ascii:    m_lblModeBadge->setText(QStringLiteral("ASCII")); break;
    case TerminalDisplayMode::Hex:      m_lblModeBadge->setText(QStringLiteral("HEX")); break;
    case TerminalDisplayMode::HexAscii: m_lblModeBadge->setText(QStringLiteral("HEX+ASC")); break;
    }

    const QString pillOn  = QStringLiteral("QLabel { background: #1f6feb; color: #ffffff; border-radius: 3px; padding: 1px 6px; font-weight: bold; font-size: 8pt; }");
    const QString pillOff = m_darkAppTheme
        ? QStringLiteral("QLabel { background: #21262d; color: #6e7681; border: 1px solid #30363d; border-radius: 3px; padding: 1px 6px; font-weight: bold; font-size: 8pt; }")
        : QStringLiteral("QLabel { background: #e2e8f0; color: #64748b; border: 1px solid #cbd5e1; border-radius: 3px; padding: 1px 6px; font-weight: bold; font-size: 8pt; }");
    const QString pillCap = QStringLiteral("QLabel { background: #da3633; color: #ffffff; border-radius: 3px; padding: 1px 6px; font-weight: bold; font-size: 8pt; }");

    m_lblModeBadge->setStyleSheet(pillOn);
    m_lblEchoBadge->setStyleSheet(m_localEcho ? pillOn : pillOff);
    m_lblCapBadge->setStyleSheet(m_captureFile.isOpen() ? pillCap : pillOff);
    m_lblCapBadge->setText(m_captureFile.isOpen()
                               ? (m_captureRawMode ? QStringLiteral("CAP RAW") : QStringLiteral("CAP TXT"))
                               : QStringLiteral("CAP"));
}

void MainWindow::flashTxLed()
{
    m_lblTxLed->setStyleSheet(QStringLiteral(
        "QLabel { background: #1f6feb; color: #ffffff; border: 1px solid #58a6ff; "
        "border-radius: 3px; padding: 1px 6px; font-weight: bold; font-size: 8pt; }"));
    m_txLedTimer->start();
}

void MainWindow::flashRxLed()
{
    m_lblRxLed->setStyleSheet(QStringLiteral(
        "QLabel { background: #238636; color: #ffffff; border: 1px solid #3fb950; "
        "border-radius: 3px; padding: 1px 6px; font-weight: bold; font-size: 8pt; }"));
    m_rxLedTimer->start();
}

void MainWindow::onUpdateElapsedClock()
{
    if (!m_connected) return;
    const qint64 secs = m_connElapsed.elapsed() / 1000;
    const qint64 hh = secs / 3600;
    const qint64 mm = (secs % 3600) / 60;
    const qint64 ss = secs % 60;
    m_lblConnState->setText(QStringLiteral("● Connected  %1:%2:%3")
                                .arg(hh, 2, 10, QLatin1Char('0'))
                                .arg(mm, 2, 10, QLatin1Char('0'))
                                .arg(ss, 2, 10, QLatin1Char('0')));
}

void MainWindow::onBellTriggered()
{
    QApplication::beep();
}

bool MainWindow::eventFilter(QObject *watched, QEvent *event)
{
    if (watched == m_txEdit && event->type() == QEvent::KeyPress) {
        auto *ke = static_cast<QKeyEvent *>(event);
        if (ke->key() == Qt::Key_Up && !m_cmdHistory.isEmpty()) {
            if (m_historyIndex < 0) m_historyIndex = m_cmdHistory.size() - 1;
            else if (m_historyIndex > 0) m_historyIndex--;
            m_txEdit->setText(m_cmdHistory[m_historyIndex]);
            return true;
        }
        if (ke->key() == Qt::Key_Down && !m_cmdHistory.isEmpty()) {
            if (m_historyIndex >= 0 && m_historyIndex + 1 < m_cmdHistory.size()) {
                m_historyIndex++;
                m_txEdit->setText(m_cmdHistory[m_historyIndex]);
            } else {
                m_historyIndex = -1;
                m_txEdit->clear();
            }
            return true;
        }
    }
    if (watched == m_findEdit && event->type() == QEvent::KeyPress) {
        auto *ke = static_cast<QKeyEvent *>(event);
        if (ke->key() == Qt::Key_Escape) {
            m_findBar->setVisible(false);
            m_terminal->setFocus();
            return true;
        }
    }
    return QMainWindow::eventFilter(watched, event);
}

void MainWindow::onConnectClicked()
{
    if (m_connected || m_worker->isRunning()) return;

    const QString uri = currentTargetUri();
    if (uri.isEmpty()) {
        QMessageBox::warning(this, QStringLiteral("Missing Target"),
                             QStringLiteral("Enter an OmniPy STM32F4 URI/IP or select a host serial port."));
        return;
    }

    saveSettings();
    if (m_actConnect) m_actConnect->setEnabled(false);
    m_lblConnState->setText(QStringLiteral("◌ Connecting..."));
    m_worker->connectAndStart(uri, currentPortConfig());
}

void MainWindow::onDisconnectClicked()
{
    if (!m_connected && !m_worker->isRunning()) return;
    m_repeatTimer->stop();
    m_repeatCheck->setChecked(false);
    m_clockTimer->stop();
    if (m_actDisconnect) m_actDisconnect->setEnabled(false);
    m_worker->stopAndDisconnect();
    updateControlStates();
}

void MainWindow::onReconnectClicked()
{
    onDisconnectClicked();
    onConnectClicked();
}

void MainWindow::onPortChanged(int /*index*/)
{
    const auto port = static_cast<omni_term_port_t>(m_portCombo->currentData().toInt());
    if (!m_connected) {
        populateTargetCombo(m_uriCombo, port, QString());
    }
    applyConfigToControls(currentPortConfig());
    if (m_connected) {
        onApplyPortConfigClicked();
    }
}

void MainWindow::onRefreshTargetsClicked()
{
    populateTargetCombo(m_uriCombo, currentPortConfig().port, currentTargetUri());
    m_terminal->appendSystemMessage(QStringLiteral("Refreshed available serial / FTDI / OmniPy ports."));
}

void MainWindow::onApplyPortConfigClicked()
{
    saveSettings();
    applyConfigToControls(currentPortConfig());
    if (!m_connected) return;
    m_worker->requestApplyConfig(currentPortConfig());
}

bool MainWindow::buildPayloadBytes(const QString &text, bool isHex,
                                   omni_term_eol_t eol, omni_term_crc_t crc,
                                   QByteArray &outBytes, QString &errOut) const
{
    QByteArray raw;
    if (isHex) {
        uint8_t buf[4096];
        const QByteArray utf8 = text.toUtf8();
        int n = omni_term_parse_hex(utf8.constData(), buf, sizeof(buf) - 4U);
        if (n < 0) {
            errOut = QStringLiteral("Invalid HEX string: '%1'").arg(text);
            return false;
        }
        raw = QByteArray(reinterpret_cast<const char *>(buf), n);
    } else {
        raw = text.toUtf8();
    }

    QByteArray framed(raw.size() + 8, '\0');
    if (!raw.isEmpty()) {
        std::memcpy(framed.data(), raw.constData(), static_cast<size_t>(raw.size()));
    }
    const size_t finalLen = omni_term_finalize_frame(
        reinterpret_cast<uint8_t *>(framed.data()),
        static_cast<size_t>(raw.size()),
        static_cast<size_t>(framed.size()),
        eol, crc);
    if (finalLen == 0U && (raw.size() > 0 || eol != OMNI_TERM_EOL_NONE || crc != OMNI_TERM_CRC_NONE)) {
        errOut = QStringLiteral("Failed to finalize transmit frame.");
        return false;
    }
    framed.resize(static_cast<int>(finalLen));
    outBytes = framed;
    return true;
}

void MainWindow::transmitPayload(const QByteArray &bytes, bool transactOverride)
{
    if (!m_connected) {
        m_terminal->appendSystemMessage(QStringLiteral("Not connected. Press F5 or click Connect first."), true);
        return;
    }
    if (bytes.isEmpty()) return;

    const bool useTransact = transactOverride || m_transactCheck->isChecked();
    const uint32_t timeoutMs = static_cast<uint32_t>(m_transactMsSpin->value());
    m_worker->enqueueSend(bytes, useTransact, timeoutMs, 0U);
}

void MainWindow::onSendClicked()
{
    const QString text = m_txEdit->text();
    const bool isHex = (m_txFormatCombo->currentData().toInt() == 1);
    const auto eol = static_cast<omni_term_eol_t>(m_eolCombo->currentData().toInt());
    const auto crc = static_cast<omni_term_crc_t>(m_crcCombo->currentData().toInt());

    QByteArray payload;
    QString err;
    if (!buildPayloadBytes(text, isHex, eol, crc, payload, err)) {
        m_terminal->appendSystemMessage(err, true);
        return;
    }
    if (payload.isEmpty()) return;

    if (!text.isEmpty() && (m_cmdHistory.isEmpty() || m_cmdHistory.last() != text)) {
        m_cmdHistory.append(text);
        if (m_cmdHistory.size() > 100) m_cmdHistory.removeFirst();
    }
    m_historyIndex = -1;

    transmitPayload(payload);
}

void MainWindow::onDirectBytesTyped(const QByteArray &bytes)
{
    if (!m_connected || bytes.isEmpty()) return;
    m_worker->enqueueSend(bytes, false, 0U, 0U);
}

void MainWindow::onSendTextFileClicked()
{
    if (!m_connected) return;
    const QString path = QFileDialog::getOpenFileName(
        this, QStringLiteral("Send Text File (Line-by-Line)"), QString(),
        QStringLiteral("Text / Script Files (*.txt *.at *.csv *.log *.cfg);;All Files (*)"));
    if (path.isEmpty()) return;

    bool ok = false;
    const int delayMs = QInputDialog::getInt(
        this, QStringLiteral("Send Text File — Line Delay"),
        QStringLiteral("Inter-line delay (ms, 0 for full speed):"), 15, 0, 5000, 5, &ok);
    if (!ok) return;

    QFile f(path);
    if (!f.open(QIODevice::ReadOnly | QIODevice::Text)) {
        QMessageBox::warning(this, QStringLiteral("Read Failed"), QStringLiteral("Could not open %1").arg(path));
        return;
    }

    const auto eol = static_cast<omni_term_eol_t>(m_eolCombo->currentData().toInt());
    QByteArray eolBytes;
    if (eol == OMNI_TERM_EOL_CR)        eolBytes = "\r";
    else if (eol == OMNI_TERM_EOL_LF)   eolBytes = "\n";
    else if (eol == OMNI_TERM_EOL_CRLF) eolBytes = "\r\n";
    else                                eolBytes = "\r\n";

    int lineCount = 0;
    while (!f.atEnd()) {
        QByteArray line = f.readLine();
        while (line.endsWith('\n') || line.endsWith('\r')) line.chop(1);
        line.append(eolBytes);
        m_worker->enqueueSend(line, false, 0U, static_cast<uint32_t>(delayMs));
        lineCount++;
    }
    m_terminal->appendSystemMessage(
        QStringLiteral("Queued text file '%1' (%2 lines, %3 ms/line delay).").arg(path).arg(lineCount).arg(delayMs));
}

void MainWindow::onSendBinaryFileClicked()
{
    if (!m_connected) return;
    const QString path = QFileDialog::getOpenFileName(
        this, QStringLiteral("Send Binary File (Raw Bytes)"), QString(),
        QStringLiteral("Binary Files (*.bin *.hex *.dat);;All Files (*)"));
    if (path.isEmpty()) return;

    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) {
        QMessageBox::warning(this, QStringLiteral("Read Failed"), QStringLiteral("Could not open %1").arg(path));
        return;
    }
    const QByteArray data = f.readAll();
    if (data.isEmpty()) return;

    m_terminal->appendSystemMessage(
        QStringLiteral("Transmitting binary file '%1' (%2 bytes)...").arg(path).arg(data.size()));
    m_worker->enqueueSend(data, false, 0U, 0U);
}

void MainWindow::stopCapture()
{
    if (m_captureFile.isOpen()) {
        const QString name = m_captureFile.fileName();
        m_captureFile.flush();
        m_captureFile.close();
        m_terminal->appendSystemMessage(QStringLiteral("Stopped capture to %1").arg(name));
    }
    if (m_actCaptureText) m_actCaptureText->setChecked(false);
    if (m_actCaptureRaw)  m_actCaptureRaw->setChecked(false);
    updateStatusIndicators();
}

void MainWindow::onToggleCaptureTextClicked()
{
    if (m_captureFile.isOpen()) {
        stopCapture();
        return;
    }
    const QString defName = QStringLiteral("capture_%1.txt")
                                .arg(QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd_HHmmss")));
    const QString path = QFileDialog::getSaveFileName(
        this, QStringLiteral("Capture Incoming Text to File"), defName,
        QStringLiteral("Text Log (*.txt *.log);;All Files (*)"));
    if (path.isEmpty()) {
        if (m_actCaptureText) m_actCaptureText->setChecked(false);
        return;
    }
    m_captureFile.setFileName(path);
    if (!m_captureFile.open(QIODevice::WriteOnly | QIODevice::Append)) {
        QMessageBox::warning(this, QStringLiteral("Capture Failed"), QStringLiteral("Cannot open %1").arg(path));
        if (m_actCaptureText) m_actCaptureText->setChecked(false);
        return;
    }
    m_captureRawMode = false;
    if (m_actCaptureText) m_actCaptureText->setChecked(true);
    if (m_actCaptureRaw)  m_actCaptureRaw->setChecked(false);
    m_terminal->appendSystemMessage(QStringLiteral("Capturing incoming text live to %1").arg(path));
    updateStatusIndicators();
}

void MainWindow::onToggleCaptureRawClicked()
{
    if (m_captureFile.isOpen()) {
        stopCapture();
        return;
    }
    const QString defName = QStringLiteral("capture_%1.bin")
                                .arg(QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd_HHmmss")));
    const QString path = QFileDialog::getSaveFileName(
        this, QStringLiteral("Capture Raw RX Binary to File"), defName,
        QStringLiteral("Raw Binary (*.bin);;All Files (*)"));
    if (path.isEmpty()) {
        if (m_actCaptureRaw) m_actCaptureRaw->setChecked(false);
        return;
    }
    m_captureFile.setFileName(path);
    if (!m_captureFile.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        QMessageBox::warning(this, QStringLiteral("Capture Failed"), QStringLiteral("Cannot open %1").arg(path));
        if (m_actCaptureRaw) m_actCaptureRaw->setChecked(false);
        return;
    }
    m_captureRawMode = true;
    if (m_actCaptureRaw)  m_actCaptureRaw->setChecked(true);
    if (m_actCaptureText) m_actCaptureText->setChecked(false);
    m_terminal->appendSystemMessage(QStringLiteral("Capturing raw binary RX bytes live to %1").arg(path));
    updateStatusIndicators();
}

void MainWindow::onSaveLogClicked()
{
    const QString defName = QStringLiteral("hyperterm_log_%1.txt")
                                .arg(QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd_HHmmss")));
    const QString path = QFileDialog::getSaveFileName(
        this, QStringLiteral("Save Terminal Scrollback or Raw RX Buffer"), defName,
        QStringLiteral("Terminal Text Log (*.txt);;Raw RX Binary (*.bin);;All Files (*)"));
    if (path.isEmpty()) return;

    QFile f(path);
    if (!f.open(QIODevice::WriteOnly)) {
        QMessageBox::warning(this, QStringLiteral("Save Failed"), QStringLiteral("Could not write %1").arg(path));
        return;
    }

    if (path.endsWith(QStringLiteral(".bin"), Qt::CaseInsensitive)) {
        f.write(m_rawRxCapture);
        m_terminal->appendSystemMessage(
            QStringLiteral("Saved %1 raw RX bytes to %2").arg(m_rawRxCapture.size()).arg(path));
    } else {
        f.write(m_terminal->toPlainText().toUtf8());
        m_terminal->appendSystemMessage(QStringLiteral("Saved terminal scrollback to %1").arg(path));
    }
}

void MainWindow::onFlushClicked()
{
    if (!m_connected) return;
    m_worker->requestFlush();
}

void MainWindow::onSendBreakClicked()
{
    if (!m_connected) return;
    m_worker->requestSendBreak();
}

void MainWindow::onLoopbackClicked()
{
    if (!m_connected) return;
    if (m_actLoopback) m_actLoopback->setEnabled(false);
    m_worker->requestLoopbackTest();
}

void MainWindow::onDisplayModeChanged(int /*index*/)
{
    m_terminal->setDisplayMode(static_cast<TerminalDisplayMode>(m_displayModeCombo->currentData().toInt()));
    syncMenuChecks();
    updateStatusIndicators();
}

void MainWindow::onThemeChanged(int /*index*/)
{
    m_terminal->setTheme(static_cast<TerminalTheme>(m_themeCombo->currentData().toInt()));
    syncMenuChecks();
}

void MainWindow::onChooseFontClicked()
{
    bool ok = false;
    const QFont chosen = QFontDialog::getFont(&ok, m_terminal->font(), this, QStringLiteral("Choose Terminal Font"));
    if (ok) {
        m_terminal->setTerminalFont(chosen);
    }
}

void MainWindow::onToggleFindBar()
{
    m_findBar->setVisible(true);
    m_findEdit->setFocus();
    m_findEdit->selectAll();
}

void MainWindow::onFindNext()
{
    if (!m_terminal->findInTerminal(m_findEdit->text(), false)) {
        statusBar()->showMessage(QStringLiteral("No match found for '%1'").arg(m_findEdit->text()), 2000);
    }
}

void MainWindow::onFindPrev()
{
    if (!m_terminal->findInTerminal(m_findEdit->text(), true)) {
        statusBar()->showMessage(QStringLiteral("No match found for '%1'").arg(m_findEdit->text()), 2000);
    }
}

void MainWindow::onDecoderModeChanged(int /*index*/)
{
    const auto mode = static_cast<omni_custom_decoder_id_t>(m_decoderCombo->currentData().toInt());
    omni_custom_ctx_init(&m_customCtx, mode);
}

void MainWindow::onRepeatToggled(bool checked)
{
    if (checked) {
        if (!m_connected) {
            m_repeatCheck->setChecked(false);
            return;
        }
        m_repeatTimer->start(m_repeatMsSpin->value());
        onRepeatTimeout();
    } else {
        m_repeatTimer->stop();
    }
}

void MainWindow::onRepeatTimeout()
{
    if (!m_connected) {
        m_repeatTimer->stop();
        m_repeatCheck->setChecked(false);
        return;
    }
    onSendClicked();
}

void MainWindow::onResetCountersClicked()
{
    m_txTotal = 0;
    m_rxTotal = 0;
    updateByteCounters();
}

void MainWindow::onMacroDoubleClicked()
{
    onMacroSendSelected();
}

void MainWindow::onMacroSendSelected()
{
    const int row = m_macroList->currentRow();
    if (row < 0 || row >= m_macros.size()) return;
    const MacroCommand &m = m_macros[row];

    QByteArray payload;
    QString err;
    if (!buildPayloadBytes(m.payload, m.isHex, m.eol, m.crcMode, payload, err)) {
        m_terminal->appendSystemMessage(err, true);
        return;
    }
    transmitPayload(payload);
}

bool MainWindow::editMacroDialog(MacroCommand &macro, const QString &title)
{
    QDialog dlg(this);
    dlg.setWindowTitle(title);
    dlg.setMinimumWidth(420);

    auto *form = new QFormLayout(&dlg);
    auto *edLabel   = new QLineEdit(macro.label, &dlg);
    auto *edPayload = new QLineEdit(macro.payload, &dlg);
    auto *cbFormat  = new QComboBox(&dlg);
    cbFormat->addItem(QStringLiteral("ASCII"), 0);
    cbFormat->addItem(QStringLiteral("HEX"),   1);
    cbFormat->setCurrentIndex(macro.isHex ? 1 : 0);

    auto *cbEol = new QComboBox(&dlg);
    cbEol->addItem(QStringLiteral("None"),  static_cast<int>(OMNI_TERM_EOL_NONE));
    cbEol->addItem(QStringLiteral("CR"),    static_cast<int>(OMNI_TERM_EOL_CR));
    cbEol->addItem(QStringLiteral("LF"),    static_cast<int>(OMNI_TERM_EOL_LF));
    cbEol->addItem(QStringLiteral("CR+LF"), static_cast<int>(OMNI_TERM_EOL_CRLF));
    cbEol->setCurrentIndex(static_cast<int>(macro.eol));

    auto *cbCrc = new QComboBox(&dlg);
    cbCrc->addItem(QStringLiteral("None"),         static_cast<int>(OMNI_TERM_CRC_NONE));
    cbCrc->addItem(QStringLiteral("Modbus CRC16"), static_cast<int>(OMNI_TERM_CRC_MODBUS_LE));
    cbCrc->addItem(QStringLiteral("OSDP CRC16"),   static_cast<int>(OMNI_TERM_CRC_OSDP_LE));
    cbCrc->addItem(QStringLiteral("XOR8"),         static_cast<int>(OMNI_TERM_CRC_XOR8));
    cbCrc->setCurrentIndex(static_cast<int>(macro.crcMode));

    auto *edTip = new QLineEdit(macro.tooltip, &dlg);

    form->addRow(QStringLiteral("Button Name:"), edLabel);
    form->addRow(QStringLiteral("Format:"),      cbFormat);
    form->addRow(QStringLiteral("Payload:"),     edPayload);
    form->addRow(QStringLiteral("Line Ending:"), cbEol);
    form->addRow(QStringLiteral("Append CRC:"),  cbCrc);
    form->addRow(QStringLiteral("Description:"), edTip);

    auto *btns = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dlg);
    form->addRow(btns);
    connect(btns, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    connect(btns, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);

    if (dlg.exec() != QDialog::Accepted) return false;
    if (edLabel->text().trimmed().isEmpty()) return false;

    macro.label   = edLabel->text().trimmed();
    macro.payload = edPayload->text();
    macro.isHex   = (cbFormat->currentIndex() == 1);
    macro.eol     = static_cast<omni_term_eol_t>(cbEol->currentData().toInt());
    macro.crcMode = static_cast<omni_term_crc_t>(cbCrc->currentData().toInt());
    macro.tooltip = edTip->text().trimmed();
    return true;
}

void MainWindow::onMacroAddClicked()
{
    MacroCommand m;
    m.label   = QStringLiteral("Custom Cmd");
    m.payload = QStringLiteral("PING");
    m.isHex   = false;
    m.eol     = OMNI_TERM_EOL_CRLF;
    m.crcMode = OMNI_TERM_CRC_NONE;
    if (editMacroDialog(m, QStringLiteral("Add Custom Macro Command"))) {
        m_macros.append(m);
        refreshMacroList();
    }
}

void MainWindow::onMacroEditClicked()
{
    const int row = m_macroList->currentRow();
    if (row < 0 || row >= m_macros.size()) return;
    if (editMacroDialog(m_macros[row], QStringLiteral("Edit Macro Command"))) {
        refreshMacroList();
        m_macroList->setCurrentRow(row);
    }
}

void MainWindow::onMacroRemoveClicked()
{
    const int row = m_macroList->currentRow();
    if (row < 0 || row >= m_macros.size()) return;
    m_macros.removeAt(row);
    refreshMacroList();
}

void MainWindow::onMacroSaveJsonClicked()
{
    const QString path = QFileDialog::getSaveFileName(
        this, QStringLiteral("Export Custom Macro Bank"), QStringLiteral("omnipy_macros.json"),
        QStringLiteral("JSON File (*.json);;All Files (*)"));
    if (path.isEmpty()) return;

    QJsonArray arr;
    for (const auto &m : m_macros) {
        QJsonObject obj;
        obj[QStringLiteral("label")]   = m.label;
        obj[QStringLiteral("payload")] = m.payload;
        obj[QStringLiteral("isHex")]   = m.isHex;
        obj[QStringLiteral("eol")]     = static_cast<int>(m.eol);
        obj[QStringLiteral("crcMode")] = static_cast<int>(m.crcMode);
        obj[QStringLiteral("tooltip")] = m.tooltip;
        arr.append(obj);
    }

    QFile f(path);
    if (!f.open(QIODevice::WriteOnly)) {
        QMessageBox::warning(this, QStringLiteral("Save Error"), QStringLiteral("Cannot write %1").arg(path));
        return;
    }
    f.write(QJsonDocument(arr).toJson(QJsonDocument::Indented));
    m_terminal->appendSystemMessage(QStringLiteral("Exported %1 macros to %2").arg(m_macros.size()).arg(path));
}

void MainWindow::onMacroLoadJsonClicked()
{
    const QString path = QFileDialog::getOpenFileName(
        this, QStringLiteral("Import Custom Macro Bank"), QString(),
        QStringLiteral("JSON File (*.json);;All Files (*)"));
    if (path.isEmpty()) return;

    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) {
        QMessageBox::warning(this, QStringLiteral("Open Error"), QStringLiteral("Cannot read %1").arg(path));
        return;
    }

    const QJsonDocument doc = QJsonDocument::fromJson(f.readAll());
    if (!doc.isArray()) {
        QMessageBox::warning(this, QStringLiteral("Invalid JSON"), QStringLiteral("Expected a JSON array of macros."));
        return;
    }

    QVector<MacroCommand> loaded;
    for (const auto &v : doc.array()) {
        if (!v.isObject()) continue;
        const QJsonObject obj = v.toObject();
        MacroCommand m;
        m.label   = obj.value(QStringLiteral("label")).toString();
        m.payload = obj.value(QStringLiteral("payload")).toString();
        m.isHex   = obj.value(QStringLiteral("isHex")).toBool(false);
        m.eol     = static_cast<omni_term_eol_t>(obj.value(QStringLiteral("eol")).toInt(0));
        m.crcMode = static_cast<omni_term_crc_t>(obj.value(QStringLiteral("crcMode")).toInt(0));
        m.tooltip = obj.value(QStringLiteral("tooltip")).toString();
        if (!m.label.isEmpty()) loaded.append(m);
    }

    if (!loaded.isEmpty()) {
        m_macros = loaded;
        refreshMacroList();
        m_terminal->appendSystemMessage(QStringLiteral("Imported %1 macros from %2").arg(m_macros.size()).arg(path));
    }
}

void MainWindow::onConnectedChanged(bool connected, const QString &boardVersion, const QString &portSummary)
{
    m_connected = connected;
    if (connected) {
        m_connElapsed.start();
        m_clockTimer->start();
        m_lblConnState->setText(QStringLiteral("● Connected  00:00:00"));
        m_lblConnState->setStyleSheet(QStringLiteral("QLabel { color: #2ea043; font-weight: bold; padding: 1px 6px; }"));
        m_lblConnState->setToolTip(boardVersion);
        m_btnPortStatus->setText(portSummary);
        if (m_directTyping) {
            m_terminal->setFocus();
        }
    } else {
        m_clockTimer->stop();
        m_lblConnState->setText(QStringLiteral("○ Disconnected"));
        m_lblConnState->setStyleSheet(QStringLiteral("QLabel { color: #8b949e; font-weight: bold; padding: 1px 6px; }"));
        m_lblConnState->setToolTip(QString());
    }
    updateControlStates();
    updateWindowTitle();
}

void MainWindow::onConfigApplied(const omni_term_port_cfg_t & /*cfg*/, const QString &portSummary)
{
    m_btnPortStatus->setText(portSummary);
    syncMenuChecks();
}

void MainWindow::onRxReceived(const QByteArray &data)
{
    if (data.isEmpty()) return;
    m_rxTotal += static_cast<uint64_t>(data.size());
    updateByteCounters();
    flashRxLed();

    if (m_rawRxCapture.size() < 4 * 1024 * 1024) {
        m_rawRxCapture.append(data);
    }

    if (m_captureFile.isOpen()) {
        m_captureFile.write(data);
        m_captureFile.flush();
    }

    m_terminal->appendData(data, false);

    /* Feed live RX bytes into custom protocol decoder */
    char decoded[1024] = { 0 };
    const auto port = static_cast<omni_term_port_t>(m_portCombo->currentData().toInt());
    if (omni_custom_on_rx(&m_customCtx, port,
                          reinterpret_cast<const uint8_t *>(data.constData()),
                          static_cast<size_t>(data.size()),
                          decoded, sizeof(decoded))) {
        m_decodedBox->appendPlainText(QString::fromUtf8(decoded).trimmed());
    }
}

void MainWindow::onTxSent(const QByteArray &data)
{
    if (data.isEmpty()) return;
    m_txTotal += static_cast<uint64_t>(data.size());
    updateByteCounters();
    flashTxLed();

    if (m_localEcho) {
        m_terminal->appendData(data, true);
    }
}

void MainWindow::onStatusMessage(const QString &msg)
{
    m_terminal->appendSystemMessage(msg, false);
}

void MainWindow::onErrorOccurred(const QString &err)
{
    updateControlStates();
    m_terminal->appendSystemMessage(err, true);
}

void MainWindow::onLoopbackFinished(bool ok, const QString &detail)
{
    if (m_actLoopback) m_actLoopback->setEnabled(m_connected);
    m_terminal->appendSystemMessage(detail, !ok);
}
