#pragma once

#include <gks/gks.h>

#include <functional>
#include <iosfwd>
#include <memory>
#include <optional>
#include <string>

namespace gks
{
class FileOutput
{
public:
    virtual ~FileOutput() = default;
    virtual std::ostream &stream() = 0;
    virtual bool close() = 0;
};

using FileFrameFactory = std::function<std::unique_ptr<FileOutput>(unsigned number)>;

struct FileConnection
{
    std::string path;
    bool landscape;
    bool grayscale;
};

std::optional<FileConnection> fileConnection(const Gconn *connection);
std::unique_ptr<FileOutput> openBinaryFile(const std::string &path, bool exclusive = false);
FileFrameFactory numberedFileFrames(const std::string &firstPath);
Gcobundl fileColor(Gcobundl color, bool grayscale);
}
