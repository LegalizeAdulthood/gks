#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include <gks/wmf_objects.h>

#include <algorithm>
#include <limits>

bool gks::WmfObjects::select(WmfWriter &writer, WmfObjectKind kind, std::uint16_t function,
    std::string_view parameters)
{
    if (!writer.good())
    {
        return false;
    }
    const auto matches = [&](const std::optional<Entry> &entry)
    {
        return entry && entry->kind == kind && entry->function == function && entry->parameters == parameters;
    };
    std::optional<std::uint16_t> &active = selected[static_cast<std::size_t>(kind)];
    if (active && matches(slots[*active]))
    {
        return true;
    }

    auto found = std::find_if(slots.begin(), slots.end(), matches);
    if (found == slots.end())
    {
        found = std::find_if(slots.begin(), slots.end(),
            [](const std::optional<Entry> &entry) { return !entry; });
        if (found == slots.end())
        {
            if (slots.size() == std::numeric_limits<std::uint16_t>::max())
            {
                writer.fail();
                return false;
            }
            slots.emplace_back();
            found = slots.end() - 1;
        }
        if (!writer.append(function, parameters))
        {
            return false;
        }
        *found = Entry{kind, function, std::string(parameters)};
    }
    const std::uint16_t index = static_cast<std::uint16_t>(found - slots.begin());
    if (!writer.words(META_SELECTOBJECT, {index}))
    {
        return false;
    }

    active = index;
    retireUnused(writer);
    return writer.good();
}

void gks::WmfObjects::save(WmfWriter &writer)
{
    if (writer.words(META_SAVEDC, {}))
    {
        saved.push_back(selected);
    }
}

void gks::WmfObjects::restore(WmfWriter &writer)
{
    if (saved.empty())
    {
        writer.fail();
        return;
    }
    if (writer.words(META_RESTOREDC, {0xffff}))
    {
        selected = saved.back();
        saved.pop_back();
        retireUnused(writer);
    }
}

void gks::WmfObjects::retireUnused(WmfWriter &writer)
{
    for (std::size_t index = 0; index < slots.size(); ++index)
    {
        const auto references = [index](const Selection &state)
        {
            return std::find(state.begin(), state.end(), static_cast<std::uint16_t>(index)) != state.end();
        };
        if (slots[index] && !references(selected) && !std::any_of(saved.begin(), saved.end(), references))
        {
            if (writer.words(META_DELETEOBJECT, {static_cast<std::uint16_t>(index)}))
            {
                slots[index].reset();
            }
        }
    }
}
