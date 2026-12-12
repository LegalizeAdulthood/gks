#include <menu.h>
#include <projection.h>

#include <filesystem>
#include <fstream>
#include <sstream>

namespace
{
struct Element
{
    const char *symbol;
    Gfloat covalentRadius;
    Gcobundl color;
};

constexpr std::array<Element, 9> elements{{
    {"H", 0.31f, {0.91f, 0.91f, 0.94f}},
    {"C", 0.76f, {0.27f, 0.30f, 0.37f}},
    {"N", 0.71f, {0.23f, 0.43f, 0.87f}},
    {"O", 0.66f, {0.92f, 0.25f, 0.24f}},
    {"F", 0.57f, {0.31f, 0.78f, 0.42f}},
    {"P", 1.07f, {0.95f, 0.49f, 0.22f}},
    {"S", 1.05f, {0.95f, 0.79f, 0.20f}},
    {"Cl", 1.02f, {0.31f, 0.72f, 0.33f}},
    {"", 0.75f, {0.55f, 0.41f, 0.72f}}
}};

struct Atom
{
    example::Point3 position;
    std::size_t element;
};

struct Bond
{
    std::size_t first;
    std::size_t second;
};

struct Molecule
{
    std::vector<Atom> atoms;
    std::vector<Bond> bonds;
    Gfloat scale;
};

constexpr Gfloat radiansPerDegree = 0.0174532925199f;

enum class Action { Left, Right, Up, Down, Export, Quit };
constexpr example::Menu<6> tools(
    std::array<const char *, 6>{"Left", "Right", "Up", "Down", "Export", "Quit"});

struct Orientation
{
    Gfloat yaw = 30.0f;
    Gfloat pitch = 16.0f;
};

std::size_t elementIndex(const std::string &symbol)
{
    const auto element = std::find_if(elements.begin(), elements.end(),
        [&](const Element &candidate) { return symbol == candidate.symbol; });
    return element == elements.end() ? elements.size() - 1
        : static_cast<std::size_t>(element - elements.begin());
}

std::vector<Atom> readAtoms(const std::string &filename)
{
    std::ifstream input(filename);
    std::string header;
    std::getline(input, header);
    std::istringstream countField(header);
    int count{};
    std::string extra;
    if (!(countField >> count) || count <= 0 || (countField >> extra) || !std::getline(input, header))
    {
        throw std::runtime_error("Expected an XYZ atom count and comment in " + filename);
    }

    std::vector<Atom> atoms;
    for (int index = 0; index < count; ++index)
    {
        std::string line;
        std::getline(input, line);
        std::istringstream atomLine(line);
        std::string symbol;
        example::Point3 point{};
        if (!(atomLine >> symbol >> point.x >> point.y >> point.z) ||
            !std::isfinite(point.x) || !std::isfinite(point.y) || !std::isfinite(point.z))
        {
            throw std::runtime_error("Invalid XYZ atom " + std::to_string(index + 1));
        }
        atoms.push_back({point, elementIndex(symbol)});
    }
    return atoms;
}

std::vector<Bond> connect(const std::vector<Atom> &atoms)
{
    std::vector<Bond> bonds;
    for (std::size_t first = 0; first < atoms.size(); ++first)
    {
        const Atom &left = atoms[first];
        for (std::size_t second = first + 1; second < atoms.size(); ++second)
        {
            const Atom &right = atoms[second];
            const Gfloat distance = std::hypot(right.position.x - left.position.x,
                right.position.y - left.position.y, right.position.z - left.position.z);
            const Gfloat limit = 1.20f * (elements[left.element].covalentRadius +
                elements[right.element].covalentRadius);
            if (distance > 0.05f && distance <= limit)
            {
                bonds.push_back({first, second});
            }
        }
    }
    return bonds;
}

Gfloat centerAtoms(std::vector<Atom> &atoms)
{
    example::Point3 center{};
    const Gfloat count = static_cast<Gfloat>(atoms.size());
    for (const Atom &atom : atoms)
    {
        center.x += atom.position.x / count;
        center.y += atom.position.y / count;
        center.z += atom.position.z / count;
    }
    Gfloat extent = 0;
    for (Atom &atom : atoms)
    {
        atom.position = {atom.position.x - center.x, atom.position.y - center.y, atom.position.z - center.z};
        extent = std::max(extent, std::hypot(atom.position.x, atom.position.y, atom.position.z));
    }
    if (!std::isfinite(extent))
    {
        throw std::runtime_error("XYZ coordinates are too far apart to project.");
    }
    const Gfloat scale = 1.30f / std::max(extent, 0.65f);
    for (Atom &atom : atoms)
    {
        atom.position = {scale * atom.position.x, scale * atom.position.y, scale * atom.position.z};
    }
    return scale;
}

Molecule load(const std::string &filename)
{
    std::vector<Atom> atoms = readAtoms(filename);
    std::vector<Bond> bonds = connect(atoms);
    const Gfloat scale = centerAtoms(atoms);
    return {std::move(atoms), std::move(bonds), scale};
}

struct Colors
{
    example::Shades bond;
    std::array<example::Shades, elements.size()> atom;
};

Colors colorsFor(const Molecule &molecule, Gint workstation)
{
    Colors colors{};
    colors.bond = example::shadedColor(5, {0.53f, 0.58f, 0.65f}, workstation);
    std::array<bool, elements.size()> assigned{};
    for (const Atom &atom : molecule.atoms)
    {
        if (!assigned[atom.element])
        {
            const Gint first = 8 + 3 * static_cast<Gint>(atom.element);
            colors.atom[atom.element] = example::shadedColor(first, elements[atom.element].color, workstation);
            assigned[atom.element] = true;
        }
    }
    return colors;
}

void draw(const Molecule &molecule, Orientation orientation, const Colors &colors)
{
    const example::Camera camera({0.50f, 0.47f}, 0.225f,
        orientation.yaw * radiansPerDegree, orientation.pitch * radiansPerDegree);
    example::ProjectedScene picture(camera);
    for (const Bond &bond : molecule.bonds)
    {
        picture.rod(molecule.atoms[bond.first].position, molecule.atoms[bond.second].position,
            0.065f * molecule.scale, colors.bond);
    }
    for (const Atom &atom : molecule.atoms)
    {
        picture.ball(atom.position, 0.42f * elements[atom.element].covalentRadius * molecule.scale,
            colors.atom[atom.element]);
    }

    example::label({0.075f, 0.951f}, "Molecule", 0.054f);
    picture.draw();

    char measures[58]{};
    std::snprintf(measures, sizeof measures, "Atoms: %zu   Bonds: %zu", molecule.atoms.size(), molecule.bonds.size());
    example::label({0.075f, 0.081f}, measures, 0.027f);
    char angles[76]{};
    std::snprintf(angles, sizeof angles, "Yaw %.0f deg   Pitch %.0f deg", orientation.yaw, orientation.pitch);
    example::label({0.075f, 0.042f}, angles, 0.024f);
}

void exportSvg(const Molecule &molecule, Orientation orientation, const std::string &filename)
{
    constexpr Gint exportWorkstation = 2;
    example::check(gopenws(exportWorkstation, filename.c_str(), GWSTYPE_SVG));
    example::check(gdeactivatews(example::display));
    example::check(gactivatews(exportWorkstation));
    draw(molecule, orientation, colorsFor(molecule, exportWorkstation));
    example::check(gdeactivatews(exportWorkstation));
    example::check(gclosews(exportWorkstation));
    example::check(gactivatews(example::display));
    std::printf("Exported %s\n", filename.c_str());
}

void show(const Molecule &molecule, Orientation orientation, const example::Output &output,
    const std::string &filename)
{
    const Colors colors = colorsFor(molecule, example::display);
    draw(molecule, orientation, colors);
    if (!output.interactive())
    {
        return;
    }
    example::menuColors();
    tools.draw();
    while (const std::optional<Gpoint> point = example::click())
    {
        if (const std::optional<std::size_t> hit = tools.hit(*point))
        {
            switch (static_cast<Action>(*hit))
            {
            case Action::Left: orientation.yaw -= 15; break;
            case Action::Right: orientation.yaw += 15; break;
            case Action::Up: orientation.pitch += 15; break;
            case Action::Down: orientation.pitch -= 15; break;
            case Action::Export: exportSvg(molecule, orientation, filename); continue;
            case Action::Quit: return;
            }
            example::clear();
            draw(molecule, orientation, colors);
            tools.draw();
        }
    }
}

Gfloat angle(std::string_view argument)
{
    std::size_t length{};
    const Gfloat value = std::stof(std::string(argument), &length);
    if (!std::isfinite(value) || length != argument.size())
    {
        throw std::runtime_error("Rotation angles must be numbers in degrees.");
    }
    return std::remainder(value, 360.0f);
}

void checkDestination(const std::string &source, const char *destination)
{
    std::error_code error;
    if (std::filesystem::equivalent(source, destination, error))
    {
        throw std::runtime_error("The source XYZ and SVG export must use different files.");
    }
}
}

int main(int argc, char **argv)
{
    return example::run(argc, argv,
        "rotatable_molecule input.xyz [yaw-deg [pitch-deg [export.svg]]] [output options]",
        [](const example::Output &output, const std::vector<std::string_view> &arguments)
        {
            if (arguments.empty() || arguments.size() > 4)
            {
                throw std::runtime_error("Specify an XYZ file and optional rotation. See --help.");
            }
            const std::string source(arguments.front());
            const std::string exportPath = arguments.size() == 4 ? std::string(arguments[3]) : "molecule.svg";
            checkDestination(source, output.interactive() ? exportPath.c_str() : output.connection);

            Orientation orientation;
            if (arguments.size() >= 2)
            {
                orientation.yaw = angle(arguments[1]);
            }
            if (arguments.size() >= 3)
            {
                orientation.pitch = angle(arguments[2]);
            }
            const Molecule molecule = load(source);
            example::withOutput(output, [&] { show(molecule, orientation, output, exportPath); });
        });
}
