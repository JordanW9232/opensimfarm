// OpenSimFarm - an open re-implementation of SimFarm. Copyright (c) 2026 OpenSimFarm developers.
// Licensed under the GNU General Public License version 3 (see LICENSE.txt).
#include "game/Editing.h"
#include "core/Lang.h"

#include "game/Machines.h"

#include <algorithm>
#include <limits>
#include <map>
#include <queue>

namespace osf {

namespace {

struct Family
{
    int base, count;
    bool Has(int id) const { return id >= base && id < base + count; }
};
// tile families
constexpr Family kGround{ 15, 16 }, kDitchEmpty{ 87, 11 }, kDitchFull{ 98, 11 }, kPaved{ 150, 11 }, kDirt{ 161, 11 },
    kFence{ 177, 11 }, kGate{ 188, 4 }, kValve{ 122, 4 }, kTrees{ 128, 19 }, kTrough{ 175, 2 }, kRocks{ 535, 4 }, // rocks: family 145 (the bulldozer tests it)
    kBridge{ 172, 2 };
constexpr int kBridgeCost = 40; // a road over a ditch or water, or a ditch across a road
constexpr int kTreeBase = 131;   // family k62: base + (random & 15)
constexpr int kHayTile = 1020;   // masked object tile
constexpr int kSignBase = 539;

// connected-piece shape from the neighbour mask N=1 E=2 S=4 W=8
constexpr int kShape[16] = { 0, 0, 1, 2, 0, 0, 3, 4, 1, 5, 1, 6, 7, 8, 9, 10 };

int Id(const GameState& s, int x, int y) { return s.world.At(x, y).BaseTile(); }
bool HasObject(const GameState& s, int x, int y) { return s.world.At(x, y).HasObject(); }
bool Owned(const GameState& s, int x, int y) { return s.PlotOwner(x / 8, y / 8) == 1; }
// buildable land: ground or a road piece (ground family or road families)
bool Buildable(int id) { return kGround.Has(id) || kDirt.Has(id) || kPaved.Has(id); }

// which connection set a tile belongs to: 1 road, 2 fence, 3 ditch, 0 none
int ConnectionSet(int id)
{
    if (kPaved.Has(id) || kDirt.Has(id))
        return 1;
    if (kFence.Has(id))
        return 2;
    if (kDitchEmpty.Has(id) || kDitchFull.Has(id))
        return 3;
    return 0;
}
bool Connects(int set, int id)
{
    switch (set)
    {
    case 1: return kPaved.Has(id) || kDirt.Has(id) || kGate.Has(id) || kBridge.Has(id);
    case 2: return kFence.Has(id) || kGate.Has(id);
    case 3: return kDitchEmpty.Has(id) || kDitchFull.Has(id) || kValve.Has(id) || kBridge.Has(id);
    default: return false;
    }
}

void SetBase(GameState& s, int x, int y, int id)
{
    MapCell& c = s.world.At(x, y);
    c.base = static_cast<uint16_t>((c.base & 0xF800) | (id & 0x7FF));
}

int Mask(const GameState& s, int x, int y, int set)
{
    static const int dx[4] = { 0, 1, 0, -1 }, dy[4] = { -1, 0, 1, 0 };
    int m = 0;
    for (int k = 0; k < 4; ++k)
        if (s.world.In(x + dx[k], y + dy[k]) && Connects(set, Id(s, x + dx[k], y + dy[k])))
            m |= 1 << k;
    return m;
}

void Reshape(GameState& s, int x, int y)
{
    if (!s.world.In(x, y))
        return;
    const int id = Id(s, x, y);
    const int set = ConnectionSet(id);
    if (set == 0)
    {
        // a gate keeps the picture it was placed with (188/189 in a vertical fence, 190/191 in a horizontal one,
        // closed/open). Valves: 122/123 horizontal open/closed, 124/125 vertical open/closed (the closed state is kept).
        if (kValve.Has(id))
        {
            const int m = Mask(s, x, y, 3);
            const bool vertical = (m & 0x5) != 0 && (m & 0xA) == 0;
            SetBase(s, x, y, kValve.base + (vertical ? 2 : 0) + ((id - kValve.base) & 1));
        }
        return;
    }
    const Family fam = kPaved.Has(id) ? kPaved : kDirt.Has(id) ? kDirt : kFence.Has(id) ? kFence : kDitchEmpty.Has(id) ? kDitchEmpty : kDitchFull;
    SetBase(s, x, y, fam.base + kShape[Mask(s, x, y, set)]);
}

EditResult Refuse(const std::string& m = std::string()) { return { false, m, "uhoh.voc" }; }

bool FieldClear(GameState& s, Simulation& sim, int x0, int y0, std::string& why)
{
    // 8x8 free, owned, buildable block with a one-cell margin that touches no other field.
    // The engine says which rule failed (the original has one message for all, user finding F29)
    why.clear();
    for (int x = x0 - 1; x <= x0 + 8 && why.empty(); ++x)
        for (int y = y0 - 1; y <= y0 + 8 && why.empty(); ++y)
        {
            const bool inside = x >= x0 && x < x0 + 8 && y >= y0 && y < y0 + 8;
            if (!s.world.In(x, y))
                why = Tr("A field does not fit at the edge of the map.");
            else if (sim.FieldIndexAt(x, y) != 0)
                why = inside ? Tr("There is already a field there.") : Tr("Fields need one free cell between them.");
            else if (inside && !Owned(s, x, y))
                why = Tr("A field must be on your own land.");
            else if (inside && (HasObject(s, x, y) || !Buildable(Id(s, x, y))))
                why = Tr("A field needs 8 x 8 cells of clear ground.");
        }
    return why.empty();
}

} // namespace

const ToolInfo& GetToolInfo(Tool t)
{
    static const ToolInfo info[] = {
        { "", 0, -1 },
        { N_("Move"), 0, -1 },
        { N_("Examine"), 0, 198 },
        { N_("Paved Road"), 30, 151 },
        { N_("Dirt Road"), 20, 162 },
        { N_("Fence"), 50, 178 },
        { N_("Fence Gate"), 75, 188 },
        { N_("Irrigation Ditch"), 80, 99 },
        { N_("Ditch Valve"), 35, 122 },
        { N_("Livestock Feed"), 100, 172 },
        { N_("Water Trough"), 15, 176 },
        { N_("Trees"), 10, 131 },
        { N_("Bulldoze"), 25, 199 },
        { N_("Plant"), 0, 816 },
        { N_("Spray"), 0, -1 },
        { N_("Place"), 0, -1 },
    };
    return info[static_cast<int>(t)];
}

int GroundTile(const GameState& s, int wetness, int cx, int cy)
{
    return kGround.base + std::min(15, wetness + (s.world.At(cx, cy).terrain >> 2));
}

void FencePlot(GameState& s, int col, int row)
{
    auto fenceable = [](int id) { return (id >= 15 && id <= 30) || (id >= 535 && id <= 538) || (id >= 131 && id <= 146); };
    auto mine = [&](int c, int r) { return c >= 0 && r >= 0 && c < s.Plots() && r < s.Plots() && s.PlotOwner(c, r) == 1; };
    const int x0 = col * 8, y0 = row * 8;
    auto put = [&](int x, int y) {
        MapCell& c = s.world.At(x, y);
        if (!c.HasObject() && fenceable(c.BaseTile()))
            c.base = static_cast<uint16_t>((c.base & 0xF800) | 177);
    };
    for (int i = 0; i < 8; ++i)
    {
        if (!mine(col, row - 1)) put(x0 + i, y0);
        if (!mine(col, row + 1)) put(x0 + i, y0 + 7);
        if (!mine(col - 1, row)) put(x0, y0 + i);
        if (!mine(col + 1, row)) put(x0 + 7, y0 + i);
    }
    for (int i = 0; i < 8; ++i)
    {
        ReshapeAround(s, x0 + i, y0);
        ReshapeAround(s, x0 + i, y0 + 7);
        ReshapeAround(s, x0, y0 + i);
        ReshapeAround(s, x0 + 7, y0 + i);
    }
}

void DrawHomestead(GameState& s, int x, int y, int tier)
{
    if (x < 0 || y < 0 || x + 3 >= s.world.size || y + 3 >= s.world.size || tier < 0 || tier > 5)
        return;
    auto set = [&](int dx, int dy, int id) { MapCell& c = s.world.At(x + dx, y + dy); c.base = static_cast<uint16_t>((c.base & 0xF800) | id); };
    // the yard first, then per tier the house (base picture b at (1,2), b+1 at (2,2), b+40 and b+41 below) and the
    // yard pieces 0x208-0x20C of the richer tiers
    set(1, 1, 79); set(2, 1, 79); set(3, 1, 79); set(3, 2, 79); set(3, 3, 79);
    static const int kHouse[6] = { 252, 272, 274, 274, 274, 274 };
    if (tier >= 3) set(1, 1, 0x208);
    if (tier >= 4) { set(2, 1, 0x209); set(3, 1, 0x20A); }
    if (tier >= 5) { set(3, 2, 0x20B); set(3, 3, 0x20C); }
    const int b = kHouse[tier];
    set(1, 2, b); set(2, 2, b + 1); set(1, 3, b + 40); set(2, 3, b + 41);
}

// ---------------------------------------------------------------- town plots
namespace {
int TownBlock(int type)
{
    if (type < 5) return type * 8;
    if (type < 10) return (type + 35) * 8; // the second row of blocks: 8 rows of 40 further on
    if (type < 15) return (type + 70) * 8;
    return -1;
}
bool InRange(int id, Family f) { return id >= f.base && id <= f.base + f.count; } // the original's test includes the end
void TownPiece(GameState& s, int x, int y, Family f)
{
    MapCell& c = s.world.At(x, y);
    c.base = static_cast<uint16_t>(c.base & ~0x3000);
    SetBase(s, x, y, f.base);
    ReshapeAround(s, x, y);
}
bool PlaneCell(const GameState& s, int x, int y)
{
    const int t = Id(s, x, y);
    return t == 0x47 || t == 0x48 || t == 0x6F || t == 0x70;
}
} // namespace

void PlaceTownPlotCells(GameState& s, const std::vector<uint16_t>& layout, int col, int row, int type)
{
    // the placement: cells under a parked plane are left alone; an airport copies its block, any other plot gets the
    // block's dirt roads (connected pieces) and bare ground (15 + the terrain's low nibble) on the rest; then every
    // cell gets the town flag 0x4000 on its overlay word
    const int off = TownBlock(type);
    for (int i = 0; i < 8; ++i)
        for (int j = 0; j < 8; ++j)
        {
            const int x = col * 8 + i, y = row * 8 + j;
            MapCell& c = s.world.At(x, y);
            if (!PlaneCell(s, x, y) && off >= 0 && layout.size() == 960)
            {
                const int id = layout[static_cast<size_t>(j * 40 + off + i)];
                c.base = static_cast<uint16_t>(c.base & ~0x3000);
                if (type == 5)
                    c.base = static_cast<uint16_t>((c.base & 0xF800) | (id & 0x7FF));
                else if (InRange(id, kDirt))
                    TownPiece(s, x, y, kDirt);
                else
                    c.base = static_cast<uint16_t>(kGround.base + (c.terrain & 15));
            }
            c.overlay = static_cast<uint16_t>(c.overlay | 0x4000);
        }
}

void RedrawTownPlot(GameState& s, const std::vector<uint16_t>& layout, int col, int row, const std::function<int()>& rand)
{
    const int b = s.PlotType(col, row), type = b & 15, level = b >> 4, half = level >> 1;
    const int off = TownBlock(type);
    if (off < 0 || layout.size() != 960)
        return;
    auto lay = [&](int i, int j) { return static_cast<int>(layout[static_cast<size_t>(j * 40 + off + i)]); };
    auto put = [&](int i, int j, int id) {
        if (s.world.In(col * 8 + i, row * 8 + j))
            s.world.At(col * 8 + i, row * 8 + j).base = static_cast<uint16_t>(id);
    };
    // dirt roads of the block become paved road pieces in the cells i < iEnd, j0 <= j < j1
    auto pave = [&](int iEnd, int j0, int j1) {
        for (int i = 0; i < iEnd; ++i)
            for (int j = j0; j < j1; ++j)
                if (InRange(lay(i, j), kDirt))
                    TownPiece(s, col * 8 + i, row * 8 + j, kPaved);
    };
    if (type == 0 || type == 4 || type == 5)
    {
        // the home plot: its whole block with dirt road pieces; event ground and airport: the whole block with the
        // roads paved, cells under a parked plane left alone
        for (int i = 0; i < 8; ++i)
            for (int j = 0; j < 8; ++j)
            {
                if (type != 0 && PlaneCell(s, col * 8 + i, row * 8 + j))
                    continue;
                const int id = lay(i, j);
                if (InRange(id, kDirt))
                    TownPiece(s, col * 8 + i, row * 8 + j, type == 0 ? kDirt : kPaved);
                else
                    put(i, j, id);
            }
        // the home plot then has a second pass that paves every road cell of its block, so after its first level
        // change its roads are paved (seen in a save of the original at level 13). The plot's placement in a new
        // world lays dirt roads; only this redraw paves them.
        if (type == 0)
            pave(8, 0, 8);
        return;
    }
    switch (level)
    {
    case 0: // bare ground
        for (int i = 0; i < 8; ++i)
            for (int j = 0; j < 8; ++j)
                put(i, j, kGround.base + (s.world.At(col * 8 + i, row * 8 + j).terrain & 15));
        return;
    case 1: case 2: case 3: case 4: case 5: case 6: case 7:
        // every building spot of the block (an even id 252-280, its top-left cell) becomes a 2 x 2 house: one of four
        // (G2 & 3) in the style of level / 2; the spot's other cells are left to it; roads as dirt pieces
        for (int i = 0; i < 8; ++i)
            for (int j = 0; j < 8; ++j)
            {
                const int id = lay(i, j);
                if (id >= 0xFC && id <= 0x118 && !(id & 1))
                {
                    const int v = (rand() & 3) * 2 + 2 * half;
                    put(i, j, 0xFC + v); // the original writes all four cells, also past the block's edge
                    put(i + 1, j, 0xFD + v);
                    put(i, j + 1, 0x124 + v);
                    put(i + 1, j + 1, 0x125 + v);
                }
                else if ((id >= 0xFC && id <= 0x118) || (id >= 0x124 && id <= 0x140))
                    continue;
                else if (InRange(id, kDirt))
                    TownPiece(s, col * 8 + i, row * 8 + j, kDirt);
                else
                    put(i, j, id);
            }
        return;
    case 8: // the block's own buildings
        for (int i = 0; i < 8; ++i)
            for (int j = 0; j < 8; ++j)
            {
                const int id = lay(i, j);
                if (InRange(id, kDirt))
                    TownPiece(s, col * 8 + i, row * 8 + j, kDirt);
                else
                    put(i, j, id);
            }
        return;
    case 9: pave(4, 0, 4); return;            // the roads get paved quarter by quarter
    case 10: pave(8, 0, 4); return;
    case 11: pave(8, 0, 4); pave(4, 4, 8); return;
    case 12: pave(8, 0, 8); return;
    default: return;                          // level 13 draws nothing new
    }
}

void ReshapeAround(GameState& s, int cx, int cy)
{
    Reshape(s, cx, cy);
    Reshape(s, cx, cy - 1);
    Reshape(s, cx + 1, cy);
    Reshape(s, cx, cy + 1);
    Reshape(s, cx - 1, cy);
}

EditResult ApplyTool(GameState& s, Simulation& sim, Tool tool, int cx, int cy, int param)
{
    if (!s.world.In(cx, cy))
        return Refuse();
    const ToolInfo& info = GetToolInfo(tool);
    const int id = Id(s, cx, cy);

    if (tool == Tool::Spray)
    {
        const int fi = sim.FieldIndexAt(cx, cy);
        if (fi == 0)
            return Refuse(Tr("Click on a field to spray it."));
        Field f = s.FieldAt(fi);
        std::string why;
        if (!sim.StartSpray(f, param, why))
            return Refuse(why);
        // the tool has taken the chemical already (the job starts at its dispatch step) and the operation is written
        // into this week's cell of the field's timeline (confirmed against the original's save, 2026-10-31)
        f.SetSub(1);
        s.SetScheduleCode(s.cal.AbsWeek(), fi, 0x393 - (param - 6));
        return { true, Tr("The job is scheduled."), "ploptool.voc" };
    }
    if (tool == Tool::Plant)
    {
        if (const int fi = sim.FieldIndexAt(cx, cy))
        {
            // planting on an existing, idle field
            Field f = s.FieldAt(fi);
            if (f.State() != 0)
                return Refuse(Tr("The field is in use."));
            std::string why;
            if (!sim.StartPlanting(f, param, why))
                return Refuse(why);
            sim.RollPressures(f); // as for a new field (below)
            sim.StampPlant(fi, param & 15, s.cal.AbsWeek()); // the crop's plan, with its harvest week
            return { true, "Planting " + s.crops[param & 15].name + ".", "ploptool.voc" };
        }
        if (std::string why; !FieldClear(s, sim, cx, cy, why))
            return Refuse(why);
        int index = 0;
        for (int i = 1; i < 98 && !index; ++i)
            if (!s.FieldAt(i).InUse())
                index = i;
        if (!index)
            return Refuse(Tr("There is no room for another field."));
        // the original's field creation: the listed bytes are written, the rest of a reused record (moisture, tile
        // word, ...) keeps its old values; the soil counters come from the zone bytes of the plot under the field's
        // centre (N = A = byte 6, pests = byte 2, disease = byte 3, weeds = byte 4), B = 65, C = 80
        Field f = s.FieldAt(index);
        const size_t zb = s.PlotByte((cx + 4) >> 3, (cy + 4) >> 3, 0);
        auto zone = [&](int k) { return zb + k < s.zones.size() ? s.zones[zb + k] : 0; };
        f.Set16(0x28, 0);
        f.Set8(0x08, cx); f.Set8(0x09, cy); f.Set8(0x0A, 8); f.Set8(0x0B, 8);
        f.Set8(0x0C, 0);
        f.Set16(0x04, 0);
        f.Set16(0x06, 0x180);
        f.Set16(0x10, 0);
        f.Set16(0x22, 0);
        f.Set8(0x00, 0); f.Set8(0x01, 0); f.Set8(0x02, 0); f.Set8(0x03, 0);
        f.Set8(0x1F, 0); f.Set8(0x20, 0);
        f.Set8(0x05, f.Get8(0x05) | 1);
        f.Set16(0x24, 0);
        f.Set8(0x1A, zone(6)); f.Set8(0x1B, zone(6));
        f.Set8(0x1C, 0x41); f.Set8(0x1D, 0x50); f.Set8(0x1E, 0);
        f.Set8(0x12, zone(2)); f.Set8(0x13, zone(4)); f.Set8(0x14, zone(3));
        f.Set16(0x2E, 0);
        f.Set8(0x31, 0); f.Set8(0x32, 0);
        f.Set16(0x34, 0);
        f.Set8(0x36, 0); f.Set8(0x37, 0);
        f.Set16(0x38, 500); // picking-crew cost of a hand harvest
        f.Set8(0x3A, 0); f.Set8(0x3B, 0); f.Set8(0x3C, 0);
        f.Set16(0x3E, 0);
        f.Set8(0x40, 0xFF); f.Set8(0x41, 0xFF);
        std::string why;
        if (!sim.StartPlanting(f, param, why))
        {
            f.Set8(0x05, 0);
            return Refuse(why);
        }
        // once the plant job has started the original rolls the three infestation pressures (its map-click handler,
        // field placement). Without them a field never gets pests, weeds or disease, and an orchard (whose plan never
        // plants again) stays clean for good (user 2026-11-12, side by side with the original)
        sim.RollPressures(f);
        s.fieldCount++;
        // the cells become bare soil (flags kept) and carry the field-cell flag; the sign shows the crop. The original
        // writes no schedule plan for a field made with the PLANT tool.
        for (int x = cx; x < cx + 8; ++x)
            for (int y = cy; y < cy + 8; ++y)
            {
                MapCell& m = s.world.At(x, y);
                m.base = static_cast<uint16_t>((m.base & 0xF824) | 0x24);
                m.overlay |= 0x1000;
            }
        for (int k = 0; k < 4; ++k)
            SetBase(s, cx + (k & 1), cy + (k >> 1), kSignBase + 4 * (param & 15) + k);
        sim.StampPlant(index, param & 15, s.cal.AbsWeek()); // the crop's plan from this week on
        return { true, "New field: planting " + s.crops[param & 15].name + ".", "ploptool.voc" };
    }
    if (tool == Tool::Move || tool == Tool::Examine || tool == Tool::None)
        return {};

    // The original's click handler refuses only the town's cells (overlay flag 0x4000) for every tool; land of your own
    // is asked for by the fence, and by hay and the trough on bare ground (they may go on a road anywhere). Roads,
    // ditches, valves, gates, trees and the bulldozer work outside the farm too (user 2026-11-12, checked in the code)
    if (s.world.At(cx, cy).overlay & 0x4000)
        return Refuse();
    if ((tool == Tool::Fence || ((tool == Tool::Hay || tool == Tool::Trough) && kGround.Has(id))) && !Owned(s, cx, cy))
        return Refuse(Tr("You do not own this land."));

    if (tool == Tool::Bulldoze)
    {
        MapCell& c = s.world.At(cx, cy);
        const int fi = sim.FieldIndexAt(cx, cy);
        if (fi)
        {
            // the original asks "destroy this field?"; YES costs 25 and deletes it (param 1 = already answered)
            if (param == 1)
            {
                if (!sim.Spend(-1, 25))
                    return Refuse(Tr("Not enough money."));
                sim.DeleteField(fi);
                return { true, "", "bulldoze.voc" };
            }
            sim.AskBulldozeField(fi);
            return { true, "", "" };
        }
        if (const int st = sim.StructureAt(cx, cy))
        {
            // if the building has stored contents (machines, seed, sprays, crops), ask for confirmation first,
            // as the original does; YES destroys the building and everything inside for the bulldoze cost,
            // with no refund
            bool occupied = false;
            const size_t sb = static_cast<size_t>(st) * 70;
            for (int k = 0; k < 12 && !occupied; ++k)
                if (Rd16(s.structures, sb + 0x22 + 2 * static_cast<size_t>(k)) != 0xFFFF)
                    occupied = true;
            if (occupied)
            {
                sim.AskBulldozeStructure(st);
                return { true, "", "" };
            }
            // a building is sold at its catalogue price and its ground restored
            const int64_t value = sim.RemoveStructure(st);
            return { true, "The building was sold for " + std::to_string(value) + ".", "bulldoze.voc" };
        }
        // orphaned building graphics: HasObject set but no structure record.
        // a save's map cells and structure table can be out of sync (e.g. a
        // building was removed incompletely). clear the orphaned cells like a
        // building removal (no refund - there's no structure to sell).
        if (c.HasObject() && !sim.StructureAt(cx, cy))
        {
            // only skip if there is actually a parked machine here
            bool machineHere = false;
            for (int i = 1; i < 127 && !machineHere; ++i)
            {
                Machine m(s.machines, i);
                if (m.InUse() && m.Placed() && m.X() == cx && m.Y() == cy && m.Type() < 8)
                    machineHere = true;
            }
            if (!machineHere)
            {
                if (!sim.Spend(-1, info.cost))
                    return Refuse(Tr("Not enough money."));
                c.base = static_cast<uint16_t>((c.base & 0x7000) | GroundTile(s, sim.SoilWetness(), cx, cy));
                c.overlay &= 0xF800;
                sim.Puff(cx, cy);
                return { true, Tr("The building was removed."), "bulldoze.voc" };
            }
        }
        // structure record exists but its in-use flag is cleared, or its map cells
        // were restored to ground without clearing the record. find the structure
        // covering this cell (even inactive records) and remove it entirely.
        if (!c.HasObject())
        {
            for (int i = 1; i < 127; ++i)
            {
                const size_t b = static_cast<size_t>(i) * 70;
                const int cat = Rd16(s.structures, b);
                if (!(s.structures[b + 2] & 0x20) || cat < 0x40 || cat > 0x48)
                    continue;
                const int rec = 12 + cat - 0x40;
                const int w = std::max(1, Rd8(s.catalog, static_cast<size_t>(rec) * 18 + 8));
                const int h = std::max(1, Rd8(s.catalog, static_cast<size_t>(rec) * 18 + 9));
                const int bx = s.structures[b + 4], by = s.structures[b + 5];
                if (cx >= bx && cy >= by && cx < bx + w && cy < by + h)
                {
                    sim.RemoveStructure(i, false); // no refund: structure was inactive
                    return { true, Tr("The building was removed."), "bulldoze.voc" };
                }
            }
        }
        if (c.HasObject())
        {
            const int o = c.overlay & 0x7FF;
            if (o >= 848 && o <= 945)
            {
                // a parked machine is sold at its value
                bool machineHere = false;
                for (int i = 1; i < 127; ++i)
                {
                    Machine m(s.machines, i);
                    if (m.InUse() && m.Placed() && m.X() == cx && m.Y() == cy && !(m.Flags() & 0x0B) && m.Type() < 8)
                    {
                        machineHere = true;
                        const int64_t value = s.CatalogPrice(m.Type()) >> (m.Wear() >> 6);
                        const int type = m.Type();
                        sim.Fleet().Remove(i);
                        s.scalars["asset_machinery"] = std::max<int64_t>(0, s.scalars["asset_machinery"] - s.CatalogPrice(type));
                        s.SetCatalogOwn(type, std::max(0, s.CatalogOwn(type) - 1));
                        sim.Credit(type, value);
                        return { true, "The machine was sold for " + std::to_string(value) + ".", "bulldoze.voc" };
                    }
                }
                // overlay in machine range but no machine parked here: orphaned cell, clear it
                if (!machineHere)
                {
                    if (!sim.Spend(-1, info.cost))
                        return Refuse(Tr("Not enough money."));
                    c.base = static_cast<uint16_t>((c.base & 0x7000) | GroundTile(s, sim.SoilWetness(), cx, cy));
                    c.overlay &= 0xF800;
                    sim.Puff(cx, cy);
                    return { true, Tr("The building was removed."), "bulldoze.voc" };
                }
            }
            if (o < kHayTile || o > kHayTile + 4)
            {
                return Refuse(Tr("That cannot be bulldozed."));
            }
        }
        else if (!(kPaved.Has(id) || kDirt.Has(id) || kFence.Has(id) || kGate.Has(id) || kDitchEmpty.Has(id) || kDitchFull.Has(id) ||
                   kValve.Has(id) || kTrees.Has(id) || kTrough.Has(id) || kRocks.Has(id) ||
                   // also the road bridges (family 128), the broken fence pieces 192 / 193 and the tiles 73 / 74, 113 / 114
                   // (seen live: 192, 193, 73, 113 and 172 each went for 25; user finding F33)
                   id == 172 || id == 173 || id == 192 || id == 193 || id == 73 || id == 74 || id == 113 || id == 114 ||
                   // building tile 217 = empty slot picture (open buildings without structure record)
                   // building tiles 440-480 = closed building pictures (sheds/barns/silos without structure record)
                   id == 217 || (id >= 440 && id <= 480)))
            {
                return Refuse();
            }
        if (!sim.Spend(-1, info.cost))
        {
            return Refuse(Tr("Not enough money."));
        }
        if (const int it = sim.ItemAt(cx, cy, 300))
            sim.RemoveItem(it);
        if (const int it = sim.ItemAt(cx, cy, 299))
            sim.RemoveItem(it);
        sim.Puff(cx, cy);
        if (c.HasObject())
        {
            c.base &= static_cast<uint16_t>(~0x800);
            c.overlay &= 0xF800;
        }
        else if ((c.base & 0x1000) && (c.base & 0x2000))
        {
            // a cell over water (a bridge on a river) gets the water back (water tile 39 + 16, flags 0x3000)
            c.base = static_cast<uint16_t>((c.base & 0xF800) | 0x3000 | 55);
            ReshapeAround(s, cx, cy);
        }
        else
        {
            SetBase(s, cx, cy, GroundTile(s, sim.SoilWetness(), cx, cy));
            ReshapeAround(s, cx, cy);
        }
        return { true, "", "bulldoze.voc" };
    }

    // placement: what the target cell must hold
    bool fits = false;
    switch (tool)
    {
    case Tool::Gate: fits = id == kFence.base || id == kFence.base + 1; break; // only a straight fence piece
    case Tool::Valve: fits = kDitchEmpty.Has(id) || kDitchFull.Has(id); break;
    case Tool::PavedRoad:
    case Tool::DirtRoad: fits = kGround.Has(id); break; // a road goes on ground only (not over the other road kind)
    case Tool::Ditch: fits = kGround.Has(id); break;    // on a road it is a bridge (below)
    case Tool::Fence:
    case Tool::Trees: fits = kGround.Has(id); break;    // the original's dispatcher takes bare ground only, no road

    default: fits = Buildable(id); break;
    }
    // A road on a ditch (tiles 87-109) or on water (39-69), or a ditch on a road, becomes a road bridge (tile 172,
    // whichever way it runs; the cell keeps its water flags) at the bridge price. The bridge keeps its picture; the
    // road and ditch pieces around it connect to it.
    const bool roadTool = tool == Tool::PavedRoad || tool == Tool::DirtRoad;
    if (!fits && !HasObject(s, cx, cy) &&
        ((roadTool && ((id >= 87 && id <= 109) || (id >= 39 && id <= 69))) ||
         (tool == Tool::Ditch && (kPaved.Has(id) || kDirt.Has(id)))))
    {
        if (!sim.Spend(-1, kBridgeCost))
            return Refuse(Tr("Not enough money."));
        SetBase(s, cx, cy, kBridge.base);
        ReshapeAround(s, cx, cy);
        return { true, "", "ploptool.voc" };
    }
    if (!fits && !HasObject(s, cx, cy) && s.scalars["opt_autodoze"] && tool != Tool::Gate && tool != Tool::Valve && AutoDozable(id))
    {
        // AutoDoze: clear a rock or tree first at the bulldoze price; roads, fences and ditches stay
        if (!sim.Spend(-1, GetToolInfo(Tool::Bulldoze).cost))
            return Refuse(Tr("Not enough money."));
        SetBase(s, cx, cy, GroundTile(s, sim.SoilWetness(), cx, cy));
        ReshapeAround(s, cx, cy);
        fits = true;
    }
    if (!fits || HasObject(s, cx, cy))
        return Refuse();
    if (!sim.Spend(-1, info.cost))
        return Refuse(Tr("Not enough money."));

    switch (tool)
    {
    case Tool::PavedRoad: SetBase(s, cx, cy, kPaved.base); break;
    case Tool::DirtRoad: SetBase(s, cx, cy, kDirt.base); break;
    case Tool::Fence: SetBase(s, cx, cy, kFence.base); break;
    case Tool::Gate: SetBase(s, cx, cy, kGate.base + (id == kFence.base + 1 ? 2 : 0)); break; // 177 -> 188, 178 -> 190
    case Tool::Ditch: SetBase(s, cx, cy, kDitchEmpty.base); break;
    case Tool::Valve: SetBase(s, cx, cy, kValve.base); break;
    case Tool::Trough:
        SetBase(s, cx, cy, kTrough.base + 1);
        sim.NewItem(299, 256, cx, cy); // a full trough, refilled every week
        break;
    case Tool::Trees: SetBase(s, cx, cy, kTreeBase + static_cast<int>(sim.Random()() & 15)); break;
    case Tool::Hay:
    {
        MapCell& c = s.world.At(cx, cy);
        c.base |= 0x800;
        c.overlay = static_cast<uint16_t>((c.overlay & 0xF800) | kHayTile);
        // an emptied pile's record stays in use on its cell (as in the original); new hay there refills it, so a cell
        // never holds two hay records (engine choice: what the original does here is not known)
        if (const int it = sim.ItemAt(cx, cy, 300))
            sim.RefillItem(it, 512);
        else
            sim.NewItem(300, 512, cx, cy);
        break;
    }
    default: break;
    }
    ReshapeAround(s, cx, cy);
    return { true, "", tool == Tool::Trees || tool == Tool::Hay || tool == Tool::Trough ? "plopitem.voc" : "ploptool.voc" };
}

bool FieldPositionOk(GameState& s, Simulation& sim, int x, int y, std::string& why) { return FieldClear(s, sim, x, y, why); }

bool AutoDozable(int id) { return (id >= 535 && id <= 538) || (id >= 131 && id <= 146); }


bool BuildModeAvailable(Tool tool)
{
    switch (tool)
    {
    case Tool::PavedRoad: case Tool::DirtRoad: case Tool::Fence: case Tool::Ditch: case Tool::Trees:
        return true;
    default:
        return false;
    }
}

bool BuildShapeTileSkipped(const GameState& s, Tool tool, int x, int y)
{
    if (!s.world.In(x, y))
        return false;
    const MapCell& c = s.world.At(x, y);
    const int id = c.BaseTile();
    switch (tool)
    {
    case Tool::PavedRoad:
    case Tool::DirtRoad:
        return kPaved.Has(id) || kDirt.Has(id) || kBridge.Has(id) || kGate.Has(id); // roads run through a gate
    case Tool::Fence:
        return kFence.Has(id) || kGate.Has(id);
    case Tool::Ditch:
        return kDitchEmpty.Has(id) || kDitchFull.Has(id) || kBridge.Has(id) || kValve.Has(id);
    case Tool::Trees:
        return kTrees.Has(id);
    default:
        return false;
    }
}

int BuildCellCost(const GameState& s, Simulation& sim, Tool tool, int x, int y, int param)
{
    (void)sim, (void)param;
    if (!BuildModeAvailable(tool) || !s.world.In(x, y))
        return -1;
    const MapCell& c = s.world.At(x, y);
    if (c.overlay & 0x4000) // town land takes no tools
        return -1;
    const int id = c.BaseTile();
    if (c.HasObject())
        return -1;
    const bool owned = s.PlotOwner(x / 8, y / 8) == 1;
    if (tool == Tool::Fence && !owned)
        return -1;
    bool fits = false;
    switch (tool)
    {
    case Tool::PavedRoad:
    case Tool::DirtRoad:
    case Tool::Ditch:
    case Tool::Fence:
    case Tool::Trees:
        fits = kGround.Has(id);
        break;
    default:
        return -1;
    }
    if (fits)
        return GetToolInfo(tool).cost;

    const bool roadTool = tool == Tool::PavedRoad || tool == Tool::DirtRoad;
    if ((roadTool && ((id >= 87 && id <= 109) || (id >= 39 && id <= 69))) ||
        (tool == Tool::Ditch && (kPaved.Has(id) || kDirt.Has(id))))
        return kBridgeCost;

    const auto autodoze = s.scalars.find("opt_autodoze");
    if (autodoze != s.scalars.end() && autodoze->second && AutoDozable(id))
        return GetToolInfo(tool).cost + GetToolInfo(Tool::Bulldoze).cost;
    return -1;
}

namespace {

struct BuildQueueItem
{
    int turns, price, firstTurn, steps, state;
};

struct BuildQueueWorse
{
    // The shortest path wins even if it needs more turns. Among equally short paths take the fewest turns, then the
    // lowest price (so that saving on a tree never makes a path zigzag), then keep the first turn furthest from the start. Remaining ties keep the lower direction / cell index.
    bool operator()(const BuildQueueItem& a, const BuildQueueItem& b) const
    {
        if (a.steps != b.steps) return a.steps > b.steps;
        if (a.turns != b.turns) return a.turns > b.turns;
        if (a.price != b.price) return a.price > b.price;
        if (a.firstTurn != b.firstTurn) return a.firstTurn < b.firstTurn;
        return a.state > b.state;
    }
};

} // namespace

static BuildPath PlanPath(const GameState& s, Simulation& sim, Tool tool, int sx, int sy, int tx, int ty, int param,
                          bool allowBlockedTarget, bool ignoreAvailability)
{
    BuildPath result;
    if (!s.world.In(sx, sy) || !s.world.In(tx, ty))
        return result;
    if (BuildCellCost(s, sim, tool, sx, sy, param) < 0 && !BuildShapeTileSkipped(s, tool, sx, sy))
        return result; // a press on an unusable start cancels at once and never starts a preview
    if (!ignoreAvailability && !allowBlockedTarget && BuildCellCost(s, sim, tool, tx, ty, param) < 0 &&
        !BuildShapeTileSkipped(s, tool, tx, ty))
        return result;
    // A preview may end on a blocked target, and its last-resort geometric route ignores availability altogether.
    auto usable = [&](int x, int y) {
        return ignoreAvailability || (allowBlockedTarget && x == tx && y == ty) ||
               BuildShapeTileSkipped(s, tool, x, y) ||
               BuildCellCost(s, sim, tool, x, y, param) >= 0;
    };
    if (sx == tx && sy == ty)
    {
        result.cells.emplace_back(sx, sy);
        return result;
    }
    // a skipped tile is free, and one that cannot be built on (only in a preview) has no price
    auto priceOf = [&](int x, int y) {
        return BuildShapeTileSkipped(s, tool, x, y) ? 0 : std::max(0, BuildCellCost(s, sim, tool, x, y, param));
    };

    // East, west, south, north (also the deterministic final tie-break order).
    static const int dx[4] = { 1, -1, 0, 0 }, dy[4] = { 0, 0, 1, -1 };
    const int n = s.world.size, total = n * n * 4, INF = std::numeric_limits<int>::max() / 4, NONE = -INF;
    auto stateId = [n](int x, int y, int dir) { return ((y * n + x) * 4) + dir; };
    std::vector<int> bestTurns(static_cast<size_t>(total), INF), bestPrice(static_cast<size_t>(total), INF), bestFirst(static_cast<size_t>(total), NONE),
        bestSteps(static_cast<size_t>(total), INF), parent(static_cast<size_t>(total), -1);
    std::priority_queue<BuildQueueItem, std::vector<BuildQueueItem>, BuildQueueWorse> open;
    auto better = [&](int turns, int price, int first, int steps, int state) {
        if (steps != bestSteps[state]) return steps < bestSteps[state];
        if (turns != bestTurns[state]) return turns < bestTurns[state];
        if (price != bestPrice[state]) return price < bestPrice[state];
        return first > bestFirst[state];
    };
    auto push = [&](int x, int y, int dir, int turns, int priceBefore, int first, int steps, int from) {
        const int state = stateId(x, y, dir), price = priceBefore + priceOf(x, y);
        if (!better(turns, price, first, steps, state))
            return;
        bestTurns[state] = turns;
        bestPrice[state] = price;
        bestFirst[state] = first;
        bestSteps[state] = steps;
        parent[state] = from;
        open.push({ turns, price, first, steps, state });
    };

    for (int dir = 0; dir < 4; ++dir)
    {
        const int x = sx + dx[dir], y = sy + dy[dir];
        if (s.world.In(x, y) && usable(x, y))
            push(x, y, dir, 0, 0, -1, 1, -2);
    }
    while (!open.empty())
    {
        const BuildQueueItem cur = open.top();
        open.pop();
        if (cur.turns != bestTurns[cur.state] || cur.price != bestPrice[cur.state] || cur.firstTurn != bestFirst[cur.state] || cur.steps != bestSteps[cur.state])
            continue;
        const int cell = cur.state / 4, dir = cur.state % 4, x = cell % n, y = cell / n;
        if (x == tx && y == ty)
        {
            std::vector<std::pair<int, int>> reversed;
            for (int at = cur.state; at >= 0;)
            {
                const int c = at / 4;
                reversed.emplace_back(c % n, c / n);
                if (parent[at] == -2)
                {
                    reversed.emplace_back(sx, sy);
                    break;
                }
                at = parent[at];
            }
            result.cells.assign(reversed.rbegin(), reversed.rend());
            return result;
        }
        for (int nextDir = 0; nextDir < 4; ++nextDir)
        {
            const int nx = x + dx[nextDir], ny = y + dy[nextDir];
            if (!s.world.In(nx, ny) || !usable(nx, ny))
                continue;
            const int turns = cur.turns + (nextDir != dir ? 1 : 0);
            const int first = nextDir != dir && cur.firstTurn < 0 ? cur.steps : cur.firstTurn;
            push(nx, ny, nextDir, turns, cur.price, first, cur.steps + 1, cur.state);
        }
    }
    return result;
}

BuildPath PlanBuildPath(const GameState& s, Simulation& sim, Tool tool, int sx, int sy, int tx, int ty, int param)
{
    return PlanPath(s, sim, tool, sx, sy, tx, ty, param, false, false);
}

BuildPath PlanStraightPreview(const GameState& s, Simulation& sim, Tool tool, int sx, int sy, int tx, int ty, int param)
{
    BuildPath path = PlanPath(s, sim, tool, sx, sy, tx, ty, param, true, false);
    return path.cells.empty() ? PlanPath(s, sim, tool, sx, sy, tx, ty, param, true, true) : path;
}

BuildPath PlanFillPreview(const GameState& s, int sx, int sy, int tx, int ty)
{
    BuildPath area;
    if (!s.world.In(sx, sy) || !s.world.In(tx, ty))
        return area;
    const int x0 = std::min(sx, tx), x1 = std::max(sx, tx);
    const int y0 = std::min(sy, ty), y1 = std::max(sy, ty);
    area.cells.reserve(static_cast<size_t>((x1 - x0 + 1) * (y1 - y0 + 1)));
    for (int y = y0; y <= y1; ++y)
        for (int x = x0; x <= x1; ++x)
            area.cells.emplace_back(x, y);
    return area;
}

BuildPath PlanOutlinePreview(const GameState& s, int sx, int sy, int tx, int ty)
{
    BuildPath outline;
    if (!s.world.In(sx, sy) || !s.world.In(tx, ty))
        return outline;
    const int x0 = std::min(sx, tx), x1 = std::max(sx, tx);
    const int y0 = std::min(sy, ty), y1 = std::max(sy, ty);
    const int width = x1 - x0 + 1, height = y1 - y0 + 1;
    outline.cells.reserve(static_cast<size_t>(width == 1 || height == 1 ? width * height : 2 * (width + height) - 4));
    for (int y = y0; y <= y1; ++y)
        for (int x = x0; x <= x1; ++x)
            if (x == x0 || x == x1 || y == y0 || y == y1)
                outline.cells.emplace_back(x, y);
    return outline;
}

TileOffer OfferOnTile(const GameState& s, Simulation& sim, Tool tool, int x, int y)
{
    TileOffer offer;
    offer.cost = GetToolInfo(tool).cost;
    if (!s.world.In(x, y))
        return offer;
    const MapCell& c = s.world.At(x, y);
    const int id = c.BaseTile();
    if (kBridge.Has(id) && (tool == Tool::PavedRoad || tool == Tool::DirtRoad || tool == Tool::Ditch))
    {
        // already a bridge: named as one too, as a road's own tile keeps the road's name and price
        offer.bridge = true;
        offer.cost = kBridgeCost;
        return offer;
    }
    if (BuildModeAvailable(tool))
    {
        const int cost = BuildCellCost(s, sim, tool, x, y);
        if (cost < 0 || kGround.Has(id))
            return offer;
        if (AutoDozable(id))
            offer.bulldoze = GetToolInfo(Tool::Bulldoze).cost;
        else
        {
            offer.bridge = true; // the only other thing these tools can go on
            offer.cost = cost;
        }
    }
    else if (tool == Tool::Hay || tool == Tool::Trough)
    {
        const auto autodoze = s.scalars.find("opt_autodoze");
        if (autodoze != s.scalars.end() && autodoze->second && AutoDozable(id) && !c.HasObject() && !(c.overlay & 0x4000))
            offer.bulldoze = GetToolInfo(Tool::Bulldoze).cost;
    }
    return offer;
}

std::vector<std::pair<int, int>> BuildShapePrices(const GameState& s, Simulation& sim, Tool tool,
                                                  const std::vector<std::pair<int, int>>& cells, int param)
{
    std::map<int, int> prices;
    int cleared = 0; // the rocks and trees AutoDoze bulldozes first
    for (const auto& [x, y] : cells)
    {
        if (BuildShapeTileSkipped(s, tool, x, y))
            continue;
        const int cost = BuildCellCost(s, sim, tool, x, y, param);
        const bool dozed = cost >= 0 && AutoDozable(s.world.At(x, y).BaseTile());
        cleared += dozed;
        ++prices[cost >= 0 && !dozed ? cost : GetToolInfo(tool).cost];
    }
    std::vector<std::pair<int, int>> result(prices.begin(), prices.end());
    if (cleared)
        result.emplace_back(GetToolInfo(Tool::Bulldoze).cost, cleared);
    return result;
}

std::vector<bool> BuildShapeBlockedTiles(const GameState& s, Simulation& sim, Tool tool, const BuildPath& path, int param)
{
    std::vector<bool> blocked;
    blocked.reserve(path.cells.size());
    for (const auto& [x, y] : path.cells)
    {
        blocked.push_back(!BuildShapeTileSkipped(s, tool, x, y) && BuildCellCost(s, sim, tool, x, y, param) < 0);
    }
    return blocked;
}

bool CanBuildStraightPath(const GameState& s, Simulation& sim, Tool tool, const BuildPath& path, int param, std::string* why)
{
    if (why)
        why->clear();
    if (path.cells.empty())
        return false;
    (void)sim;
    // Dry-run the whole route on a copy: this catches every refusal the real tools would give, including changing
    // tile shapes, AutoDoze, bridges, prompts and running out of money, without touching the live game state.
    GameState trial = s;
    Simulation trialSim(trial);
    bool anyWork = false;
    for (const auto& [x, y] : path.cells)
    {
        if (BuildShapeTileSkipped(trial, tool, x, y))
            continue; // already the tool's own kind: pass over it without placing or paying again
        anyWork = true;
        const EditResult r = ApplyTool(trial, trialSim, tool, x, y, param);
        if (!r.ok)
        {
            if (why)
                *why = r.message; // e.g. the tool's own "Not enough money."
            return false;
        }
    }
    return anyWork; // nothing to place at all is a failed Straight attempt for every tool
}

int BuildModeSelfTest()
{
    int failures = 0;
    auto check = [&](bool ok, const std::string& what) {
        std::printf("%s %s\n", ok ? "ok  " : "FAIL", what.c_str());
        if (!ok) ++failures;
    };
    using Cell = std::pair<int, int>;
    auto ground = [](GameState& s) {
        s.ResizeMap(kOriginalMapSize);
        for (int x = 0; x < s.world.size; ++x)
            for (int y = 0; y < s.world.size; ++y)
                s.world.At(x, y).base = 15;
        for (int c = 0; c < s.Plots(); ++c)
            for (int r = 0; r < s.Plots(); ++r)
                s.SetPlotOwner(c, r, 1);
        s.items.assign(512 * 12, 0);
        s.structures.assign(127 * 70, 0);
        s.cash = 1000000;
        s.scalars["opt_autodoze"] = 0;
    };
    auto turns = [](const std::vector<Cell>& p) {
        int n = 0, last = -1;
        for (size_t i = 1; i < p.size(); ++i)
        {
            const int dx = p[i].first - p[i - 1].first, dy = p[i].second - p[i - 1].second;
            const int dir = dx == 1 ? 0 : dx == -1 ? 1 : dy == 1 ? 2 : 3;
            if (last >= 0 && dir != last) ++n;
            last = dir;
        }
        return n;
    };

    std::printf("-- build modes: available tools\n");
    const Tool supported[] = { Tool::PavedRoad, Tool::DirtRoad, Tool::Fence, Tool::Ditch, Tool::Trees };
    bool all = true;
    for (Tool tool : supported) all = all && BuildModeAvailable(tool);
    check(all, "Straight, Fill and Outline are available for roads, fences, ditches and trees");
    bool others = true;
    for (Tool tool : { Tool::None, Tool::Move, Tool::Examine, Tool::Gate, Tool::Valve, Tool::Hay, Tool::Trough, Tool::Plant,
                       Tool::Spray, Tool::Place, Tool::Bulldoze })
        others = others && !BuildModeAvailable(tool);
    check(others, "tools without alternate build modes are left in Freeform");

    GameState s;
    ground(s);
    Simulation sim(s);
    std::printf("-- build modes: straight and shortest paths\n");
    auto expect = [&](const char* what, Tool tool, int sx, int sy, int tx, int ty, const std::vector<Cell>& want) {
        const BuildPath p = PlanBuildPath(s, sim, tool, sx, sy, tx, ty);
        check(p.cells == want, what);
    };
    expect("a horizontal drag builds the line from the press to the release", Tool::PavedRoad, 10, 10, 13, 10,
           { { 10, 10 }, { 11, 10 }, { 12, 10 }, { 13, 10 } });
    expect("a reversed vertical drag builds the same straight line in reverse", Tool::DirtRoad, 13, 12, 13, 9,
           { { 13, 12 }, { 13, 11 }, { 13, 10 }, { 13, 9 } });
    expect("a diagonal prefers the longer horizontal leg, turning furthest from the start", Tool::Fence, 10, 10, 14, 12,
           { { 10, 10 }, { 11, 10 }, { 12, 10 }, { 13, 10 }, { 14, 10 }, { 14, 11 }, { 14, 12 } });
    expect("a diagonal with a longer vertical leg turns after going straight down first", Tool::DirtRoad, 10, 10, 12, 15,
           { { 10, 10 }, { 10, 11 }, { 10, 12 }, { 10, 13 }, { 10, 14 }, { 10, 15 }, { 11, 15 }, { 12, 15 } });

    const BuildPath fullRoad = PlanBuildPath(s, sim, Tool::PavedRoad, 10, 10, 13, 10);
    check(CanBuildStraightPath(s, sim, Tool::PavedRoad, fullRoad), "a fully usable, affordable route passes the whole-route check");
    GameState poor = s;
    Simulation poorSim(poor);
    poor.cash = 119;
    std::string shortfall;
    check(!CanBuildStraightPath(poor, poorSim, Tool::PavedRoad, fullRoad, 0, &shortfall) && shortfall == Tr("Not enough money."),
          "one coin short rejects the whole four-tile road with the existing Not enough money message");
    const auto poorBlocked = BuildShapeBlockedTiles(poor, poorSim, Tool::PavedRoad, fullRoad);
    check(poorBlocked.size() == fullRoad.cells.size() && std::none_of(poorBlocked.begin(), poorBlocked.end(), [](bool b) { return b; }),
          "an unaffordable route has no blocked tiles to mark with obstacle crosses");
    poor.cash = 120;
    check(CanBuildStraightPath(poor, poorSim, Tool::PavedRoad, fullRoad), "the exact price makes the whole road buildable");

    GameState detour;
    ground(detour);
    detour.world.At(14, 11).base = 131; // a tree blocks the far end of the usual horizontal-first L
    Simulation detourSim(detour);
    BuildPath around = PlanBuildPath(detour, detourSim, Tool::DirtRoad, 10, 10, 14, 12);
    check(around.cells == std::vector<Cell>{ { 10, 10 }, { 10, 11 }, { 10, 12 }, { 11, 12 }, { 12, 12 }, { 13, 12 }, { 14, 12 } },
          "an obstacle makes the other one-turn diagonal path win");

    GameState blocked;
    ground(blocked);
    blocked.world.At(12, 10).base = 131;
    Simulation blockedSim(blocked);
    const BuildPath aroundRow = PlanBuildPath(blocked, blockedSim, Tool::DirtRoad, 10, 10, 15, 10);
    bool adjacent = !aroundRow.cells.empty();
    for (size_t i = 1; i < aroundRow.cells.size(); ++i)
        adjacent = adjacent && std::abs(aroundRow.cells[i].first - aroundRow.cells[i - 1].first) +
                                         std::abs(aroundRow.cells[i].second - aroundRow.cells[i - 1].second) == 1;
    bool clear = true;
    for (const auto& c : aroundRow.cells) clear = clear && c != Cell{ 12, 10 };
    check(adjacent && clear && aroundRow.cells.front() == Cell{ 10, 10 } && aroundRow.cells.back() == Cell{ 15, 10 } &&
              turns(aroundRow.cells) == 2 && aroundRow.cells.size() == 8,
          "a blocked straight row takes the shortest two-turn detour around the obstacle");

    GameState shortcut;
    ground(shortcut);
    for (const Cell& blockedCell : { Cell{ 1, 5 }, Cell{ 2, 1 }, Cell{ 2, 4 }, Cell{ 4, 3 }, Cell{ 4, 4 }, Cell{ 5, 2 }, Cell{ 5, 4 }, Cell{ 5, 6 } })
        shortcut.world.At(blockedCell.first, blockedCell.second).base = 131;
    Simulation shortcutSim(shortcut);
    const BuildPath shortWay = PlanBuildPath(shortcut, shortcutSim, Tool::DirtRoad, 1, 3, 5, 3);
    check(shortWay.cells.size() == 11 && turns(shortWay.cells) == 4 && shortWay.cells.front() == Cell{ 1, 3 } &&
              shortWay.cells.back() == Cell{ 5, 3 },
          "a shorter ten-step, four-turn route wins over a longer twelve-step, three-turn route");

    GameState wall;
    ground(wall);
    for (int y = 0; y < wall.world.size; ++y) wall.world.At(20, y).base = 131;
    Simulation wallSim(wall);
    check(PlanBuildPath(wall, wallSim, Tool::PavedRoad, 18, 10, 23, 10).cells.empty(),
          "a wall across the whole map gives no path");
    const BuildPath wallPreview = PlanStraightPreview(wall, wallSim, Tool::PavedRoad, 18, 10, 23, 10);
    check(wallPreview.cells == std::vector<Cell>{ { 18, 10 }, { 19, 10 }, { 20, 10 }, { 21, 10 }, { 22, 10 }, { 23, 10 } },
          "the full route stays highlighted even when no buildable path exists at all");
    check(!CanBuildStraightPath(wall, wallSim, Tool::PavedRoad, wallPreview), "an obstructed fallback route is rejected as a whole");
    const BuildPath badStartPreview = PlanStraightPreview(wall, wallSim, Tool::PavedRoad, 20, 10, 23, 10);
    check(badStartPreview.cells.empty(), "a press on an obstacle starts no preview, so it cannot show a red starting tile");
    BuildPath badStartTile;
    badStartTile.cells.emplace_back(20, 10);
    check(!CanBuildStraightPath(wall, wallSim, Tool::PavedRoad, badStartTile), "an unusable pressed tile is rejected before a drag can start");
    wall.world.At(20, 10).base = 15;
    wall.world.At(23, 10).base = 131;
    check(PlanBuildPath(wall, wallSim, Tool::PavedRoad, 18, 10, 23, 10).cells.empty(),
          "an obstacle on the released tile gives no placement path");
    const BuildPath blockedPreview = PlanStraightPreview(wall, wallSim, Tool::PavedRoad, 18, 10, 23, 10);
    check(blockedPreview.cells == std::vector<Cell>{ { 18, 10 }, { 19, 10 }, { 20, 10 }, { 21, 10 }, { 22, 10 }, { 23, 10 } },
          "a held drag still previews the route when hovering an obstacle, ending on the blocked tile");
    check(!CanBuildStraightPath(wall, wallSim, Tool::PavedRoad, blockedPreview), "a preview ending on an obstacle is rejected as a whole");
    const auto straightBlocked = BuildShapeBlockedTiles(wall, wallSim, Tool::PavedRoad, blockedPreview);
    check(straightBlocked.size() == blockedPreview.cells.size() && straightBlocked[5] &&
              std::count(straightBlocked.begin(), straightBlocked.end(), true) == 1,
          "the failed Straight preview flags its blocked target for the obstacle cross");

    std::printf("-- build modes: tool-specific obstacles and costs\n");
    wall.world.At(23, 10).base = 15;
    wall.world.At(20, 10).base = 161; // a dirt road across the line: a ditch crosses it with a bridge
    check(BuildCellCost(wall, wallSim, Tool::Ditch, 20, 10) == 40, "a ditch across an existing road is priced as a bridge");
    const BuildPath bridged = PlanBuildPath(wall, wallSim, Tool::Ditch, 18, 10, 23, 10);
    check(bridged.cells == std::vector<Cell>{ { 18, 10 }, { 19, 10 }, { 20, 10 }, { 21, 10 }, { 22, 10 }, { 23, 10 } },
          "a ditch uses a bridge through an existing road instead of detouring");
    check(BuildCellCost(wall, wallSim, Tool::PavedRoad, 20, 10) == -1, "a road cannot normally be built over an existing road");
    const std::vector<Cell> roadRow{ { 18, 10 }, { 19, 10 }, { 20, 10 }, { 21, 10 }, { 22, 10 }, { 23, 10 } };
    check(BuildShapeTileSkipped(wall, Tool::PavedRoad, 20, 10),
          "an existing dirt road is the same road type and is skipped by Paved Road");
    const BuildPath pavedOverDirt = PlanBuildPath(wall, wallSim, Tool::PavedRoad, 18, 10, 23, 10);
    check(pavedOverDirt.cells == roadRow && CanBuildStraightPath(wall, wallSim, Tool::PavedRoad, pavedOverDirt),
          "Paved Road goes straight across an existing Dirt Road without rebuilding it");
    const auto skippedBlocked = BuildShapeBlockedTiles(wall, wallSim, Tool::PavedRoad, pavedOverDirt);
    check(skippedBlocked.size() == pavedOverDirt.cells.size() &&
              std::none_of(skippedBlocked.begin(), skippedBlocked.end(), [](bool b) { return b; }),
          "a skipped same-kind road is not flagged as an obstacle");
    wall.world.At(20, 10).base = 150; // now a paved road across the line
    check(BuildShapeTileSkipped(wall, Tool::DirtRoad, 20, 10),
          "an existing paved road is the same road type and is skipped by Dirt Road");
    const BuildPath dirtOverPaved = PlanBuildPath(wall, wallSim, Tool::DirtRoad, 18, 10, 23, 10);
    check(dirtOverPaved.cells == roadRow && CanBuildStraightPath(wall, wallSim, Tool::DirtRoad, dirtOverPaved),
          "Dirt Road goes straight across an existing Paved Road without rebuilding it");

    GameState dz;
    ground(dz);
    dz.world.At(12, 10).base = 131;
    dz.scalars["opt_autodoze"] = 1;
    Simulation dzSim(dz);
    check(BuildCellCost(dz, dzSim, Tool::PavedRoad, 12, 10) == 55, "AutoDoze lets a road through a tree at the combined price");
    const BuildPath dozed = PlanBuildPath(dz, dzSim, Tool::PavedRoad, 10, 10, 13, 10);
    check(dozed.cells.size() == 4, "AutoDoze clears trees along the planned straight road");
    auto offers = [](const GameState& s, Simulation& sim, Tool tool, int x, int y, int cost, int bulldoze, bool bridge) {
        const TileOffer o = OfferOnTile(s, sim, tool, x, y);
        // what is shown must be what a press takes
        GameState paid = s;
        Simulation paidSim(paid);
        const auto before = paid.cash;
        const bool ok = ApplyTool(paid, paidSim, tool, x, y).ok;
        return o.cost == cost && o.bulldoze == bulldoze && o.bridge == bridge && (!ok || before - paid.cash == cost + bulldoze);
    };
    check(offers(dz, dzSim, Tool::PavedRoad, 12, 10, 30, 25, false) && offers(dz, dzSim, Tool::Hay, 12, 10, GetToolInfo(Tool::Hay).cost, 25, false) &&
              offers(dz, dzSim, Tool::PavedRoad, 11, 10, 30, 0, false),
          "a hovered tree adds the bulldozing to the tool's price with AutoDoze on, bare ground does not");
    dz.scalars["opt_autodoze"] = 0;
    check(offers(dz, dzSim, Tool::PavedRoad, 12, 10, 30, 0, false) && offers(dz, dzSim, Tool::Hay, 12, 10, GetToolInfo(Tool::Hay).cost, 0, false),
          "with AutoDoze off a hovered tree adds nothing");
    dz.scalars["opt_autodoze"] = 1;
    check(offers(wall, wallSim, Tool::Ditch, 20, 10, 40, 0, true) && offers(wall, wallSim, Tool::PavedRoad, 20, 10, 30, 0, false),
          "a ditch over a road is offered as a bridge, a road over a road is not");
    using Prices = std::vector<std::pair<int, int>>;
    check(BuildShapePrices(dz, dzSim, Tool::PavedRoad, dozed.cells) == Prices{ { 30, 4 }, { 25, 1 } },
          "the shown cost counts an AutoDoze tile at the plain price and the bulldozing on its own");
    check(BuildShapePrices(dz, dzSim, Tool::PavedRoad, { { 12, 10 } }) == Prices{ { 30, 1 }, { 25, 1 } },
          "a single AutoDoze tile shows its bulldozing on its own as well");
    check(BuildShapePrices(wall, wallSim, Tool::Ditch, roadRow) == Prices{ { 40, 1 }, { 80, 5 } },
          "the shown cost counts a bridge tile at the bridge price");
    check(BuildShapePrices(wall, wallSim, Tool::PavedRoad, roadRow) == Prices{ { 30, 5 } },
          "the shown cost leaves out a skipped tile");

    {
        std::printf("-- build modes: gates and valves are passed over\n");
        GameState pen;
        ground(pen);
        Simulation penSim(pen);
        const BuildPath ring = PlanOutlinePreview(pen, 10, 10, 16, 16);
        for (const auto& [x, y] : ring.cells)
            if (y != 16) // three sides of the pen
                ApplyTool(pen, penSim, Tool::Fence, x, y);
        const bool gate = ApplyTool(pen, penSim, Tool::Gate, 13, 10).ok;
        const int gateTile = pen.world.At(13, 10).BaseTile();
        check(gate && CanBuildStraightPath(pen, penSim, Tool::Fence, ring) &&
                  BuildShapePrices(pen, penSim, Tool::Fence, ring.cells) == Prices{ { 50, 7 } },
              "a fence Outline closes a pen that has a gate, and only the missing side is paid for");
        for (const auto& [x, y] : ring.cells)
            if (!BuildShapeTileSkipped(pen, Tool::Fence, x, y))
                ApplyTool(pen, penSim, Tool::Fence, x, y);
        check(pen.world.At(13, 10).BaseTile() == gateTile, "the gate stays as it was");
        const BuildPath through = PlanBuildPath(pen, penSim, Tool::PavedRoad, 13, 7, 13, 13);
        check(through.cells.size() == 7 && CanBuildStraightPath(pen, penSim, Tool::PavedRoad, through) &&
                  BuildShapePrices(pen, penSim, Tool::PavedRoad, through.cells) == Prices{ { 30, 6 } },
              "a road goes straight through the gate, which costs nothing");
        const BuildPath beside = PlanBuildPath(pen, penSim, Tool::PavedRoad, 12, 7, 12, 13);
        check(beside.cells.size() == 9, "a road that meets the fence goes round through the gate");

        GameState water;
        ground(water);
        Simulation waterSim(water);
        for (int x = 10; x < 15; ++x)
            ApplyTool(water, waterSim, Tool::Ditch, x, 10);
        const bool valve = ApplyTool(water, waterSim, Tool::Valve, 12, 10).ok;
        const int valveTile = water.world.At(12, 10).BaseTile();
        const BuildPath row = PlanBuildPath(water, waterSim, Tool::Ditch, 10, 10, 18, 10);
        check(valve && row.cells.size() == 9 && CanBuildStraightPath(water, waterSim, Tool::Ditch, row) &&
                  BuildShapePrices(water, waterSim, Tool::Ditch, row.cells) == Prices{ { 80, 4 } } &&
                  CanBuildStraightPath(water, waterSim, Tool::Ditch, PlanFillPreview(water, 10, 10, 18, 10)),
              "a ditch is made longer straight over its valve");
        for (const auto& [x, y] : row.cells)
            if (!BuildShapeTileSkipped(water, Tool::Ditch, x, y))
                ApplyTool(water, waterSim, Tool::Ditch, x, y);
        check(water.world.At(12, 10).BaseTile() == valveTile, "the valve stays as it was");

        std::printf("-- build modes: equally short routes\n");
        GameState trees;
        ground(trees);
        trees.scalars["opt_autodoze"] = 1;
        for (int x = 11; x <= 20; ++x)
            trees.world.At(x, 10).base = 131;
        Simulation treesSim(trees);
        auto total = [&](const BuildPath& p) {
            int sum = 0;
            for (const auto& [price, n] : BuildShapePrices(trees, treesSim, Tool::PavedRoad, p.cells))
                sum += price * n;
            return sum;
        };
        const BuildPath corner = PlanBuildPath(trees, treesSim, Tool::PavedRoad, 10, 10, 20, 15);
        check(corner.cells.size() == 16 && turns(corner.cells) == 1 && total(corner) == 480,
              "with one turn either way the cheaper corner wins");
        for (int y = 11; y <= 15; ++y)
            trees.world.At(15, y).base = 131;
        trees.world.At(13, 15).base = 131;
        const BuildPath neat = PlanBuildPath(trees, treesSim, Tool::PavedRoad, 10, 11, 14, 15);
        check(neat.cells.size() == 9 && turns(neat.cells) == 1, "saving on a tree never adds a turn");
    }
    bool applied = !dozed.cells.empty();
    for (const auto& [x, y] : dozed.cells)
    {
        const EditResult r = ApplyTool(dz, dzSim, Tool::PavedRoad, x, y);
        applied = applied && r.ok && kPaved.Has(dz.world.At(x, y).BaseTile());
    }
    check(applied && dz.cash == 1000000 - (30 * 3 + 55), "applying the planned road clears the tree, paves every tile and charges once each");

    std::printf("-- build modes: same-kind tiles are skipped\n");
    const std::vector<Cell> rowLine{ { 10, 10 }, { 11, 10 }, { 12, 10 }, { 13, 10 }, { 14, 10 }, { 15, 10 } };
    for (Tool tool : supported)
    {
        GameState same;
        ground(same);
        Simulation sameSim(same);
        const EditResult first = ApplyTool(same, sameSim, tool, 12, 10);
        const BuildPath p = PlanBuildPath(same, sameSim, tool, 10, 10, 15, 10);
        int need = 0;
        for (const auto& [x, y] : p.cells)
            if (!BuildShapeTileSkipped(same, tool, x, y))
                ++need;
        bool ok = first.ok && p.cells == rowLine && need == 5 && BuildShapeTileSkipped(same, tool, 12, 10) &&
                  CanBuildStraightPath(same, sameSim, tool, p);
        const int64_t before = same.cash;
        if (ok)
            for (const auto& [x, y] : p.cells)
                if (!BuildShapeTileSkipped(same, tool, x, y))
                    ok = ApplyTool(same, sameSim, tool, x, y).ok && ok;
        if (ok)
            ok = same.cash == before - 5 * GetToolInfo(tool).cost;
        bool allBuilt = true;
        for (const auto& [x, y] : p.cells)
            allBuilt = allBuilt && BuildShapeTileSkipped(same, tool, x, y);
        check(ok && allBuilt, std::string("Straight skips an existing ") + GetToolInfo(tool).name + " tile, builds the other five and charges once each");
        check(!CanBuildStraightPath(same, sameSim, tool, p),
              std::string("Straight ") + GetToolInfo(tool).name + " with nothing left to place is rejected");
    }

    GameState every;
    ground(every);
    Simulation everySim(every);
    bool allPlaced = true;
    int row = 4;
    for (Tool tool : supported)
    {
        const BuildPath p = PlanBuildPath(every, everySim, tool, 20, row, 23, row);
        allPlaced = allPlaced && p.cells.size() == 4;
        for (const auto& [x, y] : p.cells)
        {
            const EditResult r = ApplyTool(every, everySim, tool, x, y);
            allPlaced = allPlaced && r.ok;
        }
        row += 4;
    }
    check(allPlaced, "a Straight drag builds every supported tool");

    std::printf("-- build modes: Fill rectangles\n");
    GameState fill;
    ground(fill);
    const BuildPath fillPreview = PlanFillPreview(fill, 13, 12, 10, 10);
    check(fillPreview.cells == std::vector<Cell>{ { 10, 10 }, { 11, 10 }, { 12, 10 }, { 13, 10 },
                                                  { 10, 11 }, { 11, 11 }, { 12, 11 }, { 13, 11 },
                                                  { 10, 12 }, { 11, 12 }, { 12, 12 }, { 13, 12 } },
          "Fill previews the inclusive rectangle in row-major order regardless of drag direction");
    check(PlanFillPreview(fill, 10, 10, 10, 10).cells == std::vector<Cell>{ { 10, 10 } },
          "a one-cell Fill preview contains only the pressed tile");
    check(PlanFillPreview(fill, -1, 10, 10, 10).cells.empty() && PlanFillPreview(fill, 10, 10, 200, 10).cells.empty(),
          "a Fill rectangle with an out-of-bounds corner has no preview");

    bool fillAll = true;
    for (Tool tool : supported)
    {
        GameState areaState;
        ground(areaState);
        Simulation areaSim(areaState);
        const BuildPath area = PlanFillPreview(areaState, 24, 21, 22, 20);
        bool ok = area.cells.size() == 6 && CanBuildStraightPath(areaState, areaSim, tool, area);
        const int64_t before = areaState.cash;
        if (ok)
            for (const auto& [x, y] : area.cells)
                ok = ApplyTool(areaState, areaSim, tool, x, y).ok && ok;
        if (ok)
            ok = areaState.cash == before - 6 * GetToolInfo(tool).cost;
        bool allDone = true;
        for (const auto& [x, y] : area.cells)
            allDone = allDone && BuildShapeTileSkipped(areaState, tool, x, y);
        if (ok && allDone)
            ok = !CanBuildStraightPath(areaState, areaSim, tool, area);
        if (!ok)
            fillAll = false;
    }
    check(fillAll, "Fill builds a complete rectangle for every supported tool, charges once per tile, and rejects an already-complete rectangle");

    GameState fillSkip;
    ground(fillSkip);
    Simulation fillSkipSim(fillSkip);
    ApplyTool(fillSkip, fillSkipSim, Tool::Fence, 12, 11);
    ApplyTool(fillSkip, fillSkipSim, Tool::Fence, 14, 12);
    const BuildPath fillSkipBox = PlanFillPreview(fillSkip, 12, 11, 14, 12);
    int fillSkipNew = 0;
    for (const auto& [x, y] : fillSkipBox.cells)
        if (!BuildShapeTileSkipped(fillSkip, Tool::Fence, x, y))
            ++fillSkipNew;
    check(fillSkipBox.cells.size() == 6 && fillSkipNew == 4 && CanBuildStraightPath(fillSkip, fillSkipSim, Tool::Fence, fillSkipBox),
          "Fill skips existing same-type tiles inside its rectangle and charges only for the four new ones");

    GameState fillBlocked;
    ground(fillBlocked);
    fillBlocked.world.At(23, 21).base = 131; // a tree blocks the rectangle without AutoDoze
    Simulation fillBlockedSim(fillBlocked);
    const BuildPath blockedBox = PlanFillPreview(fillBlocked, 22, 20, 24, 21);
    check(blockedBox.cells.size() == 6 && !CanBuildStraightPath(fillBlocked, fillBlockedSim, Tool::Fence, blockedBox),
          "Fill keeps the whole rectangle highlighted when one tile blocks it, and rejects the whole rectangle");
    const auto fillBlockedFlags = BuildShapeBlockedTiles(fillBlocked, fillBlockedSim, Tool::Fence, blockedBox);
    check(fillBlockedFlags.size() == blockedBox.cells.size() && fillBlockedFlags[4] &&
              std::count(fillBlockedFlags.begin(), fillBlockedFlags.end(), true) == 1,
          "the blocked Fill preview flags its blocked tile for an obstacle cross");
    fillBlocked.world.At(24, 20).base = 131; // a second tree in the same rectangle
    const auto fillTwoFlags = BuildShapeBlockedTiles(fillBlocked, fillBlockedSim, Tool::Fence, blockedBox);
    check(fillBlockedFlags.size() == 6 && fillTwoFlags[2] && fillTwoFlags[4] &&
              std::count(fillTwoFlags.begin(), fillTwoFlags.end(), true) == 2,
          "every blocked Fill tile is flagged, not just the first one");

    std::printf("-- build modes: Outline perimeters\n");
    const BuildPath outlinePreview = PlanOutlinePreview(fill, 13, 12, 10, 10);
    check(outlinePreview.cells == std::vector<Cell>{ { 10, 10 }, { 11, 10 }, { 12, 10 }, { 13, 10 },
                                                     { 10, 11 }, { 13, 11 },
                                                     { 10, 12 }, { 11, 12 }, { 12, 12 }, { 13, 12 } },
          "Outline previews only the rectangle's perimeter in row-major order regardless of drag direction");
    check(PlanOutlinePreview(fill, 10, 10, 10, 13).cells == std::vector<Cell>{ { 10, 10 }, { 10, 11 }, { 10, 12 }, { 10, 13 } } &&
              PlanOutlinePreview(fill, 10, 10, 14, 10).cells == std::vector<Cell>{ { 10, 10 }, { 11, 10 }, { 12, 10 }, { 13, 10 }, { 14, 10 } } &&
              PlanOutlinePreview(fill, 10, 10, 10, 10).cells == std::vector<Cell>{ { 10, 10 } },
          "Outline keeps every tile of a one-row, one-column or one-tile rectangle");
    check(PlanOutlinePreview(fill, -1, 10, 10, 10).cells.empty() && PlanOutlinePreview(fill, 10, 10, 200, 10).cells.empty(),
          "an Outline rectangle with an out-of-bounds corner has no preview");

    bool outlineAll = true;
    for (Tool tool : supported)
    {
        GameState outlineState;
        ground(outlineState);
        Simulation outlineSim(outlineState);
        const BuildPath ring = PlanOutlinePreview(outlineState, 22, 20, 24, 22);
        const bool centerExcluded = std::find(ring.cells.begin(), ring.cells.end(), Cell{ 23, 21 }) == ring.cells.end();
        bool ok = ring.cells.size() == 8 && centerExcluded && CanBuildStraightPath(outlineState, outlineSim, tool, ring);
        const int64_t before = outlineState.cash;
        if (ok)
            for (const auto& [x, y] : ring.cells)
                ok = ApplyTool(outlineState, outlineSim, tool, x, y).ok && ok;
        if (ok)
            ok = outlineState.cash == before - 8 * GetToolInfo(tool).cost && outlineState.world.At(23, 21).BaseTile() == 15;
        bool ringDone = true;
        for (const auto& [x, y] : ring.cells)
            ringDone = ringDone && BuildShapeTileSkipped(outlineState, tool, x, y);
        if (ok && ringDone)
            ok = !CanBuildStraightPath(outlineState, outlineSim, tool, ring);
        if (!ok)
            outlineAll = false;
    }
    check(outlineAll, "Outline builds all eight perimeter tiles for every supported tool, leaves the center untouched, charges only for the ring, and rejects an already-complete ring");

    GameState outlineSkip;
    ground(outlineSkip);
    Simulation outlineSkipSim(outlineSkip);
    ApplyTool(outlineSkip, outlineSkipSim, Tool::Fence, 22, 20);
    ApplyTool(outlineSkip, outlineSkipSim, Tool::Fence, 24, 22);
    const BuildPath outlineSkipRing = PlanOutlinePreview(outlineSkip, 22, 20, 24, 22);
    int outlineNew = 0;
    for (const auto& [x, y] : outlineSkipRing.cells)
        if (!BuildShapeTileSkipped(outlineSkip, Tool::Fence, x, y))
            ++outlineNew;
    check(outlineSkipRing.cells.size() == 8 && outlineNew == 6 && CanBuildStraightPath(outlineSkip, outlineSkipSim, Tool::Fence, outlineSkipRing),
          "Outline skips existing same-type tiles on its perimeter and charges only for the six new ones");

    GameState outlineInterior;
    ground(outlineInterior);
    outlineInterior.world.At(23, 21).base = 131; // a tree in the hollow center is outside the outline entirely
    Simulation outlineInteriorSim(outlineInterior);
    const BuildPath cleanRing = PlanOutlinePreview(outlineInterior, 22, 20, 24, 22);
    check(cleanRing.cells.size() == 8 && CanBuildStraightPath(outlineInterior, outlineInteriorSim, Tool::Fence, cleanRing),
          "Outline ignores obstacles inside the hollow center because its interior is not part of the selection");

    GameState outlineBlocked;
    ground(outlineBlocked);
    outlineBlocked.world.At(23, 20).base = 131; // a tree on the perimeter blocks the ring
    Simulation outlineBlockedSim(outlineBlocked);
    const BuildPath blockedRing = PlanOutlinePreview(outlineBlocked, 22, 20, 24, 22);
    check(blockedRing.cells.size() == 8 && !CanBuildStraightPath(outlineBlocked, outlineBlockedSim, Tool::Fence, blockedRing),
          "Outline rejects the whole ring when one of its perimeter tiles is blocked");
    const auto outlineBlockedFlags = BuildShapeBlockedTiles(outlineBlocked, outlineBlockedSim, Tool::Fence, blockedRing);
    check(outlineBlockedFlags.size() == blockedRing.cells.size() && outlineBlockedFlags[1] &&
              std::count(outlineBlockedFlags.begin(), outlineBlockedFlags.end(), true) == 1,
          "the blocked Outline preview flags the blocked perimeter tile, not the ring as a whole");

    GameState large;
    large.ResizeMap(kLargeMapSize);
    for (int x = 0; x < large.world.size; ++x)
        for (int y = 0; y < large.world.size; ++y)
            large.world.At(x, y).base = 15;
    large.cash = 0;
    Simulation largeSim(large);
    check(PlanBuildPath(large, largeSim, Tool::DirtRoad, 10, 10, 18, 14).cells.size() == 13,
          "the planner follows the larger world's grid too");
    return failures ? 1 : 0;
}

} // namespace osf
