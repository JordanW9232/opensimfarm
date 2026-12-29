// OpenSimFarm - an open re-implementation of SimFarm. Copyright (c) 2026 OpenSimFarm developers.
// Licensed under the GNU General Public License version 3 (see LICENSE.txt).
#pragma once
#include "game/GameState.h"
#include "game/Simulation.h"

#include <functional>
#include <string>
#include <utility>
#include <vector>

namespace osf {

// The EDIT palette tools.
enum class Tool
{
    None, Move, Examine, PavedRoad, DirtRoad, Fence, Gate, Ditch, Valve, Hay, Trough, Trees, Bulldoze, Plant, Spray, Place,
};

// How a line tool is placed. Freeform is the original click / drag behavior. Straight goes from the pressed tile to the
// released one by the shortest path, Fill builds the whole rectangle between them and Outline only its perimeter.
enum class BuildMode
{
    Freeform, Straight, Fill, Outline,
};
bool BuildModeAvailable(Tool tool); // Paved Road, Dirt Road, Fence, Ditch, Trees

// What the tool costs on this tile now (including a bridge or AutoDoze), or -1 where it cannot be placed.
int BuildCellCost(const GameState& s, Tool tool, int x, int y);
// A tile that already holds what the tool builds: either road for a road tool (also a road bridge or a gate), a fence or
// its gate, a ditch (also its bridge or valve), a tree. The alternate modes pass over it without building or charging.
bool BuildShapeTileSkipped(const GameState& s, Tool tool, int x, int y);

struct BuildPath
{
    std::vector<std::pair<int, int>> cells;
};
// The route from one tile to another, both included, with every tile buildable or skipped; empty when there is none. The
// shortest wins, then the fewest turns, then the lowest price, then the first turn furthest from the start.
BuildPath PlanBuildPath(const GameState& s, Tool tool, int sx, int sy, int tx, int ty);
// The route to show while it is chosen. As above, but it may end on a blocked tile, and it goes straight through the
// obstacles when there is no way around them. Empty when the start itself is unusable.
BuildPath PlanStraightPreview(const GameState& s, Tool tool, int sx, int sy, int tx, int ty);
// Every tile of the rectangle with these opposite corners, and only its perimeter. Empty when a corner is off the map.
BuildPath PlanFillPreview(const GameState& s, int sx, int sy, int tx, int ty);
BuildPath PlanOutlinePreview(const GameState& s, int sx, int sy, int tx, int ty);
// What one press of the tool on this tile would do, for the status row: the price of the piece, what AutoDoze adds (0 =
// nothing to clear), and whether it becomes a bridge or already is one. A tile the tool cannot go on gives its plain price.
struct TileOffer
{
    int cost = 0, bulldoze = 0;
    bool bridge = false;
};
TileOffer OfferOnTile(const GameState& s, Tool tool, int x, int y);
// What the tiles still to place cost: (price of one tile, how many), the lowest price first, then AutoDoze's bulldozing as
// an entry of its own. A blocked tile counts at the tool's plain price; skipped tiles are left out.
std::vector<std::pair<int, int>> BuildShapePrices(const GameState& s, Tool tool,
                                                  const std::vector<std::pair<int, int>>& cells);
// One flag per tile: true where the tool cannot be placed. Too little money blocks no tile.
std::vector<bool> BuildShapeBlockedTiles(const GameState& s, Tool tool, const std::vector<std::pair<int, int>>& cells);
// Whether there is at least one tile to place and all of them can be built and paid for now: a shape is built whole or not
// at all. When not, why gets the tool's reason (may be empty).
bool CanBuildShape(const GameState& s, Tool tool, const BuildPath& path, int param = 0, std::string* why = nullptr);

// Headless checks of the build-mode path planner and its tile rules.
int BuildModeSelfTest();

struct ToolInfo
{
    const char* name;
    int cost;      // per cell; 0 = free / priced elsewhere
    int paletteTile; // icon for the palette
};
const ToolInfo& GetToolInfo(Tool t);

struct EditResult
{
    bool ok = false;
    std::string message;   // shown in the status strip (may be empty)
    std::string sound;     // effect to play, e.g. "uhoh.voc"
};

// Applies a tool to map cell (cx, cy). param = crop slot for Plant, spray job (6..9) for Spray.
EditResult ApplyTool(GameState& s, Simulation& sim, Tool tool, int cx, int cy, int param = 0);

// Tile helpers shared with the simulation and the map view.
int GroundTile(const GameState& s, int wetness, int cx, int cy);
void ReshapeAround(GameState& s, int cx, int cy);
// Options > AutoDoze: only rocks (535-538) and trees (131-146) are bulldozed, at 25 each
bool AutoDozable(int id);
// whether a new field can go with its top-left corner at (x, y); why = the reason when not
bool FieldPositionOk(GameState& s, Simulation& sim, int x, int y, std::string& why);
// The fence of a newly owned plot: along each side whose neighbouring plot is not yours, the edge cells
// that are ground, rock or tree become fence, then the shapes are redone.
void FencePlot(GameState& s, int col, int row);
// The homestead picture for a wealth tier 0-5, drawn from the farm's corner cell (x, y): yard tiles,
// from tier 3 the yard pieces, and the 2 x 2 house.
void DrawHomestead(GameState& s, int x, int y, int tier);
// Town plots, from the town layout file (40 x 24 tile ids, 5 x 3 blocks of 8 x 8): a newly placed plot
// shows the block's roads on bare ground (an airport its whole block) and gets the town flag on every cell; at every
// level change the plot is drawn again by its type and level. rand() is the G2 shift register.
void PlaceTownPlotCells(GameState& s, const std::vector<uint16_t>& layout, int col, int row, int type);
void RedrawTownPlot(GameState& s, const std::vector<uint16_t>& layout, int col, int row, const std::function<int()>& rand);

} // namespace osf
