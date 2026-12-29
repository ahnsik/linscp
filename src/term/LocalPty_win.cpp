#include "term/LocalPty.h"

#include <QDir>
#include <QPointer>
#include <QWinEventNotifier>

#include <windows.h>

#include <atomic>
#include <string>
#include <thread>
#include <vector>

#ifndef PROC_THREAD_ATTRIBUTE_PSEUDOCONSOLE
#  define PROC_THREAD_ATTRIBUTE_PSEUDOCONSOLE 0x00020016
#endif

namespace {

// ConPTY entry points are resolved at run time so the binary still starts
// (without a local terminal) on Windows versions older than 10 1809.
using PconHandle = void *;
using CreatePseudoConsoleFn = HRESULT(WINAPI *)(COORD, HANDLE, HANDLE, DWORD, PconHandle *);
using ResizePseudoConsoleFn = HRESULT(WINAPI *)(PconHandle, COORD);
using ClosePseudoConsoleFn  = void(WINAPI *)(PconHandle);

struct ConPtyApi {
    CreatePseudoConsoleFn create = nullptr;
    ResizePseudoConsoleFn resize = nullptr;
    ClosePseudoConsoleFn  close  = nullptr;
    bool ok() const { return create && resize && close; }
};

const ConPtyApi &api()
{
    static const ConPtyApi a = [] {
        ConPtyApi r;
        if (HMODULE k = ::GetModuleHandleW(L"kernel32.dll")) {
            r.create = reinterpret_cast<CreatePseudoConsoleFn>(reinterpret_cast<void *>(::GetProcAddress(k, "CreatePseudoConsole")));
            r.resize = reinterpret_cast<ResizePseudoConsoleFn>(reinterpret_cast<void *>(::GetProcAddress(k, "ResizePseudoConsole")));
            r.close  = reinterpret_cast<ClosePseudoConsoleFn>(reinterpret_cast<void *>(::GetProcAddress(k, "ClosePseudoConsole")));
        }
        return r;
    }();
    return a;
}

COORD makeCoord(int cols, int rows)
{
    COORD c;
    c.X = static_cast<SHORT>(cols);
    c.Y = static_cast<SHORT>(rows);
    return c;
}

} // namespace

struct LocalPty::Impl {
    PconHandle          hpc = nullptr;
    HANDLE              inWrite = nullptr;
    HANDLE              outRead = nullptr;
    PROCESS_INFORMATION pi{};
    std::thread         reader;
    QWinEventNotifier  *exitNotifier = nullptr;
    bool                done = false;
};

LocalPty::LocalPty(const QString &workDir, QObject *parent)
    : TerminalBackend(parent), d(std::make_unique<Impl>()), m_workDir(workDir)
{
}

LocalPty::~LocalPty()
{
    if (d->exitNotifier)
        d->exitNotifier->setEnabled(false);
    if (d->hpc)
        api().close(d->hpc);          // ends the console; the reader sees a broken pipe
    if (d->inWrite)
        ::CloseHandle(d->inWrite);
    if (d->reader.joinable())
        d->reader.join();
    if (d->outRead)
        ::CloseHandle(d->outRead);
    if (d->pi.hProcess) {
        if (::WaitForSingleObject(d->pi.hProcess, 0) == WAIT_TIMEOUT)
            ::TerminateProcess(d->pi.hProcess, 0);
        ::CloseHandle(d->pi.hProcess);
    }
    if (d->pi.hThread)
        ::CloseHandle(d->pi.hThread);
}

bool LocalPty::start(int cols, int rows, QString *error)
{
    if (!api().ok()) {
        if (error) *error = QStringLiteral("로컬 터미널에는 Windows 10 1809 이상(ConPTY)이 필요합니다.");
        return false;
    }

    HANDLE inRead = nullptr, outWrite = nullptr;
    if (!::CreatePipe(&inRead, &d->inWrite, nullptr, 0) || !::CreatePipe(&d->outRead, &outWrite, nullptr, 0)) {
        if (error) *error = QStringLiteral("파이프를 만들 수 없습니다.");
        return false;
    }
    const HRESULT hr = api().create(makeCoord(cols, rows), inRead, outWrite, 0, &d->hpc);
    ::CloseHandle(inRead);
    ::CloseHandle(outWrite);
    if (FAILED(hr)) {
        d->hpc = nullptr;
        if (error) *error = QStringLiteral("의사 콘솔(ConPTY)을 만들 수 없습니다 (0x%1).").arg(static_cast<quint32>(hr), 8, 16, QLatin1Char('0'));
        return false;
    }

    SIZE_T attrSize = 0;
    ::InitializeProcThreadAttributeList(nullptr, 1, 0, &attrSize);
    std::vector<char> attrBuf(attrSize);
    STARTUPINFOEXW si{};
    si.StartupInfo.cb = sizeof(STARTUPINFOEXW);
    si.StartupInfo.dwFlags = STARTF_USESTDHANDLES;     // do not leak our own std handles to the child
    si.lpAttributeList = reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(attrBuf.data());
    if (!::InitializeProcThreadAttributeList(si.lpAttributeList, 1, 0, &attrSize)
        || !::UpdateProcThreadAttribute(si.lpAttributeList, 0, PROC_THREAD_ATTRIBUTE_PSEUDOCONSOLE, d->hpc,
                                        sizeof(PconHandle), nullptr, nullptr)) {
        if (error) *error = QStringLiteral("프로세스 속성을 설정할 수 없습니다.");
        return false;
    }

    QString shell = qEnvironmentVariable("LINSCP_SHELL");
    if (shell.isEmpty())
        shell = QStringLiteral("powershell.exe -NoLogo");
    std::wstring cmd = shell.toStdWString();
    const std::wstring dir = QDir::toNativeSeparators(m_workDir.isEmpty() ? QDir::homePath() : m_workDir).toStdWString();

    const BOOL ok = ::CreateProcessW(nullptr, cmd.data(), nullptr, nullptr, FALSE,
                                     EXTENDED_STARTUPINFO_PRESENT | CREATE_UNICODE_ENVIRONMENT, nullptr,
                                     dir.c_str(), &si.StartupInfo, &d->pi);
    ::DeleteProcThreadAttributeList(si.lpAttributeList);
    if (!ok) {
        if (error) *error = QStringLiteral("셸을 실행할 수 없습니다: %1").arg(shell);
        return false;
    }

    // Reader thread: blocking ReadFile on the ConPTY output pipe.
    QPointer<LocalPty> self(this);
    HANDLE outRead = d->outRead;
    d->reader = std::thread([self, outRead, this] {
        char buf[16384];
        for (;;) {
            DWORD n = 0;
            if (!::ReadFile(outRead, buf, sizeof buf, &n, nullptr) || n == 0)
                break;
            const QByteArray data(buf, static_cast<int>(n));
            QMetaObject::invokeMethod(this, [self, data] {
                if (self)
                    Q_EMIT self->dataReceived(data);
            }, Qt::QueuedConnection);
        }
    });

    d->exitNotifier = new QWinEventNotifier(d->pi.hProcess, this);
    connect(d->exitNotifier, &QWinEventNotifier::activated, this, [this] {
        d->exitNotifier->setEnabled(false);
        DWORD code = 0;
        ::GetExitCodeProcess(d->pi.hProcess, &code);
        if (!d->done) {
            d->done = true;
            Q_EMIT finished(QStringLiteral("셸이 종료되었습니다 (종료 코드 %1).").arg(code));
        }
    });
    return true;
}

void LocalPty::write(const QByteArray &data)
{
    if (!d->inWrite)
        return;
    const char *p = data.constData();
    DWORD left = static_cast<DWORD>(data.size());
    while (left > 0) {
        DWORD written = 0;
        if (!::WriteFile(d->inWrite, p, left, &written, nullptr) || written == 0)
            break;
        p += written;
        left -= written;
    }
}

void LocalPty::resize(int cols, int rows)
{
    if (d->hpc)
        api().resize(d->hpc, makeCoord(cols, rows));
}
