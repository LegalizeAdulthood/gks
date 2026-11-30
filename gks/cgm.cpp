#include <gks/cgm.h>

#include <ostream>
#include <utility>

namespace
{
class CgmWorkstation : public gks::Workstation
{
public:
    CgmWorkstation(std::unique_ptr<gks::FileOutput> output, cgm::Encoding encoding)
        : output(std::move(output)), writer(cgm::create(this->output->stream(), encoding))
    {
    }

    bool close() override
    {
        writer.reset();
        return output->close();
    }

private:
    std::unique_ptr<gks::FileOutput> output;
    std::unique_ptr<cgm::MetafileWriter> writer;
};

std::unique_ptr<gks::Workstation> openCgm(const Gconn *connection, cgm::Encoding encoding)
{
    return connection && *connection
        ? gks::openCgmOutput(gks::openBinaryFile(connection), encoding) : nullptr;
}
} // namespace

std::unique_ptr<gks::Workstation> gks::openCgmOutput(std::unique_ptr<FileOutput> output,
    cgm::Encoding encoding)
{
    return output && output->stream()
        ? std::make_unique<CgmWorkstation>(std::move(output), encoding) : nullptr;
}

std::unique_ptr<gks::Workstation> gks::openCgmBinary(const Gconn *connection)
{
    return openCgm(connection, cgm::Encoding::Binary);
}

std::unique_ptr<gks::Workstation> gks::openCgmClearText(const Gconn *connection)
{
    return openCgm(connection, cgm::Encoding::ClearText);
}
