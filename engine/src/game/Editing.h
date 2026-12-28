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

// How a line tool is placed. Freeform is the original click / drag behavior; Straight goes from the pressed tile to
// the released tile along the shortest path, using the fewest turns, then the lowest price, when lengths tie; Fill builds every tile in the
// rectangle whose opposite corners are the pressed and released tiles; Outline builds only that rectangle's perimeter.
enum class BuildMode
{
    Freeform, Straight, Fill, Outline,
};
bool BuildModeAvailable(Tool tool); // Paved Road, Dirt Road, Fence, Ditch, Trees

// The cells a tool may be placed on in the current state, and their total cost (including a bridge or AutoDoze).
// -1 means the tool cannot be placed there. The planner uses these as walls; it does not spend or change the state.
int BuildCellCost(const GameState& s, Simulation& sim, Tool tool, int x, int y, int param = 0);
// Alternate modes pass through a tile already holding what the selected tool builds: an existing paved or dirt
// road piece (or a road bridge or a gate) for either road tool, fence or its gate, ditch pieces (or a ditch's bridge or
// valve), or tree.
// Such a tile is skipped: it is not placed again, changed, or charged for.
bool BuildShapeTileSkipped(const GameState& s, Tool tool, int x, int y);

// A route from the pressed cell to the released cell, both ends included. It prefers the shortest path; among
// equally short paths it takes the fewest turns, then the lowest price, then turns as far from the start as possible.
struct BuildPath
{
    std::vector<std::pair<int, int>> cells;
};
// A complete route whose every tile can be built now; empty when there is none.
BuildPath PlanBuildPath(const GameState& s, Simulation& sim, Tool tool, int sx, int sy, int tx, int ty, int param = 0);
// The route shown while the mouse is held after a valid start. It always stays visible, even when the full route
// cannot be built: it avoids unusable tiles when it can, and falls back to the plain geometric route when no such
// route exists. An unusable start returns no preview because the press cancels the drag at once.
BuildPath PlanStraightPreview(const GameState& s, Simulation& sim, Tool tool, int sx, int sy, int tx, int ty, int param = 0);
// Every tile in the rectangle whose opposite corners are (sx, sy) and (tx, ty), both included. It covers the
// rectangle whether dragged in any direction or in either corner order. Out-of-bounds endpoints return no preview.
BuildPath PlanFillPreview(const GameState& s, int sx, int sy, int tx, int ty);
// The perimeter of that rectangle in row-major order, with both corners and all four sides included. A rectangle
// that is only one row or one column wide (including one tile) has every cell on its perimeter.
BuildPath PlanOutlinePreview(const GameState& s, int sx, int sy, int tx, int ty);
// What one press of the tool on this tile would do, for the status row: the price of the piece, the AutoDoze charge that
// comes on top (0 = nothing to clear), and whether the piece becomes a bridge (a road over water or a ditch, a ditch
// across a road) or the tile already is one. Any other tile the tool cannot go on gives the tool's plain price.
struct TileOffer
{
    int cost = 0, bulldoze = 0;
    bool bridge = false;
};
TileOffer OfferOnTile(const GameState& s, Simulation& sim, Tool tool, int x, int y);
// What the tiles still to place cost: (price of one tile, how many tiles at that price), the lowest price first. A
// bridge tile has its own price; a tile that cannot be built counts at the tool's plain price. An AutoDoze tile counts
// at the tool's plain price too, and the bulldozing comes as one more entry at the end: (25, tiles to clear). Skipped
// tiles are left out, so a shape of nothing but skipped tiles gives an empty list.
std::vector<std::pair<int, int>> BuildShapePrices(const GameState& s, Simulation& sim, Tool tool,
                                                  const std::vector<std::pair<int, int>>& cells, int param = 0);
// One flag per planned/previewed tile: true when that tile cannot be built now (wrong terrain, occupied, not owned,
// town land...), skipping tiles that already hold the selected tool's own kind. An unaffordable route has no blocked
// flags. The UI draws its obstacle X on every flagged tile of a failed preview.
std::vector<bool> BuildShapeBlockedTiles(const GameState& s, Simulation& sim, Tool tool, const BuildPath& path, int param = 0);
// True only when the route has at least one tile to place and every such tile can be built now and paid for.
// Alternate modes check this before changing anything, so an area that cannot be completed in full builds nothing.
bool CanBuildStraightPath(const GameState& s, Simulation& sim, Tool tool, const BuildPath& path, int param = 0,
                          std::string* why = nullptr);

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
