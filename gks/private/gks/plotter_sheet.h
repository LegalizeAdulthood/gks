#pragma once

namespace gks
{
class PlotterSheet
{
public:
    void mark() { queuedInk = true; }
    void discard() { queuedInk = false; }
    void advance() { queuedAdvance = true; }
    bool pending() const { return queuedInk; }
    bool marked() const { return hasInk; }
    bool canWrite() const { return !outputLost; }

    void outputCompleted(bool written)
    {
        outputLost = outputLost || !written;
        if (written)
        {
            hasInk = queuedInk || (hasInk && !queuedAdvance);
        }
        queuedInk = false;
        queuedAdvance = false;
    }

private:
    bool outputLost = false;
    bool hasInk = false;
    bool queuedInk = false;
    bool queuedAdvance = false;
};
}
