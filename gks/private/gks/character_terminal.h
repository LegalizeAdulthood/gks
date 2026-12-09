#pragma once

#include <gks/workstation.h>
#include <gks/request_input.h>

#include <cstddef>
#include <string>
#include <string_view>

namespace gks
{
struct TerminalWriteResult
{
    std::size_t count;
    bool failed;
};

enum class TerminalReadStatus { Data, Timeout, Closed, Failed };

struct TerminalReadResult
{
    TerminalReadStatus status;
    std::size_t count;
};

class TerminalByteSink
{
public:
    virtual ~TerminalByteSink() = default;
    // Report the accepted prefix. A short write can succeed and allow a retry.
    virtual TerminalWriteResult writeSome(std::string_view bytes) = 0;
    virtual bool supportsRead() const { return false; }
    virtual TerminalReadResult pollSome([[maybe_unused]] char *bytes,
        [[maybe_unused]] std::size_t capacity)
    {
        return {TerminalReadStatus::Timeout, 0};
    }
    virtual TerminalReadResult readSome([[maybe_unused]] char *bytes,
        [[maybe_unused]] std::size_t capacity)
    {
        return {TerminalReadStatus::Failed, 0};
    }
    virtual TerminalReadResult readSomeFor(char *bytes, std::size_t capacity,
        [[maybe_unused]] int timeoutMilliseconds)
    {
        return readSome(bytes, capacity);
    }
};

std::optional<InputEvent> decodeTerminalKey(std::string &bytes);
bool writeTerminalBytes(TerminalByteSink &sink, std::string_view bytes);

template<typename Value>
class TerminalAttribute
{
public:
    bool select(Value desired)
    {
        if (current() == desired)
        {
            return false;
        }
        queued = desired;
        return true;
    }

    const std::optional<Value> &current() const
    {
        return queued ? queued : transmitted;
    }

    void outputCompleted(bool written)
    {
        if (!written)
        {
            transmitted.reset();
        }
        else if (queued)
        {
            transmitted = queued;
        }
        discardQueued();
    }

    void discardQueued() { queued.reset(); }

private:
    std::optional<Value> transmitted;
    std::optional<Value> queued;
};

class TerminalProtocol
{
public:
    virtual ~TerminalProtocol() = default;
    virtual bool writeOutput(TerminalByteSink &sink, std::string_view bytes)
    {
        return writeTerminalBytes(sink, bytes);
    }
    virtual bool nativeGdpStroke([[maybe_unused]] const GdpPath &curve,
        [[maybe_unused]] const Gtran &transform, [[maybe_unused]] const GdpStroke &stroke,
        [[maybe_unused]] const Glimit *clip, [[maybe_unused]] std::string &output)
    {
        return false;
    }
    virtual bool nativeGdpFill([[maybe_unused]] const GdpPath &curve,
        [[maybe_unused]] const Gtran &transform, [[maybe_unused]] const FillArea &area,
        [[maybe_unused]] std::string &output)
    {
        return false;
    }
    virtual void prepareUpdate([[maybe_unused]] std::string &output) {}
    virtual std::optional<ResidentSegmentIdRange> residentSegmentIds() const { return std::nullopt; }
    virtual bool beginResidentSegment([[maybe_unused]] const Gsegattr &attributes,
        [[maybe_unused]] std::string &output) { return false; }
    virtual bool endResidentSegment([[maybe_unused]] std::string &output) { return false; }
    virtual Gint residentPickIdLimit() const { return 0; }
    virtual void selectResidentPickId([[maybe_unused]] Gint id,
        [[maybe_unused]] std::string &output) {}
    virtual bool redisplayResidentSegments([[maybe_unused]] std::string &output) { return false; }
    virtual bool editResidentSegment([[maybe_unused]] const ResidentSegmentEdit &edit,
        [[maybe_unused]] std::string &output) { return false; }
    virtual void outputCompleted([[maybe_unused]] bool written) {}
    virtual void open(std::string &output) = 0;
    virtual bool openPreserving([[maybe_unused]] std::string &output) { return false; }
    virtual ColorRead readColors([[maybe_unused]] TerminalByteSink &sink,
        [[maybe_unused]] Gint first, [[maybe_unused]] std::size_t count,
        [[maybe_unused]] Gcobundl *colors) const
    {
        return ColorRead::Unavailable;
    }
    virtual ColorRead realizedColors([[maybe_unused]] Gint first,
        [[maybe_unused]] std::size_t count, [[maybe_unused]] Gcobundl *colors) const
    {
        return ColorRead::Unavailable;
    }
    virtual std::optional<Gint> realizableColorCount() const { return std::nullopt; }
    virtual bool supportsPenExchange() const { return false; }
    virtual GError exchangePen([[maybe_unused]] TerminalByteSink &sink,
        [[maybe_unused]] const Gcobundl &ink, [[maybe_unused]] Gibm7371penhandler handler,
        [[maybe_unused]] void *context)
    {
        return GERROR_INVALID_CONNID;
    }
    virtual bool supportsDevicePixelReadback([[maybe_unused]] Gpixelformat format) const
    {
        return false;
    }
    virtual bool readDevicePixelsFromStream(TerminalByteSink &sink, const Gpixelread &request,
        Gint *pixels, [[maybe_unused]] std::string &queuedInput) const
    {
        return readPixelsFromStream(sink, request.upperLeft, request.dimensions,
            pixels, request.dimensions.x);
    }
    virtual bool supportsPixelReadback() const { return false; }
    virtual bool canReadPixelsFromStream(bool inputActive, [[maybe_unused]] bool outputPending) const
    {
        return !inputActive;
    }
    virtual bool readPixels([[maybe_unused]] Gipoint upperLeft,
        [[maybe_unused]] Gipoint dimensions, [[maybe_unused]] Gint *colors,
        [[maybe_unused]] std::size_t stride) const { return false; }
    virtual bool readPixelsFromStream([[maybe_unused]] TerminalByteSink &sink, Gipoint upperLeft,
        Gipoint dimensions, Gint *colors, std::size_t stride) const
    {
        return readPixels(upperLeft, dimensions, colors, stride);
    }
    virtual bool supportsRequests() const { return false; }
    virtual bool supportsContinuousInput() const { return false; }
    virtual bool supportsContinuousRequest([[maybe_unused]] GFunction request) const
    {
        return supportsContinuousInput();
    }
    virtual bool supportsEventInput() const { return supportsContinuousInput(); }
    virtual void pollInput([[maybe_unused]] std::string &output) {}
    virtual void pollInputOnTimeout([[maybe_unused]] std::string &output) {}
    virtual std::optional<int> inputReadTimeoutMilliseconds() const { return std::nullopt; }
    virtual bool pollsNativeEvents() const { return false; }
    virtual bool staysArmedAfterTrigger() const { return false; }
    virtual void changeContinuousInput([[maybe_unused]] GFunction function,
        [[maybe_unused]] Gimode mode, [[maybe_unused]] Gesw echo,
        [[maybe_unused]] std::string &output) {}
    virtual void stopContinuousInput([[maybe_unused]] std::string &output) {}
    virtual void beginInput([[maybe_unused]] const InputPrompt &prompt,
        [[maybe_unused]] std::string &output) {}
    virtual std::optional<InputEvent> decodeInput(std::string &bytes,
        [[maybe_unused]] std::string &output)
    {
        return decodeTerminalKey(bytes);
    }
    virtual void echoInput([[maybe_unused]] std::string_view text,
        [[maybe_unused]] std::size_t cursor, [[maybe_unused]] std::string &output) {}
    virtual void endInput([[maybe_unused]] std::string &output) {}
    virtual void setInputEcho([[maybe_unused]] GFunction request,
        [[maybe_unused]] const std::optional<InputEcho> &echo,
        [[maybe_unused]] std::string &output) {}
    // Reset encoder state and append commands to restore the terminal state.
    virtual void resynchronize(std::string &output) = 0;
    virtual void polyline(const std::vector<Gpoint> &devicePoints, Gint lineType,
        Gint colorIndex, std::string &output, Gfloat widthScale = 1.0f) = 0;
    virtual bool usesSoftwareLineWidths() const { return false; }
    virtual bool strokePolyline([[maybe_unused]] const std::vector<Gpoint> &points,
        [[maybe_unused]] const Gtran &transform, [[maybe_unused]] Gint lineType,
        [[maybe_unused]] Gint color, [[maybe_unused]] Gfloat width,
        [[maybe_unused]] const Glimit *clip, [[maybe_unused]] std::string &output)
    {
        return false;
    }
    virtual bool drawMarker([[maybe_unused]] const Gpoint &deviceCenter,
        [[maybe_unused]] Gint type, [[maybe_unused]] Gint colorIndex,
        [[maybe_unused]] std::string &output) { return false; }
    virtual bool drawScaledMarker([[maybe_unused]] const Gpoint &deviceCenter,
        [[maybe_unused]] Gint type, [[maybe_unused]] Gint colorIndex,
        [[maybe_unused]] Gfloat radius, [[maybe_unused]] std::string &output) { return false; }
    virtual bool supportsDotBatch() const { return false; }
    virtual void drawDots([[maybe_unused]] const std::vector<Gpoint> &positions,
        [[maybe_unused]] Gint colorIndex, [[maybe_unused]] std::string &output) {}
    // A null output requests the same realization for an extent inquiry.
    virtual bool graphicText([[maybe_unused]] const Text &text,
        [[maybe_unused]] const Gtran &transform, [[maybe_unused]] Gextent &extent,
        [[maybe_unused]] std::string *output) const { return false; }
    // Returning false leaves the fill to the shared vector renderer.
    virtual bool nativeFillArea([[maybe_unused]] const FillArea &area,
        [[maybe_unused]] const Gtran &transform, [[maybe_unused]] std::string &output)
    {
        return false;
    }
    virtual void drawCellArray([[maybe_unused]] const CellArray &array,
        [[maybe_unused]] const Gtran &transform, [[maybe_unused]] std::string &output) {}
    virtual Gflinter realizeFillInterior(Gflinter interior) const { return interior; }
    virtual Gint realizeFillColor(Gint colorIndex) const { return colorIndex; }
    virtual bool supportsVectorFill() const { return false; }
    virtual bool supportsStrokeText() const { return false; }
    virtual void beginVectors([[maybe_unused]] Gint colorIndex,
        [[maybe_unused]] std::string &output) {}
    virtual bool fillTextContour([[maybe_unused]] const std::vector<Gpoint> &devicePoints,
        [[maybe_unused]] Gint colorIndex, [[maybe_unused]] std::string &output) { return false; }
    virtual void endVectors([[maybe_unused]] Gint colorIndex,
        [[maybe_unused]] std::string &output) {}
    virtual void setColor([[maybe_unused]] Gint index, [[maybe_unused]] const Gcobundl &color,
        [[maybe_unused]] std::string &output) {}
    virtual void setViewport([[maybe_unused]] const Glimit &viewport) {}
    virtual bool canWrite() const { return true; }
    virtual bool canClear() const { return true; }
    virtual void message([[maybe_unused]] std::string_view text,
        [[maybe_unused]] std::string &output) {}
    virtual void clear(std::string &output) = 0;
    virtual void close(std::string &output) = 0;
};

enum class TerminalOpenMode { Standard, PreservePicture };

std::unique_ptr<Workstation> openCharacterTerminal(
    std::unique_ptr<TerminalByteSink> sink, std::unique_ptr<TerminalProtocol> protocol,
    std::optional<Gipoint> raster = std::nullopt, TerminalOpenMode mode = TerminalOpenMode::Standard);
std::unique_ptr<TerminalByteSink> openTerminalByteStream(const Gconn *connection);
}
