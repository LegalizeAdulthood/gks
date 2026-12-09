#include <gks/hp1350a_serial.h>
#include <gks/printer_serial.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <iterator>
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
constexpr Milliseconds ctsTimeout{5000};
constexpr Milliseconds resetPulse{20};
// 01350-90904, table 3-7: memory commands can take two refresh cycles.
// Allow two cycles of 2,048 long vectors at 48 microseconds each.
constexpr Milliseconds memoryCommandTime{200};

Milliseconds wireTime(std::size_t bytes, Gint baud)
{
    constexpr long long millisecondsPerCharacterAtOneBaud = 12000;
    return Milliseconds((static_cast<long long>(bytes) * millisecondsPerCharacterAtOneBaud + baud - 1) / baud);
}

enum class SerialDevice { Hp1350a, Hp1351a, Printer };

class SerialPort : public gks::Hp1351aSerialSink
{
public:
    SerialPort(std::string_view path, SerialDevice device, gks::PrinterFlow flow,
        bool eightBit = false);
    ~SerialPort() override;
    bool isOpen() const { return baud > 0; }
    gks::TerminalWriteResult writeSome(std::string_view bytes) override
    {
        gks::TerminalWriteResult result = writeToPort(bytes);
        if (printer && result.count != 0 && !result.failed)
        {
            result.failed = !drainOutput();
        }
        return result;
    }
    bool resetInterface() override;

    bool waitForCts() override
    {
        const Clock::time_point end = Clock::now() + ctsTimeout;
        do
        {
            const std::optional<bool> ready = ctsActive();
            if (!ready || *ready)
            {
                return ready.value_or(false);
            }
            std::this_thread::sleep_for(Milliseconds(2));
        } while (Clock::now() < end);
        return false;
    }

    bool waitForMemoryCommand() override
    {
        return drainOutput() && (useCts ? waitForCts() : waitForMemoryDelay());
    }

private:
    bool waitForMemoryDelay() const
    {
        std::this_thread::sleep_for(memoryCommandTime);
        return true;
    }

    bool drainOutput() const
    {
        std::optional<std::size_t> queued = bytesInOutputQueue();
        if (!queued)
        {
            return false;
        }

        const Clock::time_point deadline = Clock::now() + wireTime(*queued, baud) + (useCts ? ctsTimeout : writeTimeout);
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
        std::this_thread::sleep_for(wireTime(1, baud));
        return true;
    }

    gks::TerminalWriteResult writeToPort(std::string_view bytes);
    std::optional<std::size_t> bytesInOutputQueue() const;
    std::optional<bool> ctsActive() const;

    const bool useCts;
    const bool printer;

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
bool is52105aBaud(DWORD baud)
{
    constexpr DWORD rates[]{50, 75, 110, 134, 150, 300, 600, 900, 1200, 1800,
        2400, 3600, 4800, 7200, 9600, 57600};
    return std::binary_search(std::begin(rates), std::end(rates), baud);
}

SerialPort::SerialPort(std::string_view path, SerialDevice device, gks::PrinterFlow flow,
    bool eightBit)
    : useCts(flow == gks::PrinterFlow::RtsCts), printer(device == SerialDevice::Printer)
{
    const std::string name = path.substr(0, 4) == R"(\\.\)"
        ? std::string(path) : std::string(R"(\\.\)") + std::string(path);
    handle = CreateFileA(name.c_str(), GENERIC_READ | GENERIC_WRITE, 0,
        nullptr, OPEN_EXISTING, 0, nullptr);
    savedSettings.DCBlength = sizeof(savedSettings);
    if (handle == INVALID_HANDLE_VALUE || !GetCommState(handle, &savedSettings)
        || !GetCommTimeouts(handle, &savedTimeouts)
        || (printer && (savedSettings.BaudRate == 0 || (eightBit && savedSettings.ByteSize != 8)))
        || (device == SerialDevice::Hp1351a && !is52105aBaud(savedSettings.BaudRate))
        || (device == SerialDevice::Hp1350a &&
            (savedSettings.BaudRate < 110 || savedSettings.BaudRate > 9600)))
    {
        return;
    }
    DCB settings = savedSettings;
    settings.fBinary = TRUE;
    settings.fOutX = flow == gks::PrinterFlow::XonXoff;
    settings.fInX = FALSE;
    if (printer)
    {
        settings.fOutxCtsFlow = useCts;
        settings.fOutxDsrFlow = FALSE;
        settings.fDsrSensitivity = FALSE;
        settings.fNull = FALSE;
        settings.XonChar = '\x11';
        settings.XoffChar = '\x13';
    }
    if (useCts)
    {
        settings.fOutxCtsFlow = TRUE;
        settings.fRtsControl = printer ? RTS_CONTROL_HANDSHAKE : RTS_CONTROL_ENABLE;
    }
    if (!SetCommState(handle, &settings))
    {
        return;
    }
    settingsChanged = true;
    const Gint rate = static_cast<Gint>(settings.BaudRate);
    COMMTIMEOUTS timeouts = savedTimeouts;
    timeouts.WriteTotalTimeoutConstant = static_cast<DWORD>((useCts ? ctsTimeout : writeTimeout).count());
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

gks::TerminalWriteResult SerialPort::writeToPort(std::string_view bytes)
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
std::optional<bool> SerialPort::ctsActive() const
{
    DWORD status = 0;
    return GetCommModemStatus(handle, &status)
        ? std::optional<bool>((status & MS_CTS_ON) != 0) : std::nullopt;
}

bool SerialPort::resetInterface()
{
    if (!PurgeComm(handle, PURGE_TXABORT | PURGE_TXCLEAR) || !EscapeCommFunction(handle, CLRRTS))
    {
        return false;
    }
    std::this_thread::sleep_for(resetPulse);
    return EscapeCommFunction(handle, SETRTS) != FALSE;
}
#else
SerialPort::SerialPort(std::string_view path, SerialDevice device, gks::PrinterFlow flow,
    bool eightBit)
    : useCts(flow == gks::PrinterFlow::RtsCts), printer(device == SerialDevice::Printer)
{
    const std::string name(path);
    descriptor = open(name.c_str(), (printer ? O_RDWR : O_WRONLY) | O_NONBLOCK | O_NOCTTY);
    if (descriptor < 0 || tcgetattr(descriptor, &savedSettings) != 0)
    {
        return;
    }
    struct SerialRate
    {
        speed_t selector;
        Gint baud;
    };
    constexpr SerialRate rates[]{{B50, 50}, {B75, 75}, {B110, 110}, {B134, 134}, {B150, 150},
        {B300, 300}, {B600, 600},
#ifdef B900
        {B900, 900},
#endif
        {B1200, 1200}, {B1800, 1800}, {B2400, 2400},
#ifdef B3600
        {B3600, 3600},
#endif
        {B4800, 4800},
#ifdef B7200
        {B7200, 7200},
#endif
        {B9600, 9600}, {B19200, 19200}, {B38400, 38400}, {B57600, 57600}, {B115200, 115200}};
    const speed_t speed = cfgetospeed(&savedSettings);
    const SerialRate *const rate = std::find_if(std::begin(rates), std::end(rates),
        [speed](const SerialRate &entry) { return entry.selector == speed; });
    if (rate == std::end(rates)
        || (printer && eightBit && (savedSettings.c_cflag & CSIZE) != CS8)
        || (device == SerialDevice::Hp1351a && (rate->baud == 19200 || rate->baud == 38400
            || rate->baud > 57600))
        || (device == SerialDevice::Hp1350a && (rate->baud < 110 || rate->baud > 9600 || rate->baud == 134
            || rate->baud == 900 || rate->baud == 3600 || rate->baud == 7200)))
    {
        return;
    }
    termios settings = savedSettings;
    settings.c_iflag &= ~(IXON | IXOFF | IXANY);
    settings.c_oflag &= ~OPOST;
    if (printer)
    {
        settings.c_cflag |= CREAD | CLOCAL;
#ifdef CRTSCTS
        settings.c_cflag &= ~CRTSCTS;
#endif
        if (flow == gks::PrinterFlow::XonXoff)
        {
            settings.c_iflag |= IXON;
            settings.c_iflag &= ~(ISTRIP | ICRNL | INLCR | IGNCR);
            settings.c_lflag &= ~(ICANON | ECHO | ISIG | IEXTEN);
            settings.c_cc[VSTART] = '\x11';
            settings.c_cc[VSTOP] = '\x13';
        }
    }
    if (useCts)
    {
#ifdef CRTSCTS
        settings.c_cflag |= CRTSCTS | CLOCAL;
#else
        return;
#endif
    }
    if (tcsetattr(descriptor, TCSANOW, &settings) == 0)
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

gks::TerminalWriteResult SerialPort::writeToPort(std::string_view bytes)
{
    pollfd ready{descriptor, POLLOUT, 0};
    if (poll(&ready, 1, static_cast<int>((useCts ? ctsTimeout : writeTimeout).count())) <= 0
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

std::optional<bool> SerialPort::ctsActive() const
{
    int status = 0;
    return ioctl(descriptor, TIOCMGET, &status) == 0
        ? std::optional<bool>((status & TIOCM_CTS) != 0) : std::nullopt;
}

bool SerialPort::resetInterface()
{
#ifdef CRTSCTS
    termios settings{};
    if (tcflush(descriptor, TCOFLUSH) != 0 || tcgetattr(descriptor, &settings) != 0)
    {
        return false;
    }
    termios manual = settings;
    manual.c_cflag &= ~CRTSCTS;
    if (tcsetattr(descriptor, TCSANOW, &manual) != 0)
    {
        return false;
    }
    int rts = TIOCM_RTS;
    const bool cleared = ioctl(descriptor, TIOCMBIC, &rts) == 0;
    if (cleared)
    {
        std::this_thread::sleep_for(resetPulse);
    }
    const bool asserted = ioctl(descriptor, TIOCMBIS, &rts) == 0;
    const bool restored = tcsetattr(descriptor, TCSANOW, &settings) == 0;
    return cleared && asserted && restored;
#else
    return false;
#endif
}
#endif

bool changesDisplayMemory(std::string_view command)
{
    return command == "EM:" || command == "EN:" || command == "EX:"
        || command == "BM:" || command == "UM:"
        || command.substr(0, 2) == "BF" || command.substr(0, 2) == "UF"
        || command.substr(0, 2) == "EF";
}
}

std::unique_ptr<gks::Hp1350aSerialSink> gks::openHp1350aSerialPort(std::string_view path)
{
    std::unique_ptr<SerialPort> port = std::make_unique<SerialPort>(path,
        SerialDevice::Hp1350a, PrinterFlow::None);
    return port->isOpen() ? std::move(port) : nullptr;
}

std::unique_ptr<gks::Hp1351aSerialSink> gks::openHp1351aSerialPort(std::string_view path)
{
    std::unique_ptr<SerialPort> port = std::make_unique<SerialPort>(path,
        SerialDevice::Hp1351a, PrinterFlow::RtsCts);
    return port->isOpen() ? std::move(port) : nullptr;
}

std::unique_ptr<gks::TerminalByteSink> gks::openPrinterSerialPort(std::string_view path,
    PrinterFlow flow, bool eightBit)
{
    std::unique_ptr<SerialPort> port = std::make_unique<SerialPort>(path,
        SerialDevice::Printer, flow, eightBit);
    return port->isOpen() ? std::move(port) : nullptr;
}

namespace
{
class CtsSink : public gks::TerminalByteSink
{
public:
    explicit CtsSink(gks::Hp1351aSerialSink &port) : port(port) {}

    gks::TerminalWriteResult writeSome(std::string_view bytes) override
    {
        return port.waitForCts() ? port.writeSome(bytes) : gks::TerminalWriteResult{0, true};
    }

private:
    gks::Hp1351aSerialSink &port;
};

bool writeSerialCommands(gks::TerminalByteSink &sink, gks::Hp1350aSerialSink &port,
    std::string_view bytes)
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
            if (!gks::writeTerminalBytes(sink, bytes.substr(first, next - first))
                || !port.waitForMemoryCommand())
            {
                return false;
            }
            first = next;
        }
        start = next;
    }
    return gks::writeTerminalBytes(sink, bytes.substr(first));
}
}

bool gks::writeHp1350aSerialCommands(Hp1350aSerialSink &port, std::string_view bytes)
{
    return writeSerialCommands(port, port, bytes);
}

bool gks::writeHp1351aSerialCommands(Hp1351aSerialSink &port, std::string_view bytes)
{
    CtsSink sink(port);
    return writeSerialCommands(sink, port, bytes);
}
