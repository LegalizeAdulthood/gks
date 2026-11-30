#include <gks/hp1350a_serial.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <thread>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#else
#include <fcntl.h>
#include <poll.h>
#include <sys/ioctl.h>
#include <termios.h>
#include <unistd.h>
#endif

namespace
{
using Milliseconds = std::chrono::milliseconds;
using Clock = std::chrono::steady_clock;

constexpr Milliseconds writeTimeout{1000};
// 01350-90904, table 3-7: memory commands can take two refresh cycles.
// Allow two cycles of 2,048 long vectors at 48 microseconds each.
constexpr Milliseconds memoryCommandTime{200};

Milliseconds wireTime(std::size_t bytes, Gint baud)
{
    constexpr long long millisecondsPerCharacterAtOneBaud = 12000;
    return Milliseconds((static_cast<long long>(bytes) * millisecondsPerCharacterAtOneBaud + baud - 1) / baud);
}

class SerialPort : public gks::Hp1350aSerialSink
{
public:
    explicit SerialPort(std::string_view path);
    ~SerialPort() override;
    bool isOpen() const { return baud > 0; }
    gks::TerminalWriteResult writeSome(std::string_view bytes) override;

    bool waitForMemoryCommand() override
    {
        std::optional<std::size_t> queued = bytesInOutputQueue();
        if (!queued)
        {
            return false;
        }

        const Clock::time_point deadline = Clock::now() + wireTime(*queued, baud) + writeTimeout;
        while (*queued != 0)
        {
            if (Clock::now() >= deadline)
            {
                return false;
            }
            std::this_thread::sleep_for(Milliseconds(2));
            queued = bytesInOutputQueue();
            if (!queued)
            {
                return false;
            }
        }
        std::this_thread::sleep_for(wireTime(1, baud) + memoryCommandTime);
        return true;
    }

private:
    std::optional<std::size_t> bytesInOutputQueue() const;

    Gint baud = 0;
#ifdef _WIN32
    HANDLE handle = INVALID_HANDLE_VALUE;
    DCB savedSettings{};
    COMMTIMEOUTS savedTimeouts{};
    bool settingsChanged = false;
#else
    int descriptor = -1;
    termios savedSettings{};
#endif
};

#ifdef _WIN32
SerialPort::SerialPort(std::string_view path)
{
    const std::string name = path.substr(0, 4) == R"(\\.\)"
        ? std::string(path) : std::string(R"(\\.\)") + std::string(path);
    handle = CreateFileA(name.c_str(), GENERIC_READ | GENERIC_WRITE, 0,
        nullptr, OPEN_EXISTING, 0, nullptr);
    savedSettings.DCBlength = sizeof(savedSettings);
    if (handle == INVALID_HANDLE_VALUE || !GetCommState(handle, &savedSettings)
        || !GetCommTimeouts(handle, &savedTimeouts)
        || savedSettings.BaudRate < 110 || savedSettings.BaudRate > 9600)
    {
        return;
    }
    DCB settings = savedSettings;
    settings.fBinary = TRUE;
    settings.fOutX = FALSE;
    settings.fInX = FALSE;
    if (!SetCommState(handle, &settings))
    {
        return;
    }
    settingsChanged = true;
    const Gint rate = static_cast<Gint>(settings.BaudRate);
    COMMTIMEOUTS timeouts = savedTimeouts;
    timeouts.WriteTotalTimeoutConstant = static_cast<DWORD>(writeTimeout.count());
    timeouts.WriteTotalTimeoutMultiplier = static_cast<DWORD>(wireTime(1, rate).count());
    if (SetCommTimeouts(handle, &timeouts))
    {
        baud = rate;
    }
}

SerialPort::~SerialPort()
{
    if (handle != INVALID_HANDLE_VALUE)
    {
        if (settingsChanged)
        {
            SetCommState(handle, &savedSettings);
            SetCommTimeouts(handle, &savedTimeouts);
        }
        CloseHandle(handle);
    }
}

gks::TerminalWriteResult SerialPort::writeSome(std::string_view bytes)
{
    DWORD written = 0;
    const DWORD count = static_cast<DWORD>(std::min<std::size_t>(bytes.size(), MAXDWORD));
    const bool complete = WriteFile(handle, bytes.data(), count, &written, nullptr) != FALSE;
    return {written, !complete};
}

std::optional<std::size_t> SerialPort::bytesInOutputQueue() const
{
    COMSTAT status{};
    DWORD errors = 0;
    if (!ClearCommError(handle, &errors, &status))
    {
        return std::nullopt;
    }
    return status.cbOutQue;
}
#else
SerialPort::SerialPort(std::string_view path)
{
    const std::string name(path);
    descriptor = open(name.c_str(), O_WRONLY | O_NONBLOCK | O_NOCTTY);
    if (descriptor < 0 || tcgetattr(descriptor, &savedSettings) != 0)
    {
        return;
    }
    struct SerialRate
    {
        speed_t selector;
        Gint baud;
    };
    constexpr std::array<SerialRate, 9> rates{{{B110, 110}, {B150, 150}, {B300, 300},
        {B600, 600}, {B1200, 1200}, {B1800, 1800}, {B2400, 2400}, {B4800, 4800}, {B9600, 9600}}};
    const speed_t speed = cfgetospeed(&savedSettings);
    const auto rate = std::find_if(rates.begin(), rates.end(),
        [speed](const SerialRate &entry) { return entry.selector == speed; });
    termios settings = savedSettings;
    settings.c_iflag &= ~(IXON | IXOFF | IXANY);
    settings.c_oflag &= ~OPOST;
    if (rate != rates.end() && tcsetattr(descriptor, TCSANOW, &settings) == 0)
    {
        baud = rate->baud;
    }
}

SerialPort::~SerialPort()
{
    if (descriptor >= 0)
    {
        if (isOpen())
        {
            tcsetattr(descriptor, TCSANOW, &savedSettings);
        }
        close(descriptor);
    }
}

gks::TerminalWriteResult SerialPort::writeSome(std::string_view bytes)
{
    pollfd ready{descriptor, POLLOUT, 0};
    if (poll(&ready, 1, static_cast<int>(writeTimeout.count())) <= 0
        || (ready.revents & POLLOUT) == 0)
    {
        return {0, true};
    }
    const ssize_t count = write(descriptor, bytes.data(), bytes.size());
    if (count <= 0)
    {
        return {0, true};
    }
    return {static_cast<std::size_t>(count), false};
}

std::optional<std::size_t> SerialPort::bytesInOutputQueue() const
{
    int bytes = 0;
    if (ioctl(descriptor, TIOCOUTQ, &bytes) < 0 || bytes < 0)
    {
        return std::nullopt;
    }
    return static_cast<std::size_t>(bytes);
}
#endif

bool changesDisplayMemory(std::string_view command)
{
    return command == "EM:" || command == "EN:" || command == "EX:"
        || command == "BM:" || command == "UM:";
}
}

std::unique_ptr<gks::Hp1350aSerialSink> gks::openHp1350aSerialPort(std::string_view path)
{
    std::unique_ptr<SerialPort> port = std::make_unique<SerialPort>(path);
    return port->isOpen() ? std::move(port) : nullptr;
}

bool gks::writeHp1350aSerialCommands(Hp1350aSerialSink &port, std::string_view bytes)
{
    std::size_t first = 0;
    for (std::size_t start = 0; start < bytes.size();)
    {
        const bool text = bytes.substr(start, 2) == "TX";
        const std::size_t endText = text ? bytes.find('\x03', start + 2) : start;
        const std::size_t delimiter = bytes.find(':', endText);
        if (delimiter == std::string_view::npos)
        {
            return false;
        }
        const std::size_t next = delimiter + 1;
        if (changesDisplayMemory(bytes.substr(start, next - start)))
        {
            if (!writeTerminalBytes(port, bytes.substr(first, next - first))
                || !port.waitForMemoryCommand())
            {
                return false;
            }
            first = next;
        }
        start = next;
    }
    return writeTerminalBytes(port, bytes.substr(first));
}
