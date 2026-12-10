"""Generate the original GKS outline test collection with FontTools."""

from pathlib import Path

from fontTools.fontBuilder import FontBuilder
from fontTools.pens.ttGlyphPen import TTGlyphPen
from fontTools.ttLib import TTCollection


def polygon(pen, vertices):
    pen.moveTo(vertices[0])
    for vertex in vertices[1:]:
        pen.lineTo(vertex)
    pen.closePath()


def rectangle(pen, left, bottom, right, top, hole=False):
    vertices = [(left, bottom), (right, bottom), (right, top), (left, top)]
    polygon(pen, list(reversed(vertices)) if hole else vertices)


def ellipse(pen, left, bottom, right, top, hole=False):
    middle = (left + right) // 2
    center = (bottom + top) // 2
    pen.moveTo((left, center))
    if hole:
        pen.qCurveTo((left, top), (middle, top))
        pen.qCurveTo((right, top), (right, center))
        pen.qCurveTo((right, bottom), (middle, bottom))
        pen.qCurveTo((left, bottom), (left, center))
    else:
        pen.qCurveTo((left, bottom), (middle, bottom))
        pen.qCurveTo((right, bottom), (right, center))
        pen.qCurveTo((right, top), (middle, top))
        pen.qCurveTo((left, top), (left, center))
    pen.closePath()


def make_face(heavy):
    names = [".notdef", "space", "A", "H", "O", "a", "g", "eacute"]
    font = FontBuilder(1000, isTTF=True)
    font.setupGlyphOrder(names)
    font.setupCharacterMap({
        32: "space", 65: "A", 72: "H", 79: "O",
        97: "a", 103: "g", 233: "eacute",
    })
    pens = {name: TTGlyphPen(None) for name in names}

    thickness = 170 if heavy else 100
    rectangle(pens[".notdef"], 0, 0, 360, 500)
    rectangle(pens[".notdef"], 70, 70, 290, 430, hole=True)
    polygon(pens["A"], [(-50, 0), (275, 700), (345, 700), (670, 0)])
    polygon(pens["A"], [(220, 180), (410, 180), (310, 425)])
    rectangle(pens["H"], 0, 0, thickness, 700)
    rectangle(pens["H"], 500 - thickness, 0, 500, 700)
    rectangle(pens["H"], thickness, 300, 500 - thickness, 400)
    ellipse(pens["O"], 0, 0, 600, 700)
    ellipse(pens["O"], thickness, thickness, 600 - thickness, 700 - thickness, hole=True)
    ellipse(pens["a"], 0, 0, 420, 450)
    ellipse(pens["a"], 90, 90, 330, 360, hole=True)
    ellipse(pens["g"], 0, 0, 420, 450)
    ellipse(pens["g"], 90, 90, 330, 360, hole=True)
    rectangle(pens["g"], 300, -200, 420, 10)
    rectangle(pens["eacute"], 0, 0, 400, 450)
    polygon(pens["eacute"], [(180, 510), (250, 650), (340, 650), (240, 510)])

    font.setupGlyf({name: pen.glyph() for name, pen in pens.items()})
    advances = [450, 300, 600, 600, 660 if heavy else 650, 460, 460, 500]
    font.setupHorizontalMetrics({
        name: (advance, -50 if name == "A" else 0)
        for name, advance in zip(names, advances)
    })
    font.setupHorizontalHeader(ascent=850, descent=-250)
    family = "GKS Heavy Fixture" if heavy else "GKS Fixture"
    font.setupNameTable({
        "familyName": family, "styleName": "Regular",
        "uniqueFontIdentifier": family, "fullName": family,
        "psName": family.replace(" ", ""),
    })
    font.setupOS2(sTypoAscender=850, sTypoDescender=-250,
                  usWinAscent=850, usWinDescent=250, sxHeight=450,
                  sCapHeight=700, usWeightClass=700 if heavy else 400)
    font.setupPost()
    font.font.recalcTimestamp = False
    font.font["head"].created = font.font["head"].modified = 3800000000
    return font.font


if __name__ == "__main__":
    faces = TTCollection()
    faces.fonts = [make_face(False), make_face(True)]
    faces.save(Path(__file__).with_name("outline_fixture.ttc"))
