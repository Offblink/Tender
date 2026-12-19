#ifndef NOMINMAX
#define NOMINMAX
#endif

#include "core/TerminalService.h"

#include <windows.h>
#include <consoleapi.h>

#include <QClipboard>
#include <QCoreApplication>
#include <QDir>
#include <QEventLoop>
#include <QFile>
#include <QFileInfo>
#include <QFont>
#include <QFontMetricsF>
#include <QGuiApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMetaObject>
#include <QPainter>
#include <QProcessEnvironment>
#include <QTimer>

#include <algorithm>
#include <vector>

namespace {

QRgb paletteColor(int index)
{
    static const QRgb base[16] = {
        0x0c0c0c, 0xc50f1f, 0x13a10e, 0xc19c00,
        0x0037da, 0x881798, 0x3a96dd, 0xcccccc,
        0x767676, 0xe74856, 0x16c60c, 0xf9f1a5,
        0x3b78ff, 0xb4009e, 0x61d6d6, 0xf2f2f2,
    };
    if (index < 0)
        return base[7];
    if (index < 16)
        return base[index];
    if (index < 232) {
        const int n = index - 16;
        const int r = n / 36;
        const int g = (n / 6) % 6;
        const int b = n % 6;
        auto level = [](int v) { return v == 0 ? 0 : 55 + v * 40; };
        return qRgb(level(r), level(g), level(b));
    }
    const int gray = qMin(255, 8 + (index - 232) * 10);
    return qRgb(gray, gray, gray);
}

QColor resolveColor(const TerminalEmulator::Color &color, bool foreground)
{
    if (color.type == TerminalEmulator::Color::Indexed)
        return QColor::fromRgb(paletteColor(color.index));
    if (color.type == TerminalEmulator::Color::Rgb)
        return QColor::fromRgb(color.rgb);
    return foreground ? QColor(0xcc, 0xcc, 0xcc) : QColor(0x0c, 0x0c, 0x0c);
}

QFont terminalFont(qreal pixelSize)
{
    QFont font;
    font.setFamilies({QStringLiteral("Cascadia Mono"), QStringLiteral("Consolas"),
                      QStringLiteral("Courier New")});
    font.setPixelSize(qMax(6, qRound(pixelSize)));
    font.setStyleHint(QFont::Monospace);
    font.setFixedPitch(true);
    return font;
}

QString quoteArg(QString value)
{
    value.replace(QLatin1Char('"'), QStringLiteral("\\\""));
    return QLatin1Char('"') + value + QLatin1Char('"');
}

QString launchNameFromCommand(const QString &command)
{
    QString t = command.trimmed();
    if (t.isEmpty())
        return QStringLiteral("cmd");
    if (t.startsWith(QLatin1Char('"'))) {
        const int end = t.indexOf(QLatin1Char('"'), 1);
        if (end > 0)
            t = t.mid(1, end - 1);
    } else {
        int i = 0;
        while (i < t.size() && !t.at(i).isSpace())
            ++i;
        t = t.left(i);
    }
    QString base = QFileInfo(t).fileName();
    if (base.endsWith(QStringLiteral(".exe"), Qt::CaseInsensitive))
        base.chop(4);
    if (base.endsWith(QStringLiteral(".cmd"), Qt::CaseInsensitive)
        || base.endsWith(QStringLiteral(".bat"), Qt::CaseInsensitive))
        base.chop(4);
    return base.isEmpty() ? QStringLiteral("终端") : base;
}

} // namespace

TerminalService::TerminalService(QObject *parent)
    : QObject(parent)
{
    // Logical cell metrics at 14px; renderImage scales them by dpr.
    const QFont font = terminalFont(14.0);
    const QFontMetricsF fm(font);
    m_cellWidth = qMax(1.0, fm.horizontalAdvance(QStringLiteral("M")));
    m_cellHeight = qMax(1.0, fm.height());
    m_emulator.setResponder([this](const QByteArray &bytes) { writeInput(bytes); });
}

TerminalService::~TerminalService()
{
    stop();
}

int TerminalService::columns() const
{
    QMutexLocker lock(&m_mutex);
    return m_emulator.cols();
}

int TerminalService::rows() const
{
    QMutexLocker lock(&m_mutex);
    return m_emulator.rows();
}

QString TerminalService::title() const
{
    QMutexLocker lock(&m_mutex);
    return m_title;
}

int TerminalService::scrollOffset() const
{
    QMutexLocker lock(&m_mutex);
    return m_emulator.scrollOffset();
}

int TerminalService::scrollbackCount() const
{
    QMutexLocker lock(&m_mutex);
    return m_emulator.scrollbackCount();
}

void TerminalService::setDpr(qreal dpr)
{
    dpr = qBound(1.0, dpr, 4.0);
    if (qFuzzyCompare(m_dpr + 1.0, dpr + 1.0))
        return;
    m_dpr = dpr;
    emit metricsChanged();
}

void TerminalService::setError(const QString &message)
{
    if (m_error == message)
        return;
    m_error = message;
    emit errorChanged();
}

void TerminalService::writeInput(const QByteArray &bytes)
{
    void *target = m_handoff ? m_handoffPipe : m_hInWrite;
    if (bytes.isEmpty() || !target)
        return;
    DWORD written = 0;
    WriteFile(static_cast<HANDLE>(target), bytes.constData(),
              static_cast<DWORD>(bytes.size()), &written, nullptr);
}

void TerminalService::sendText(const QString &text)
{
    if (text.isEmpty())
        return;
    QByteArray bytes = text.toUtf8();
    if (bytes.contains('\n')) {
        bytes.replace("\r\n", "\r");
        bytes.replace('\n', '\r');
    }
    writeInput(bytes);
}

void TerminalService::pasteClipboard()
{
    if (!QGuiApplication::clipboard())
        return;
    const QString text = QGuiApplication::clipboard()->text();
    if (text.isEmpty())
        return;
    QByteArray bytes = text.toUtf8();
    bytes.replace("\r\n", "\r");
    bytes.replace('\n', '\r');
    bool bracketed = false;
    {
        QMutexLocker lock(&m_mutex);
        bracketed = m_emulator.bracketedPaste();
    }
    if (bracketed)
        writeInput("\x1b[200~" + bytes + "\x1b[201~");
    else
        writeInput(bytes);
}

QString TerminalService::screenText() const
{
    QMutexLocker lock(&m_mutex);
    return m_emulator.screenText();
}

void TerminalService::copyScreenText()
{
    if (QGuiApplication::clipboard())
        QGuiApplication::clipboard()->setText(screenText());
}

void TerminalService::scrollBy(int lines)
{
    {
        QMutexLocker lock(&m_mutex);
        m_emulator.scrollBy(lines);
    }
    emit scrollChanged();
    emit screenChanged();
}

void TerminalService::scrollToBottom()
{
    bool changed = false;
    {
        QMutexLocker lock(&m_mutex);
        changed = m_emulator.scrollOffset() != 0;
        m_emulator.scrollBy(-m_emulator.scrollOffset());
    }
    if (changed) {
        emit scrollChanged();
        emit screenChanged();
    }
}

void TerminalService::start(const QString &directory, const QString &command)
{
    startInternal(directory, command, {});
}

void TerminalService::startWithEnv(const QString &directory, const QString &command,
                                   const QVariantMap &env)
{
    startInternal(directory, command, env);
}

void TerminalService::restart()
{
    startInternal(m_lastDirectory, m_lastCommand, m_lastEnv);
}

void TerminalService::fail(const QString &message)
{
    stop();
    {
        QMutexLocker lock(&m_mutex);
        m_emulator.reset();
        m_title.clear();
    }
    m_launchName.clear();
    setError(message);
    emit titleChanged();
    emit scrollChanged();
    emit screenChanged();
}

void TerminalService::startInternal(const QString &directory, const QString &command,
                                    const QVariantMap &env)
{
    m_lastDirectory = directory;
    m_lastCommand = command;
    m_lastEnv = env;
    stop();
    {
        QMutexLocker lock(&m_mutex);
        m_emulator.reset();
        m_title.clear();
    }
    setError(QString());
    m_launchName.clear();
    emit titleChanged();
    emit scrollChanged();

    const int cols = columns();
    const int rowCount = rows();
    const COORD size{static_cast<SHORT>(qMax(2, cols)), static_cast<SHORT>(qMax(1, rowCount))};

    SECURITY_ATTRIBUTES sa{};
    sa.nLength = sizeof(sa);
    sa.bInheritHandle = TRUE;
    HANDLE hInRead = nullptr;
    HANDLE hInWrite = nullptr;
    HANDLE hOutRead = nullptr;
    HANDLE hOutWrite = nullptr;
    if (!CreatePipe(&hInRead, &hInWrite, &sa, 0)) {
        setError(QStringLiteral("无法创建终端输入管道"));
        return;
    }
    if (!CreatePipe(&hOutRead, &hOutWrite, &sa, 0)) {
        CloseHandle(hInRead);
        CloseHandle(hInWrite);
        setError(QStringLiteral("无法创建终端输出管道"));
        return;
    }
    SetHandleInformation(hInWrite, HANDLE_FLAG_INHERIT, 0);
    SetHandleInformation(hOutRead, HANDLE_FLAG_INHERIT, 0);

    HPCON hpc = nullptr;
    const HRESULT hr = CreatePseudoConsole(size, hInRead, hOutWrite, 0, &hpc);
    if (FAILED(hr) || !hpc) {
        CloseHandle(hInRead);
        CloseHandle(hInWrite);
        CloseHandle(hOutRead);
        CloseHandle(hOutWrite);
        setError(QStringLiteral("无法创建伪控制台（ConPTY 不可用）"));
        return;
    }
    CloseHandle(hInRead);
    CloseHandle(hOutWrite);

    QString cmd = command.trimmed();
    if (cmd.isEmpty()) {
        QString comspec = qEnvironmentVariable("COMSPEC");
        if (comspec.isEmpty())
            comspec = QStringLiteral("C:\\Windows\\System32\\cmd.exe");
        cmd = quoteArg(QDir::toNativeSeparators(comspec)) + QStringLiteral(" /K");
        if (!directory.isEmpty() && QDir(directory).exists()) {
            const QString dir = QDir::toNativeSeparators(QDir(directory).absolutePath());
            cmd += QStringLiteral(" cd /d ") + quoteArg(dir);
        }
    }
    m_launchName = launchNameFromCommand(cmd);
    emit titleChanged();

    std::wstring wcmd = cmd.toStdWString();
    std::vector<wchar_t> cmdBuf(wcmd.begin(), wcmd.end());
    cmdBuf.push_back(L'\0');

    // Optional environment overrides for this session (merged over the
    // inherited environment block, CREATE_UNICODE_ENVIRONMENT).
    std::vector<wchar_t> envBlock;
    LPVOID envPtr = nullptr;
    DWORD procFlags = EXTENDED_STARTUPINFO_PRESENT;
    if (!env.isEmpty()) {
        QProcessEnvironment pe = QProcessEnvironment::systemEnvironment();
        for (auto it = env.constBegin(); it != env.constEnd(); ++it) {
            const QString key = it.key();
            const QStringList existing = pe.keys();
            for (const QString &e : existing) {
                if (e.compare(key, Qt::CaseInsensitive) == 0)
                    pe.remove(e);
            }
            pe.insert(key, it.value().toString());
        }
        const QStringList vars = pe.toStringList();
        for (const QString &kv : vars) {
            const std::wstring w = kv.toStdWString();
            envBlock.insert(envBlock.end(), w.begin(), w.end());
            envBlock.push_back(L'\0');
        }
        envBlock.push_back(L'\0');
        envPtr = envBlock.data();
        procFlags |= CREATE_UNICODE_ENVIRONMENT;
    }

    QString workDir = directory;
    if (workDir.isEmpty() || !QDir(workDir).exists()) {
        workDir = QDir::homePath();
    }
    std::wstring wdir = QDir::toNativeSeparators(QDir(workDir).absolutePath()).toStdWString();

    SIZE_T attrSize = 0;
    InitializeProcThreadAttributeList(nullptr, 1, 0, &attrSize);
    std::vector<BYTE> attrBuffer(attrSize);
    LPPROC_THREAD_ATTRIBUTE_LIST attrList =
        reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(attrBuffer.data());
    bool attrOk = InitializeProcThreadAttributeList(attrList, 1, 0, &attrSize)
        && UpdateProcThreadAttribute(attrList, 0, PROC_THREAD_ATTRIBUTE_PSEUDOCONSOLE, hpc,
                                     sizeof(hpc), nullptr, nullptr);

    STARTUPINFOEXW si{};
    si.StartupInfo.cb = sizeof(STARTUPINFOEXW);
    // The pseudoconsole provides stdin/stdout/stderr; clear inherited handles
    // (otherwise cmd output leaks to the parent console instead of the PTY).
    si.StartupInfo.dwFlags = STARTF_USESTDHANDLES;
    si.StartupInfo.hStdInput = nullptr;
    si.StartupInfo.hStdOutput = nullptr;
    si.StartupInfo.hStdError = nullptr;
    si.lpAttributeList = attrList;
    PROCESS_INFORMATION pi{};
    BOOL created = FALSE;
    if (attrOk) {
        created = CreateProcessW(nullptr, cmdBuf.data(), nullptr, nullptr, FALSE,
                                 procFlags, envPtr, wdir.c_str(),
                                 &si.StartupInfo, &pi);
    }
    DeleteProcThreadAttributeList(attrList);
    if (!created) {
        const DWORD err = GetLastError();
        ClosePseudoConsole(hpc);
        CloseHandle(hInWrite);
        CloseHandle(hOutRead);
        setError(QStringLiteral("无法启动终端进程（错误 %1）").arg(static_cast<qulonglong>(err)));
        return;
    }
    CloseHandle(pi.hThread);

    const int sessionId = ++m_sessionId;
    m_hpc = hpc;
    m_process = pi.hProcess;
    m_hInWrite = hInWrite;
    m_hOutRead = hOutRead;
    m_readerEnded = false;
    m_processExited = false;
    m_exited = false;
    m_running = true;
    m_dirty = false;

    HANDLE outRead = hOutRead;
    m_readerThread = std::thread([this, outRead, sessionId]() {
        char buffer[4096];
        for (;;) {
            DWORD read = 0;
            const BOOL ok = ReadFile(outRead, buffer, sizeof(buffer), &read, nullptr);
            if (!ok || read == 0)
                break;
            QByteArray chunk(buffer, static_cast<int>(read));
            QMetaObject::invokeMethod(
                this, [this, sessionId, chunk]() { onPtyData(sessionId, chunk); },
                Qt::QueuedConnection);
        }
        QMetaObject::invokeMethod(this, [this, sessionId]() { onReaderEnded(sessionId); },
                                  Qt::QueuedConnection);
    });

    HANDLE process = pi.hProcess;
    m_watcherThread = std::thread([this, process, sessionId]() {
        WaitForSingleObject(process, INFINITE);
        DWORD code = 0;
        GetExitCodeProcess(process, &code);
        QMetaObject::invokeMethod(
            this, [this, sessionId, code]() {
                onProcessExited(sessionId, static_cast<quint32>(code));
            },
            Qt::QueuedConnection);
    });

    emit runningChanged();
    emit screenChanged();
}

void TerminalService::closeSessionHandles(bool terminate)
{
    if (m_handoff) {
        HANDLE pipe = static_cast<HANDLE>(m_handoffPipe);
        HANDLE signal = static_cast<HANDLE>(m_signalPipe);
        HANDLE ref = static_cast<HANDLE>(m_refHandle);
        HANDLE server = static_cast<HANDLE>(m_serverProcess);
        HANDLE client = static_cast<HANDLE>(m_process);
        m_handoff = false;
        m_handoffPipe = nullptr;
        m_signalPipe = nullptr;
        m_refHandle = nullptr;
        m_serverProcess = nullptr;
        m_process = nullptr;

        if (pipe) {
            CancelIoEx(pipe, nullptr);
            CloseHandle(pipe);
        }
        if (signal)
            CloseHandle(signal);
        if (ref)
            CloseHandle(ref);
        // Closing the signal/reference handles asks OpenConsole to close the
        // console and send CTRL_CLOSE_EVENT to the client; only force-kill the
        // client if it ignores the close request.
        if (server)
            CloseHandle(server);
        if (client && terminate && m_running) {
            if (WaitForSingleObject(client, 700) == WAIT_TIMEOUT) {
                TerminateProcess(client, 0);
                WaitForSingleObject(client, 1500);
            }
        }
        if (m_readerThread.joinable())
            m_readerThread.join();
        if (m_watcherThread.joinable())
            m_watcherThread.join();
        if (client)
            CloseHandle(client);
        return;
    }
    HANDLE hpc = static_cast<HANDLE>(m_hpc);
    HANDLE process = static_cast<HANDLE>(m_process);
    HANDLE inWrite = static_cast<HANDLE>(m_hInWrite);
    HANDLE outRead = static_cast<HANDLE>(m_hOutRead);
    m_hpc = nullptr;
    m_process = nullptr;
    m_hInWrite = nullptr;
    m_hOutRead = nullptr;

    if (inWrite)
        CloseHandle(inWrite);
    if (process) {
        if (terminate && m_running) {
            TerminateProcess(process, 0);
            WaitForSingleObject(process, 1500);
        }
    }
    if (hpc)
        ClosePseudoConsole(static_cast<HPCON>(hpc));
    if (outRead) {
        CancelIoEx(outRead, nullptr);
        CloseHandle(outRead);
    }
    if (m_readerThread.joinable())
        m_readerThread.join();
    if (m_watcherThread.joinable())
        m_watcherThread.join();
    if (process)
        CloseHandle(process);
}

void TerminalService::stop()
{
    const bool wasRunning = m_running;
    const int sessionId = ++m_sessionId; // invalidate queued callbacks
    Q_UNUSED(sessionId);
    if (m_hpc || m_process || m_hInWrite || m_hOutRead || m_handoff
        || m_handoffPipe || m_signalPipe || m_refHandle || m_serverProcess
        || m_readerThread.joinable() || m_watcherThread.joinable()) {
        closeSessionHandles(true);
    }
    m_running = false;
    m_exited = false;
    m_readerEnded = true;
    m_processExited = true;
    if (wasRunning)
        emit runningChanged();
}

void TerminalService::onPtyData(int sessionId, const QByteArray &data)
{
    if (sessionId != m_sessionId)
        return;
    bool titleChangedNow = false;
    bool scrollChangedNow = false;
    {
        QMutexLocker lock(&m_mutex);
        const int oldScroll = m_emulator.scrollOffset();
        const int oldBack = m_emulator.scrollbackCount();
        m_emulator.feed(data);
        if (m_emulator.title() != m_title) {
            m_title = m_emulator.title();
            titleChangedNow = true;
        }
        if (m_emulator.scrollOffset() != oldScroll
            || m_emulator.scrollbackCount() != oldBack)
            scrollChangedNow = true;
    }
    if (titleChangedNow) {
        m_pendingTitle = true;
        emit titleChanged();
    }
    if (scrollChangedNow) {
        m_pendingScroll = true;
        emit scrollChanged();
    }
    m_dirty = true;
    if (!m_flushScheduled) {
        m_flushScheduled = true;
        QTimer::singleShot(16, this, [this]() { flushScreen(); });
    }
}

void TerminalService::flushScreen()
{
    m_flushScheduled = false;
    if (!m_dirty)
        return;
    m_dirty = false;
    ++m_revision;
    emit screenChanged();
}

void TerminalService::onReaderEnded(int sessionId)
{
    if (sessionId != m_sessionId)
        return;
    if (!m_readerEnded) {
        m_readerEnded = true;
        if (m_processExited)
            maybeFinish();
    }
}

void TerminalService::onProcessExited(int sessionId, quint32 exitCode)
{
    if (sessionId != m_sessionId)
        return;
    Q_UNUSED(exitCode);
    m_processExited = true;
    m_running = false;
    m_exited = true;
    emit runningChanged();
    maybeFinish();
}

void TerminalService::maybeFinish()
{
    if (!m_processExited)
        return;
    // conhost keeps the output pipe open until ClosePseudoConsole even after
    // the child exits. Give the reader a short drain window, then force the
    // pseudoconsole closed and reap the threads.
    QTimer::singleShot(120, this, [this]() {
        if (!m_processExited)
            return;
        if (m_hpc || m_hInWrite || m_hOutRead || m_handoff || m_handoffPipe
            || m_signalPipe || m_refHandle || m_serverProcess
            || m_readerThread.joinable() || m_watcherThread.joinable()) {
            closeSessionHandles(false);
            m_readerEnded = true;
            m_dirty = true;
            if (!m_flushScheduled) {
                m_flushScheduled = true;
                QTimer::singleShot(0, this, [this]() { flushScreen(); });
            }
            emit runningChanged();
        }
    });
}

void TerminalService::attachHandoff(quintptr pipeHandle, quintptr signalHandle,
                                    quintptr referenceHandle, quintptr serverProcess,
                                    quintptr clientProcess, const QString &startupTitle)
{
    stop();
    {
        QMutexLocker lock(&m_mutex);
        m_emulator.reset();
        m_title.clear();
    }
    setError(QString());
    m_handoff = true;
    m_handoffPipe = reinterpret_cast<void *>(pipeHandle);
    m_signalPipe = reinterpret_cast<void *>(signalHandle);
    m_refHandle = reinterpret_cast<void *>(referenceHandle);
    m_serverProcess = reinterpret_cast<void *>(serverProcess);
    m_process = reinterpret_cast<void *>(clientProcess);
    m_lastDirectory.clear();
    m_lastCommand.clear();
    m_lastEnv.clear();
    m_launchName = startupTitle.trimmed();
    HANDLE client = static_cast<HANDLE>(m_process);
    if (client) {
        wchar_t path[MAX_PATH] = {};
        DWORD sz = MAX_PATH;
        if (QueryFullProcessImageNameW(client, 0, path, &sz)) {
            QString name = QFileInfo(QString::fromWCharArray(path)).fileName();
            if (name.endsWith(QStringLiteral(".exe"), Qt::CaseInsensitive))
                name.chop(4);
            if (!name.isEmpty())
                m_launchName = name;
        }
    }
    if (m_launchName.isEmpty())
        m_launchName = QStringLiteral("终端");
    emit titleChanged();
    emit scrollChanged();

    const int cols = columns();
    const int rowCount = rows();
    if (m_handoff && m_signalPipe) {
        const unsigned short packet[3] = {8u, static_cast<unsigned short>(qMax(2, cols)),
                                          static_cast<unsigned short>(qMax(1, rowCount))};
        DWORD written = 0;
        WriteFile(static_cast<HANDLE>(m_signalPipe), packet, sizeof(packet), &written, nullptr);
    }

    const int sessionId = ++m_sessionId;
    m_readerEnded = false;
    m_processExited = false;
    m_exited = false;
    m_running = true;
    m_dirty = false;

    // The handoff pipe is a duplex byte pipe created with FILE_FLAG_OVERLAPPED
    // on the OpenConsole side, so use OVERLAPPED reads here as well.
    HANDLE readHandle = static_cast<HANDLE>(m_handoffPipe);
    m_readerThread = std::thread([this, readHandle, sessionId]() {
        HANDLE ev = CreateEventW(nullptr, TRUE, FALSE, nullptr);
        OVERLAPPED ov{};
        ov.hEvent = ev;
        char buffer[16384];
        for (;;) {
            DWORD read = 0;
            ResetEvent(ev);
            const BOOL ok = ReadFile(readHandle, buffer, sizeof(buffer), &read, &ov);
            if (!ok) {
                const DWORD err = GetLastError();
                if (err == ERROR_IO_PENDING) {
                    const DWORD waited = WaitForSingleObject(ev, INFINITE);
                    if (waited != WAIT_OBJECT_0)
                        break;
                    if (!GetOverlappedResult(readHandle, &ov, &read, FALSE))
                        break;
                } else {
                    break;
                }
            }
            if (read == 0)
                break;
            QByteArray chunk(buffer, static_cast<int>(read));
            QMetaObject::invokeMethod(
                this, [this, sessionId, chunk]() { onPtyData(sessionId, chunk); },
                Qt::QueuedConnection);
        }
        if (ev)
            CloseHandle(ev);
        QMetaObject::invokeMethod(this, [this, sessionId]() { onReaderEnded(sessionId); },
                                  Qt::QueuedConnection);
    });

    HANDLE process = static_cast<HANDLE>(m_process);
    m_watcherThread = std::thread([this, process, sessionId]() {
        if (process)
            WaitForSingleObject(process, INFINITE);
        QMetaObject::invokeMethod(
            this, [this, sessionId]() { onProcessExited(sessionId, 0); },
            Qt::QueuedConnection);
    });

    emit runningChanged();
    emit screenChanged();
}

void TerminalService::resize(int cols, int rows)
{
    cols = qMax(2, cols);
    rows = qMax(1, rows);
    bool changed = false;
    {
        QMutexLocker lock(&m_mutex);
        if (cols != m_emulator.cols() || rows != m_emulator.rows()) {
            m_emulator.resize(cols, rows);
            changed = true;
        }
    }
    if (m_handoff && m_signalPipe && m_running) {
        // winconpty wire format: (PTY_SIGNAL_RESIZE_WINDOW=8, cols, rows) in
        // three unsigned shorts written to the signal pipe.
        const unsigned short packet[3] = {8u, static_cast<unsigned short>(cols),
                                          static_cast<unsigned short>(rows)};
        DWORD written = 0;
        WriteFile(static_cast<HANDLE>(m_signalPipe), packet, sizeof(packet), &written, nullptr);
    } else if (m_hpc && m_running) {
        const COORD size{static_cast<SHORT>(cols), static_cast<SHORT>(rows)};
        ResizePseudoConsole(static_cast<HPCON>(m_hpc), size);
    }
    if (changed) {
        emit sizeChanged();
        emit screenChanged();
    }
}

bool TerminalService::handleKey(int key, int modifiers, const QString &text)
{
    if (!m_running)
        return false;
    const bool ctrl = (modifiers & Qt::ControlModifier) != 0;
    const bool alt = (modifiers & Qt::AltModifier) != 0;
    const bool shift = (modifiers & Qt::ShiftModifier) != 0;
    bool appCursor = false;
    {
        QMutexLocker lock(&m_mutex);
        appCursor = m_emulator.appCursorKeys();
    }

    auto csiCursor = [&](char finalChar) -> QByteArray {
        const int mod = 1 + (shift ? 1 : 0) + (alt ? 2 : 0) + (ctrl ? 4 : 0);
        if (mod == 1) {
            if (appCursor)
                return QByteArray("\x1bO") + finalChar;
            return QByteArray("\x1b[") + finalChar;
        }
        return QByteArray("\x1b[1;") + QByteArray::number(mod) + finalChar;
    };

    if (key >= Qt::Key_A && key <= Qt::Key_Z) {
        if (ctrl && key == Qt::Key_V) {
            pasteClipboard();
            return true;
        }
        if (ctrl && key == Qt::Key_C && shift) {
            copyScreenText();
            return true;
        }
        if (ctrl) {
            const int code = key - Qt::Key_A + 1;
            if (code <= 26) {
                writeInput(QByteArray(1, static_cast<char>(code)));
            } else {
                writeInput(QByteArray(1, static_cast<char>(key & 0x1F)));
            }
            return true;
        }
        if (alt) {
            if (!text.isEmpty())
                writeInput(QByteArray("\x1b") + text.toUtf8());
            return true;
        }
        if (!text.isEmpty()) {
            writeInput(text.toUtf8());
            return true;
        }
    }

    switch (key) {
    case Qt::Key_Return:
    case Qt::Key_Enter:
        writeInput("\r");
        return true;
    case Qt::Key_Backspace:
        writeInput(ctrl ? QByteArray("\x08") : QByteArray("\x7f"));
        return true;
    case Qt::Key_Tab:
    case Qt::Key_Backtab:
        writeInput(shift ? QByteArray("\x1b[Z") : QByteArray("\t"));
        return true;
    case Qt::Key_Escape:
        writeInput("\x1b");
        return true;
    case Qt::Key_Up:
        if (ctrl && shift) {
            scrollBy(3);
            return true;
        }
        writeInput(csiCursor('A'));
        return true;
    case Qt::Key_Down:
        if (ctrl && shift) {
            scrollBy(-3);
            return true;
        }
        writeInput(csiCursor('B'));
        return true;
    case Qt::Key_Right:
        writeInput(csiCursor('C'));
        return true;
    case Qt::Key_Left:
        writeInput(csiCursor('D'));
        return true;
    case Qt::Key_Home:
        writeInput(csiCursor('H'));
        return true;
    case Qt::Key_End:
        writeInput(csiCursor('F'));
        return true;
    case Qt::Key_PageUp:
        scrollBy(12);
        return true;
    case Qt::Key_PageDown:
        scrollBy(-12);
        return true;
    case Qt::Key_Insert:
        writeInput("\x1b[2~");
        return true;
    case Qt::Key_Delete:
        writeInput("\x1b[3~");
        return true;
    case Qt::Key_F1: writeInput("\x1bOP"); return true;
    case Qt::Key_F2: writeInput("\x1bOQ"); return true;
    case Qt::Key_F3: writeInput("\x1bOR"); return true;
    case Qt::Key_F4: writeInput("\x1bOS"); return true;
    case Qt::Key_F5: writeInput("\x1b[15~"); return true;
    case Qt::Key_F6: writeInput("\x1b[17~"); return true;
    case Qt::Key_F7: writeInput("\x1b[18~"); return true;
    case Qt::Key_F8: writeInput("\x1b[19~"); return true;
    case Qt::Key_F9: writeInput("\x1b[20~"); return true;
    case Qt::Key_F10: writeInput("\x1b[21~"); return true;
    case Qt::Key_F11: writeInput("\x1b[23~"); return true;
    case Qt::Key_F12: writeInput("\x1b[24~"); return true;
    default:
        break;
    }

    if (!text.isEmpty()) {
        if (alt)
            writeInput(QByteArray("\x1b") + text.toUtf8());
        else
            writeInput(text.toUtf8());
        return true;
    }
    return false;
}

QImage TerminalService::renderImage(qreal dpr) const
{
    dpr = qBound(1.0, dpr, 4.0);
    QMutexLocker lock(&m_mutex);
    const int cols = m_emulator.cols();
    const int rows = m_emulator.rows();
    const qreal cellW = m_cellWidth * dpr;
    const qreal cellH = m_cellHeight * dpr;
    const int imgW = qMax(1, static_cast<int>(std::lround(cols * cellW)));
    const int imgH = qMax(1, static_cast<int>(std::lround(rows * cellH)));

    QImage image(imgW, imgH, QImage::Format_RGB32);
    const QColor defaultBg(0x0c, 0x0c, 0x0c);
    image.fill(defaultBg);

    QPainter painter(&image);
    painter.setRenderHint(QPainter::TextAntialiasing, true);
    const QFont regular = terminalFont(14.0 * dpr);
    QFont bold = regular;
    bold.setBold(true);
    QFont italic = regular;
    italic.setItalic(true);
    QFont boldItalic = bold;
    boldItalic.setItalic(true);

    for (int r = 0; r < rows; ++r) {
        const TerminalEmulator::CellRow &row = m_emulator.displayRow(r);
        for (int c = 0; c < cols; ++c) {
            if (c >= static_cast<int>(row.size()))
                break;
            const TerminalEmulator::Cell &cell = row[static_cast<size_t>(c)];
            if (cell.cont)
                continue;
            QColor fg = resolveColor(cell.fg, true);
            QColor bg = resolveColor(cell.bg, false);
            if (cell.inverse)
                std::swap(fg, bg);
            if (cell.dim)
                fg = QColor((fg.red() + bg.red()) / 2, (fg.green() + bg.green()) / 2,
                            (fg.blue() + bg.blue()) / 2);
            const qreal x = c * cellW;
            const qreal y = r * cellH;
            const qreal w = cellW * (cell.wide ? 2.0 : 1.0);
            if (bg != defaultBg)
                painter.fillRect(QRectF(x, y, w, cellH), bg);
            if (cell.underline) {
                painter.setPen(QPen(fg, qMax(1.0, dpr)));
                painter.drawLine(QPointF(x, y + cellH - dpr * 1.5),
                                 QPointF(x + w, y + cellH - dpr * 1.5));
            }
            if (!cell.text.isEmpty() && cell.text != QStringLiteral(" ")) {
                const QFont *font = &regular;
                if (cell.bold && cell.italic)
                    font = &boldItalic;
                else if (cell.bold)
                    font = &bold;
                else if (cell.italic)
                    font = &italic;
                painter.setFont(*font);
                painter.setPen(fg);
                painter.drawText(QRectF(x, y, w, cellH),
                                 Qt::AlignLeft | Qt::AlignVCenter, cell.text);
            }
        }
    }

    if (m_emulator.cursorVisible()) {
        const int cr = m_emulator.cursorRow();
        const int cc = m_emulator.cursorCol();
        if (cr >= 0 && cr < rows && cc >= 0 && cc < cols) {
            const TerminalEmulator::CellRow &row = m_emulator.displayRow(cr);
            bool wide = cc < static_cast<int>(row.size())
                && row[static_cast<size_t>(cc)].wide;
            const qreal x = cc * cellW;
            const qreal y = cr * cellH;
            const qreal w = cellW * (wide ? 2.0 : 1.0);
            const QColor cursor(0xe6, 0xe6, 0xe6);
            painter.fillRect(QRectF(x, y, w, cellH), cursor);
            if (cc < static_cast<int>(row.size())) {
                const TerminalEmulator::Cell &cell = row[static_cast<size_t>(cc)];
                if (!cell.text.isEmpty() && cell.text != QStringLiteral(" ")) {
                    painter.setFont(cell.bold ? bold : regular);
                    painter.setPen(QColor(0x0c, 0x0c, 0x0c));
                    painter.drawText(QRectF(x, y, w, cellH),
                                     Qt::AlignLeft | Qt::AlignVCenter, cell.text);
                }
            }
        }
    }
    painter.end();
    return image;
}

TerminalImageProvider::TerminalImageProvider(TerminalService *service)
    : QQuickImageProvider(QQuickImageProvider::Image)
    , m_service(service)
{
}

QImage TerminalImageProvider::requestImage(const QString &id, QSize *size,
                                           const QSize &requestedSize)
{
    Q_UNUSED(id);
    Q_UNUSED(requestedSize);
    if (!m_service)
        return {};
    const QImage image = m_service->renderImage(m_service->dpr());
    if (size)
        *size = image.size();
    return image;
}

bool TerminalService::probeToFile(const QString &outFile, const QString &command,
                                  const QString &input, int timeoutMs, QString *errorOut)
{
    TerminalService service;
    service.resize(100, 30);
    QEventLoop loop;
    bool finished = false;
    QObject::connect(&service, &TerminalService::runningChanged, &loop, [&]() {
        if (service.exited() && !finished) {
            finished = true;
            QTimer::singleShot(120, &loop, &QEventLoop::quit);
        }
    });
    QTimer timeout;
    timeout.setSingleShot(true);
    QObject::connect(&timeout, &QTimer::timeout, &loop, &QEventLoop::quit);
    service.start(QDir::currentPath(), command);
    if (!service.error().isEmpty()) {
        if (errorOut)
            *errorOut = service.error();
        return false;
    }
    if (!input.isEmpty()) {
        const QString text = input;
        QTimer::singleShot(350, &service, [&service, text]() { service.sendText(text); });
    }
    timeout.start(timeoutMs);
    loop.exec();
    const QString text = service.screenText();
    QJsonObject root;
    root.insert(QStringLiteral("ok"), !text.trimmed().isEmpty());
    root.insert(QStringLiteral("error"), service.error());
    root.insert(QStringLiteral("running"), service.running());
    root.insert(QStringLiteral("exited"), service.exited());
    root.insert(QStringLiteral("columns"), service.columns());
    root.insert(QStringLiteral("rows"), service.rows());
    root.insert(QStringLiteral("title"), service.title());
    root.insert(QStringLiteral("screenText"), text);
    root.insert(QStringLiteral("lines"), QJsonArray::fromStringList(text.split(QLatin1Char('\n'))));
    service.stop();
    QFile out(outFile);
    if (!out.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text)) {
        if (errorOut)
            *errorOut = QStringLiteral("无法写入探针输出");
        return false;
    }
    out.write(QJsonDocument(root).toJson(QJsonDocument::Indented));
    return !text.trimmed().isEmpty();
}
