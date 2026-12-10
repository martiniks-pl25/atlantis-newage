#include "dungeon.h"
#include "game.h"
#include "gamedata.h"
#include "aregion.h"
#include "object.h"
#include "events.h"
#include "quests.h"
#include "namegen.h"
#include "logger.hpp"
#include "rng.hpp"

#include <unordered_set>
#include <unordered_map>
#include <deque>
#include <queue>
#include <algorithm>
#include <sstream>
#include <format>
#include <span>
#include <iomanip>
#include <limits>

// ---------------------------------------------------------------------------
// Dungeon type table — add new themes here.
// ---------------------------------------------------------------------------
const std::vector<DungeonTypeDef> DungeonTypeDefs = {
    {   // DUNGEON_KOBOLD_WARRENS — easy, open burrow network; dominant early
        "Kobold Warrens", "A dark burrow.",
        6, 10,
        { {I_KOBOLD,10,50}, {I_TROLL,3,10} }, "Kobolds",
        { {I_KOBOLD,30,80}, {I_TROLL,5,15}, {I_ETTIN,2,5} }, "Warden",
        I_ETTIN,
        DungeonGenStyle::BFS_NETWORK, 50,
        75, 25,  // turn 1: 75%;  turn 40+: 25%
        8,       // dying_turns (+2): BFS/small — 5 rooms max dist, 3 moves + margin
        12       // max_lifetime_turns: collapses after 12 turns even if boss alive
    },
    {   // DUNGEON_SKELETON_RUINS — winding crypt corridors
        "Skeleton Ruins", "Ancient ruins.",
        8, 12,
        { {I_SKELETON,10,50}, {I_UNDEAD,2,8} }, "Undead",
        { {I_SKELETON,80,200}, {I_UNDEAD,10,30}, {I_LICH,2,5} }, "Warden",
        I_LICH,
        DungeonGenStyle::DFS_CORRIDOR, 20,
        25, 25,  // turn 1: 25%;  turn 40+: 25%
        12,      // dying_turns (+2): DFS/medium — up to 10 rooms deep
        12       // max_lifetime_turns
    },
    {   // DUNGEON_DEMON_PIT — open pit network
        "Demon Pit", "A burning gate.",
        8, 12,
        { {I_IMP,10,50}, {I_DEMON,2,8} }, "Demons",
        { {I_IMP,50,150}, {I_DEMON,10,25}, {I_DEVIL,1,1} }, "Warden",
        I_DEVIL,
        DungeonGenStyle::BFS_NETWORK, 50,
        0, 25,   // turn 1: 0%;   turn 40+: 25%
        10,      // dying_turns (+2): BFS/medium — open network, shorter paths
        12       // max_lifetime_turns
    },
    {   // DUNGEON_DRAGON_LAIR — meandering lair with side tunnels
        "Dragon Lair", "A dragon's maw.",
        10, 16,
        { {I_LIZARD,2,8}, {I_WYVERN,1,2} }, "Dragonkin",
        { {I_LIZARD,10,20}, {I_WYVERN,3,7}, {I_DRAGON,1,2} }, "Warden",
        I_DRAGON,
        DungeonGenStyle::DFS_CORRIDOR, 30,
        0, 25,   // turn 1: 0%;   turn 40+: 25%
        12,      // dying_turns (+2): DFS/large — up to 14 rooms deep
        12       // max_lifetime_turns
    },
    {   // DUNGEON_PIRATE_HIDEOUT — triggered by EXPLORE TMAP; never auto-spawns (weight=0)
        // Coastal cave carved into cliff faces; narrow corridors (DFS), few dead ends.
        // Custom population via populate_pirate_hideout_impl(): unlike the generic
        // types, every mob entry below is always spawned (no primary/half-count
        // rule), and every non-crew (non I_PIRATES) entry becomes one named unit
        // per head, placed FLAG_BEHIND the crew.
        .name                = "Sea Cave",
        .flavor              = "A hidden pirate stronghold carved into the cliff face.",
        .rooms_min           = 6,
        .rooms_max           = 9,
        .wander_mobs         = { {I_PIRATES,75,150}, {I_PIRATE_BOSUN,1,2} },
        .wander_unit_name    = "Pirates",
        .boss_mobs           = { {I_PIRATES,150,240} },
        .boss_unit_name      = "Admiral",
        .boss_kill_item      = I_PIRATE_KING,
        .gen_style           = DungeonGenStyle::DFS_CORRIDOR,
        .branch_chance       = 15,
        .weight_early        = 0,    // never auto-spawns
        .weight_late         = 0,    // never auto-spawns
        .dying_turns         = 8,    // grace to clear/leave the cove
        .max_lifetime_turns  = 12,   // victory-critical, give time to muster and assault
        .entry_mobs          = { {I_PIRATES,50,75} },
        .boss_escort         = { {I_PIRATE_KING,1,1}, {I_PIRATE_BOSUN,2,3}, {I_PIRATE_CAPTAIN,1,2} },
    },
};

/** @brief Returns the dungeon's stored name, falling back to its theme for legacy instances. */
std::string_view dungeon::bare_name(const DungeonInstance &d)
{
    if (!d.name.empty()) return d.name;
    return DungeonTypeDefs[static_cast<int>(d.type)].name;
}

/** @brief Formats a title or a bare name for use within a sentence. */
std::string dungeon::phrase_name(std::string_view name)
{
    if (name.empty()) return {};
    if (name.starts_with("The ") || name.starts_with("the ")) name.remove_prefix(4);
    return "the " + std::string(name);
}

/** @brief Formats a dungeon for a heading or report, with the old theme as a fallback. */
std::string dungeon::display_name(const DungeonInstance &d)
{
    if (!d.name.empty()) return "The " + d.name;
    return std::string(bare_name(d));
}

/** @brief Sets the title, opening date and flavor text of a surface entrance. */
static void apply_entrance_visuals(Object &entrance, const DungeonInstance &d)
{
    const auto &type = DungeonTypeDefs[static_cast<int>(d.type)];
    const bool pirate = d.type == DungeonType::DUNGEON_PIRATE_HIDEOUT;
    entrance.set_name(dungeon::display_name(d));
    entrance.describe = type.flavor;
    if (d.spawn_turn > 0) {
        const int year = (d.spawn_turn - 1) / 12 + 1;
        const int month = (d.spawn_turn - 1) % 12;
        entrance.describe += std::format(" {} in {}, Year {}.", pirate ? "Discovered" : "Opened",
                                        MonthNames[month], year);
    }
    if (pirate) {
        entrance.describe += std::format(" The pirates will receive word and abandon the cove within {} turns.",
                                         type.max_lifetime_turns);
    } else {
        entrance.describe += std::format(
            " The entrance can endure up to {} turns and will seal sooner if its guardian is slain.",
            type.max_lifetime_turns);
    }
}

/** @brief Labels the inner exit using the destination province. */
static void apply_exit_visuals(Object &exit, const ARegion &surface)
{
    exit.set_name("Exit to " + surface.name);
    exit.describe = "Leads back to " + surface.name + ".";
}

/** @brief Finds the stored entrance or exit by region and object number. */
static Object *find_dungeon_portal(ARegion *region, int number)
{
    if (!region || number < 0) return nullptr;
    Object *object = region->GetObject(number);
    return object && object->type == O_DUNGEON_ENTRANCE ? object : nullptr;
}

static int free_dungeon_portal_number(ARegion &region)
{
    for (int number = 1; number < FLEET_NUM_START; ++number) {
        if (!region.GetObject(number)) return number;
    }
    return -1;
}

/** @brief Installs both ends of a newly generated dungeon's portal. */
static void place_dungeon_portals(DungeonInstance &d, ARegion &surface, int entrance_num, ARegion *entry)
{
    auto place = [](ARegion &region, int number, int destination) {
        auto *portal = new Object(&region);
        portal->num = number;
        portal->type = O_DUNGEON_ENTRANCE;
        portal->incomplete = 0;
        portal->inner = destination;
        region.objects.push_back(portal);
        return portal;
    };

    d.entrance_object_num = entrance_num;
    apply_entrance_visuals(*place(surface, entrance_num, d.entry_region_num), d);
    if (!entry) return;
    d.exit_object_num = free_dungeon_portal_number(*entry);
    if (d.exit_object_num >= 0)
        apply_exit_visuals(*place(*entry, d.exit_object_num, surface.num), surface);
}

/** @brief Sends a private dungeon notice to factions observing the surface entrance. */
static void notify_entrance_observers(ARegion &surface, const std::list<Faction *> &factions,
                                      const std::string &message)
{
    for (auto *fac : factions) {
        if (surface.Present(fac) || GetFarsight(surface.farsees, fac))
            fac->event(message, "dungeon");
    }
}

/** @brief Adds a public lifecycle fact for a dungeon visible in the gazette. */
static void publish_dungeon_fact(Events &events, const DungeonInstance &d, DungeonEventType phase,
                                 const ARegion *surface)
{
    if (d.type == DungeonType::DUNGEON_PIRATE_HIDEOUT) return;
    auto *fact = new DungeonFact();
    fact->event_type = phase;
    fact->dungeon_name = dungeon::bare_name(d);
    fact->region_name = surface ? surface->name : "unknown";
    events.AddFact(fact);
}

/**
 * @brief Assigns names to live dungeons from legacy saves before orders execute.
 * @note Assigning in ID order makes collisions deterministic without rearranging the slots.
 */
void Game::ensure_dungeon_names()
{
    std::vector<DungeonInstance *> unnamed;
    for (auto &d : activeDungeons) {
        if (d.name.empty() && (d.state == DungeonSlotState::ACTIVE || d.state == DungeonSlotState::DYING))
            unnamed.push_back(&d);
    }
    std::sort(unnamed.begin(), unnamed.end(), [](const auto *a, const auto *b) { return a->id < b->id; });
    for (auto *d : unnamed) {
        d->name = getDungeonName(d->type, d->id, usedDungeonNames);
        usedDungeonNames.insert(d->name);
        for (int room_num : d->room_nums) {
            if (auto *room = regions.GetRegion(room_num)) room->set_name(dungeon::display_name(*d));
        }
        ARegion *surface = d->surface_region_num >= 0 ? regions.GetRegion(d->surface_region_num) : nullptr;
        if (auto *entrance = find_dungeon_portal(surface, d->entrance_object_num))
            apply_entrance_visuals(*entrance, *d);
        if (surface && d->entry_region_num >= 0) {
            if (auto *exit = find_dungeon_portal(regions.GetRegion(d->entry_region_num), d->exit_object_num))
                apply_exit_visuals(*exit, *surface);
        }
    }
}

// True if `item` is a non-pirate dungeon boss_kill_item. Pirate hideouts
// (I_PIRATE_KING) are excluded — Army::Lose() handles their loot separately.
bool is_dungeon_boss_kill_race(int item)
{
    for (const auto &td : DungeonTypeDefs) {
        if (td.boss_kill_item == I_PIRATE_KING) continue;
        if (td.boss_kill_item == item) return true;
    }
    return false;
}

int dungeon_total_cells(int levelX, int levelY)
{
    return (levelX / dungeon::CELL_SIZE) * (levelY / dungeon::CELL_SIZE);
}

// ---------------------------------------------------------------------------
// Internal helpers
// ---------------------------------------------------------------------------

// Hex-coordinate offsets for 6 directions in Atlantis offset-coordinate system.
// Valid hexes satisfy (x+y)%2==0; neighbors of (x,y) are at these offsets.
static const int HEX_DX[6] = { 0,  1,  1,  0, -1, -1 };
static const int HEX_DY[6] = {-2, -1,  1,  2,  1, -1 };

// Returns all real hex neighbors of (rx,ry) together with the direction index (0..5).
// Uses coordinate arithmetic — bypasses neighbors[] so it works after prior dungeon collapse.
static std::vector<std::pair<ARegion*,int>> coord_neighbors_with_dir(ARegionArray *da, int rx, int ry)
{
    std::vector<std::pair<ARegion*,int>> result;
    for (int dir = 0; dir < 6; dir++) {
        ARegion *nb = da->GetRegion(rx + HEX_DX[dir], ry + HEX_DY[dir]);
        if (nb) result.emplace_back(nb, dir);
    }
    return result;
}


// ---------------------------------------------------------------------------
// Game::region_has_dungeon_exit
// True if `r` is the surface region of ANY live dungeon slot, whatever its
// state. A DYING/COLLAPSING dungeon has no entrance object left, but its inner
// Exit keeps dropping escaping players into this exact hex — so a second
// entrance opening here reads as "the dungeon I just cleared never closed".
// Shared by both placement paths: auto dungeons (find_entrance_spot) and
// pirate hideouts (find_pirate_hideout_spot), which otherwise ignore spacing.
// ---------------------------------------------------------------------------
bool Game::region_has_dungeon_exit(const ARegion *r)
{
    if (!r) return false;
    for (const auto &d : activeDungeons)
        if (d.surface_region_num == r->num) return true;
    return false;
}

// ---------------------------------------------------------------------------
// Game::find_entrance_spot
// Returns a surface region suitable for a new dungeon entrance, or nullptr.
// ---------------------------------------------------------------------------
ARegion* Game::find_entrance_spot()
{
    ARegionArray *surface =
        regions.get_first_region_array_of_type(ARegionArray::LEVEL_SURFACE);
    if (!surface) return nullptr;

    for (int attempt = 0; attempt < dungeon::PLACEMENT_ATTEMPTS; attempt++) {
        int x = rng::get_random(surface->x);
        int y = rng::get_random(surface->y);
        ARegion *r = surface->GetRegion(x, y);
        if (!r) continue;
        if (r->type == R_OCEAN || r->type == R_LAKE) continue;
        if (r->town) continue;
        if (region_has_dungeon_exit(r)) continue;  // incl. DYING — its Exit still leads here

        bool too_close = false;
        for (const auto &d : activeDungeons) {
            // No visible entrance left to space this one away from; the hex
            // itself was already ruled out above.
            if (d.entrance_object_num < 0) continue;
            ARegion *existing = regions.GetRegion(d.surface_region_num);
            if (!existing) continue;
            if (regions.find_distance_between_regions(r, existing) < dungeon::MIN_DISTANCE) {
                too_close = true;
                break;
            }
        }
        if (!too_close) return r;
    }
    return nullptr;
}

// ---------------------------------------------------------------------------
// Game::generate_dungeon_cell
// Activates R_DUNGEON rooms inside the 8×8 cell via DFS or BFS, tracks which
// passages were traversed, then seals ALL hex walls and re-opens only those
// passages.  This gives true wall semantics: adjacent rooms without a passage
// cannot be moved between.
// Fills d.entry_region_num, d.boss_region_num, d.room_nums.
// ---------------------------------------------------------------------------
void Game::generate_dungeon_cell(DungeonInstance &d)
{
    ARegionArray *da =
        regions.get_first_region_array_of_type(ARegionArray::LEVEL_DUNGEON);

    const int CS   = dungeon::CELL_SIZE;
    const int bx   = d.cell_x * CS;
    const int by   = d.cell_y * CS;
    const auto &td = DungeonTypeDefs[(int)d.type];
    int target     = td.rooms_min + rng::get_random(td.rooms_max - td.rooms_min + 1);

    // Collect all real hexes in this cell.
    std::vector<ARegion*> cell_hexes;
    std::unordered_set<int> cell_set;
    for (int dy = 0; dy < CS; dy++)
        for (int dx = 0; dx < CS; dx++) {
            ARegion *r = da->GetRegion(bx + dx, by + dy);
            if (r) { cell_hexes.push_back(r); cell_set.insert(r->num); }
        }
    if (cell_hexes.empty()) return;

    // Pick ENTRY from edge hexes (border of the cell).
    std::vector<ARegion*> edge_hexes;
    for (auto *r : cell_hexes) {
        int rx = r->xloc - bx, ry = r->yloc - by;
        if (rx == 0 || rx == CS-1 || ry == 0 || ry == CS-1)
            edge_hexes.push_back(r);
    }
    ARegion *entry = edge_hexes[rng::get_random((int)edge_hexes.size())];

    // ---------------------------------------------------------------------------
    // Frontier-based room selection with passage tracking.
    // DFS (pop_back) → narrow corridors with dead ends.
    // BFS (pop_front) → star-shaped open network.
    // ---------------------------------------------------------------------------
    bool use_dfs = (td.gen_style == DungeonGenStyle::DFS_CORRIDOR);

    std::vector<ARegion*> active;
    std::unordered_set<int> visited;
    std::deque<ARegion*> frontier;
    // Each passage: (from_num, to_num, dir) where dir is the direction FROM→TO.
    std::vector<std::tuple<int,int,int>> passages;

    // Seed with entry (no incoming passage).
    visited.insert(entry->num);
    active.push_back(entry);
    frontier.push_back(entry);

    while (!frontier.empty() && (int)active.size() < target) {
        ARegion *cur = use_dfs ? frontier.back() : frontier.front();
        if (use_dfs) frontier.pop_back(); else frontier.pop_front();

        auto nbs = coord_neighbors_with_dir(da, cur->xloc, cur->yloc);
        // Keep only in-cell, unvisited candidates.
        std::vector<std::pair<ARegion*,int>> valid;
        for (auto &[nb, dir] : nbs)
            if (cell_set.count(nb->num) && !visited.count(nb->num))
                valid.emplace_back(nb, dir);

        // Shuffle for layout variety.
        for (int i = (int)valid.size()-1; i > 0; i--) {
            int j = rng::get_random(i+1);
            std::swap(valid[i], valid[j]);
        }

        // Always carve the first neighbor (ensures connectivity).
        if (!valid.empty() && (int)active.size() < target) {
            auto [nb, dir] = valid[0];
            visited.insert(nb->num);
            active.push_back(nb);
            frontier.push_back(nb);
            passages.emplace_back(cur->num, nb->num, dir);
        }

        // Each additional candidate gets a branch_chance% shot.
        for (size_t k = 1; k < valid.size() && (int)active.size() < target; k++) {
            if (rng::get_random(100) < td.branch_chance) {
                auto [nb, dir] = valid[k];
                visited.insert(nb->num);
                active.push_back(nb);
                frontier.push_back(nb);
                passages.emplace_back(cur->num, nb->num, dir);
            }
        }
    }

    // ---------------------------------------------------------------------------
    // BOSS room = farthest from ENTRY by BFS through passage graph.
    // Run BFS using passage adjacency so distance reflects actual corridor length.
    // ---------------------------------------------------------------------------
    std::unordered_set<int> active_set;
    for (auto *r : active) active_set.insert(r->num);

    // Build adjacency from passages (bidirectional).
    std::unordered_map<int, std::vector<int>> adj;
    for (auto &[fn, tn, dir] : passages) {
        adj[fn].push_back(tn);
        adj[tn].push_back(fn);
    }

    std::unordered_map<int,int> dist;
    std::queue<int> bfsq;
    dist[entry->num] = 0;
    bfsq.push(entry->num);
    ARegion *boss_room = entry;
    int max_dist = 0;
    while (!bfsq.empty()) {
        int cur_num = bfsq.front(); bfsq.pop();
        for (int nb_num : adj[cur_num]) {
            if (!dist.count(nb_num)) {
                dist[nb_num] = dist[cur_num] + 1;
                if (dist[nb_num] > max_dist) {
                    max_dist = dist[nb_num];
                    boss_room = regions.GetRegion(nb_num);
                }
                bfsq.push(nb_num);
            }
        }
    }

    // ---------------------------------------------------------------------------
    // Activate rooms and apply wall sealing.
    // 1. Set terrain to R_DUNGEON for all active rooms.
    // 2. Null ALL neighbors[] for every active room (seal all walls).
    // 3. Re-open only the passage directions recorded during generation.
    // Nulled pointers persist through WriteRegions/ReadRegions.
    // ---------------------------------------------------------------------------
    for (auto *r : active) {
        r->type = R_DUNGEON;
        r->set_name(dungeon::display_name(d));
        // Self-heal: a cell recycled from a collapsed dungeon may have lost its
        // O_DUMMY (see ProcessDungeons collapse reset). Guarantee one so that
        // GetDummy() is never null when monsters/players move into these rooms.
        if (!r->GetDummy()) r->objects.push_back(new Object(r));
    }

    for (auto *r : active)
        for (int dir = 0; dir < NDIRS; dir++)
            r->neighbors[dir] = nullptr;

    for (auto &[from_num, to_num, dir] : passages) {
        ARegion *a = regions.GetRegion(from_num);
        ARegion *b = regions.GetRegion(to_num);
        if (a && b) {
            a->neighbors[dir]          = b;
            b->neighbors[(dir+3) % NDIRS] = a;
        }
    }

    d.entry_region_num = entry->num;
    d.boss_region_num  = (boss_room ? boss_room->num : entry->num);
    d.room_nums.clear();
    for (auto *r : active) d.room_nums.push_back(r->num);
}

// ---------------------------------------------------------------------------
// Game::populate_dungeon
// Spawns wandering mobs in corridor rooms and the boss unit in the boss room.
// ---------------------------------------------------------------------------
void Game::populate_dungeon(const DungeonInstance &d)
{
    const auto &td = DungeonTypeDefs[(int)d.type];
    Faction *mfac = GetFaction(factions, monfaction);

    for (int rnum : d.room_nums) {
        ARegion *r = regions.GetRegion(rnum);
        if (!r) continue;

        if (rnum == d.boss_region_num) {
            // Boss unit: all boss_mobs entries always included.
            if (td.boss_mobs.empty()) continue;
            const auto &bm0 = td.boss_mobs[0];
            Unit *boss = GetNewUnit(mfac, 0);
            boss->MakeWMon(td.boss_unit_name, bm0.item,
                           bm0.min + rng::get_random(bm0.max - bm0.min + 1));
            for (size_t i = 1; i < td.boss_mobs.size(); i++) {
                const auto &bm = td.boss_mobs[i];
                boss->items.SetNum(bm.item, bm.min + rng::get_random(bm.max - bm.min + 1));
            }
            boss->guard = GUARD_NONE;
            boss->MoveUnit(r->GetDummy());
            boss->free = 0;  // Elder: full loot immediately
            boss->UpdateMonsterDescription();
            // The guaranteed resource-map drop is granted at kill time in
            // Army::Lose() (see is_dungeon_boss_kill_race), so it works for every
            // boss regardless of when it spawned — no pre-stored inventory needed.

        } else {
            // Wander unit (corridor or entry room).
            // Entry room: primary mob only, half count — light guard.
            // Corridor rooms: primary + all secondaries always present.
            if (td.wander_mobs.empty()) continue;
            const auto &wm0 = td.wander_mobs[0];
            Unit *mob = GetNewUnit(mfac, 0);
            if (rnum == d.entry_region_num) {
                int count = std::max(1, (wm0.min + rng::get_random(wm0.max - wm0.min + 1)) / 2);
                mob->MakeWMon(td.wander_unit_name, wm0.item, count);
            } else {
                mob->MakeWMon(td.wander_unit_name, wm0.item,
                              wm0.min + rng::get_random(wm0.max - wm0.min + 1));
                for (size_t i = 1; i < td.wander_mobs.size(); i++) {
                    const auto &wm = td.wander_mobs[i];
                    mob->items.SetNum(wm.item, wm.min + rng::get_random(wm.max - wm.min + 1));
                }
            }
            mob->guard = GUARD_NONE;
            mob->MoveUnit(r->GetDummy());
            mob->free = 0;  // Elder: full loot immediately
            mob->UpdateMonsterDescription();
        }
    }
}

// ---------------------------------------------------------------------------
// Game::try_spawn_dungeon
// One spawn attempt: find surface spot + free cell, generate, populate.
// ---------------------------------------------------------------------------
void Game::try_spawn_dungeon()
{
    ARegionArray *da =
        regions.get_first_region_array_of_type(ARegionArray::LEVEL_DUNGEON);
    if (!da) return;

    int grid_x = da->x / dungeon::CELL_SIZE;
    int grid_y = da->y / dungeon::CELL_SIZE;

    // Build occupied cell set.
    std::unordered_set<int> occupied;
    for (const auto &d : activeDungeons)
        occupied.insert(d.cell_x * 1000 + d.cell_y);

    // Collect free cells.
    std::vector<std::pair<int,int>> free_cells;
    for (int cx = 0; cx < grid_x; cx++)
        for (int cy = 0; cy < grid_y; cy++)
            if (!occupied.count(cx * 1000 + cy))
                free_cells.push_back({cx, cy});

    if (free_cells.empty()) return;

    ARegion *surface_r = find_entrance_spot();
    if (!surface_r) return;
    const int entrance_num = free_dungeon_portal_number(*surface_r);
    if (entrance_num < 0) return;

    auto [cx, cy] = free_cells[rng::get_random((int)free_cells.size())];

    DungeonInstance d;
    d.id         = nextDungeonId++;

    // Turn-based weighted type selection: interpolate weight_early→weight_late over 40 turns.
    {
        float p = std::min(TurnNumber(), 40) / 40.0f;
        std::vector<int> weights;
        int total_weight = 0;
        for (const auto &td : DungeonTypeDefs) {
            int w = std::max(0, (int)(td.weight_early + (td.weight_late - td.weight_early) * p));
            weights.push_back(w);
            total_weight += w;
        }
        d.type = (DungeonType)0;
        if (total_weight > 0) {
            int roll = rng::get_random(total_weight);
            int acc = 0;
            for (int i = 0; i < (int)weights.size(); i++) {
                acc += weights[i];
                if (roll < acc) { d.type = (DungeonType)i; break; }
            }
        }
    }
    d.state      = DungeonSlotState::ACTIVE;
    d.phase_turn = 0;
    d.spawn_turn = TurnNumber();
    d.cell_x     = cx;
    d.cell_y     = cy;
    d.surface_region_num = surface_r->num;
    d.name = getDungeonName(d.type, d.id, usedDungeonNames);

    generate_dungeon_cell(d);
    if (d.room_nums.empty()) return;  // generation failed (shouldn't happen)

    place_dungeon_portals(d, *surface_r, entrance_num, regions.GetRegion(d.entry_region_num));
    populate_dungeon(d);
    activeDungeons.push_back(d);
    usedDungeonNames.insert(d.name);

    notify_entrance_observers(*surface_r, factions, "The entrance to " + dungeon::phrase_name(d.name)
                              + " has opened in " + surface_r->name + ".");
    publish_dungeon_fact(*events, d, DungeonEventType::SPAWN, surface_r);
    logger::write("Dungeon #" + std::to_string(d.id) + " spawned: " +
                  DungeonTypeDefs[(int)d.type].name + " at region " +
                  std::to_string(surface_r->num) + ", " +
                  std::to_string((int)d.room_nums.size()) + " rooms.");
}

int Game::find_dungeon_instance_for_region(int region_num)
{
    for (size_t i = 0; i < activeDungeons.size(); i++) {
        auto &rooms = activeDungeons[i].room_nums;
        if (std::find(rooms.begin(), rooms.end(), region_num) != rooms.end())
            return (int)i;
    }
    return -1;
}

/** @brief Identifies treasure-map rooms whose location is withheld from public reports. */
bool Game::is_pirate_hideout_room(const ARegion *region)
{
    if (!region || !region->level || region->level->levelType != ARegionArray::LEVEL_DUNGEON)
        return false;
    const int index = find_dungeon_instance_for_region(region->num);
    return index >= 0 && activeDungeons[index].type == DungeonType::DUNGEON_PIRATE_HIDEOUT;
}

// ---------------------------------------------------------------------------
// DungeonReportIndex — see dungeon.h for why only ACTIVE/DYING are indexed.
// ---------------------------------------------------------------------------
DungeonReportIndex::DungeonReportIndex(const std::vector<DungeonInstance> &instances)
{
    for (const auto &d : instances) {
        if (d.state != DungeonSlotState::ACTIVE && d.state != DungeonSlotState::DYING)
            continue;

        for (int room_num : d.room_nums) rooms[room_num] = &d;

        if (d.surface_region_num >= 0 && d.entrance_object_num >= 0)
            objects[d.surface_region_num].push_back({ d.entrance_object_num, &d });
        if (d.entry_region_num >= 0 && d.exit_object_num >= 0)
            objects[d.entry_region_num].push_back({ d.exit_object_num, &d });
    }
}

const DungeonInstance *DungeonReportIndex::room(int region_num) const
{
    auto it = rooms.find(region_num);
    return it == rooms.end() ? nullptr : it->second;
}

const DungeonInstance *DungeonReportIndex::object(int region_num, int object_num) const
{
    auto it = objects.find(region_num);
    if (it == objects.end()) return nullptr;
    for (const auto &entry : it->second)
        if (entry.first == object_num) return entry.second;
    return nullptr;
}

// ---------------------------------------------------------------------------
// Game::ProcessDungeons — main entry point called each turn.
// ---------------------------------------------------------------------------
void Game::ProcessDungeons()
{
    if (!Globals->DUNGEON_LEVEL) return;

    // Cap for AUTO dungeons: all 8×8 cells minus a reserve kept free for pirate
    // hideouts (spawned on demand by EXPLORE TMAP, which uses the full cell pool).
    // Reserving ~10% guarantees a free cell for a hideout even when auto dungeons
    // are at their ceiling. Pirate hideouts are not subject to this cap.
    ARegionArray *da = regions.get_first_region_array_of_type(ARegionArray::LEVEL_DUNGEON);
    int max_active = 1;
    if (da) {
        int total_cells = dungeon_total_cells(da->x, da->y);
        int reserve     = std::max(1, total_cells / dungeon::PIRATE_HIDEOUT_RESERVE_DIV);
        max_active      = std::max(1, total_cells - reserve);
    }

    // --- Spawn (not before turn 6 — players need time to develop) ---
    if (TurnNumber() >= dungeon::MIN_SPAWN_TURN) {
        for (int i = 0; i < dungeon::SPAWN_ATTEMPTS; i++) {
            if ((int)activeDungeons.size() >= max_active) break;
            if (rng::get_random(100) < dungeon::SPAWN_CHANCE)
                try_spawn_dungeon();
        }
    }

    // --- Boss death detection + max lifetime: ACTIVE → DYING ---
    for (auto &d : activeDungeons) {
        if (d.state != DungeonSlotState::ACTIVE) continue;

        ARegion *surface = d.surface_region_num >= 0 ? regions.GetRegion(d.surface_region_num) : nullptr;
        Object *entrance = find_dungeon_portal(surface, d.entrance_object_num);
        const bool legacy_spawn_turn = d.spawn_turn == -1;
        if (legacy_spawn_turn) d.spawn_turn = TurnNumber();
        if (entrance && (legacy_spawn_turn || entrance->describe.empty()))
            apply_entrance_visuals(*entrance, d);

        // A dungeon can expire with its boss still alive.
        const auto &type = DungeonTypeDefs[static_cast<int>(d.type)];
        const bool expired = TurnNumber() - d.spawn_turn >= type.max_lifetime_turns;
        if (!expired) {
            bool boss_alive = false;
            for (int room_num : d.room_nums) {
                ARegion *room = regions.GetRegion(room_num);
                if (!room) continue;
                boss_alive = std::any_of(room->objects.begin(), room->objects.end(), [&](const Object *object) {
                    return std::any_of(object->units.begin(), object->units.end(), [&](Unit *unit) {
                        return unit->items.GetNum(type.boss_kill_item) > 0;
                    });
                });
                if (boss_alive) break;
            }
            if (boss_alive) continue;
        }

        d.state = DungeonSlotState::DYING;
        d.phase_turn = TurnNumber();
        const std::string name = dungeon::phrase_name(dungeon::bare_name(d));
        if (entrance) {
            std::vector<Unit *> occupants(entrance->units.begin(), entrance->units.end());
            for (auto *unit : occupants) {
                if (unit->faction->num == monfaction) continue;
                unit->MoveUnit(surface->GetDummy());
                unit->event("Is expelled from the entrance to " + name + " as it seals.", "dungeon");
            }
            auto where = std::find(surface->objects.begin(), surface->objects.end(), entrance);
            delete entrance;
            surface->objects.erase(where);
        }
        d.entrance_object_num = -1;

        publish_dungeon_fact(*events, d, expired ? DungeonEventType::DECAYING : DungeonEventType::BOSS_KILLED,
                              surface);
        if (surface) {
            std::string message = expired
                ? "The entrance to " + name + " in " + surface->name + " has sealed with age."
                : "The guardian of " + name + " has fallen. The entrance from " + surface->name + " is sealed.";
            notify_entrance_observers(*surface, factions, message);
        }
        logger::write("Dungeon #" + std::to_string(d.id) + (expired ? " lifetime expired" : " boss defeated")
                      + " - DYING.");
    }

    // --- DYING → COLLAPSING ---
    // Transition when EITHER the dying timer has expired OR no player units
    // remain inside (and at least one full turn has passed in DYING). The
    // surface entrance is already gone (removed at ACTIVE → DYING), so no
    // one new can enter; once the last player has exited via the inner Exit
    // object, there is no reason to keep a ghost dungeon with only
    // monfaction monsters ticking down the timer.
    //
    // The "at least one turn in DYING" guard ensures that when a boss is
    // killed in an empty dungeon (ACTIVE → DYING on this same call), we do
    // not skip the DYING phase entirely — players still receive the
    // BOSS_KILLED event before the dungeon vanishes next turn.
    for (auto &d : activeDungeons) {
        if (d.state != DungeonSlotState::DYING) continue;
        int dying_turns = DungeonTypeDefs[(int)d.type].dying_turns;
        bool timer_expired = (TurnNumber() - d.phase_turn >= dying_turns);
        bool dying_for_at_least_one_turn = (d.phase_turn < TurnNumber());

        bool has_players = false;
        if (!timer_expired && dying_for_at_least_one_turn) {
            for (int rnum : d.room_nums) {
                ARegion *r = regions.GetRegion(rnum);
                if (!r) continue;
                for (auto *obj : r->objects) {
                    for (auto *u : obj->units) {
                        if (u->faction->num != monfaction) { has_players = true; break; }
                    }
                    if (has_players) break;
                }
                if (has_players) break;
            }
        }

        // Warn player factions as soon as the surface entrance closes.
        if (!timer_expired) {
            int turns_left = dying_turns - (TurnNumber() - d.phase_turn);
            const std::string name = dungeon::phrase_name(dungeon::bare_name(d));
            std::string msg = dying_for_at_least_one_turn
                ? "The Exit from " + name + " is still open."
                : "The entrance to " + name + " has sealed. The Exit is still open.";
            msg += " Your units have " + std::to_string(turns_left)
                + (turns_left == 1 ? " turn" : " turns") + " to leave.";
            std::unordered_set<int> notified;
            for (int rnum : d.room_nums) {
                ARegion *r = regions.GetRegion(rnum);
                if (!r) continue;
                for (auto *obj : r->objects) {
                    for (auto *u : obj->units) {
                        Faction *fac = u->faction;
                        if (!fac->is_npc && notified.insert(fac->num).second)
                            fac->event(msg, "dungeon");
                    }
                }
            }
        }

        if (timer_expired || (dying_for_at_least_one_turn && !has_players)) {
            d.state = DungeonSlotState::COLLAPSING;
            ARegion *sr = regions.GetRegion(d.surface_region_num);
            publish_dungeon_fact(*events, d, DungeonEventType::COLLAPSING, sr);

            // Erase any LOCAL_LAIR_CLEAR quests that targeted this dungeon's boss.
            // building == -(dungeon_type+1) identifies dungeon quests.
            std::vector<std::shared_ptr<Quest>> to_purge;
            for (const auto& q : quests) {
                if (q->subtype == Quest::LOCAL_LAIR_CLEAR &&
                    q->building == -(static_cast<int>(d.type) + 1) &&
                    q->regionnum == d.surface_region_num)
                    to_purge.push_back(q);
            }
            for (auto& q : to_purge) quests.erase_with_cleanup(q, &factions);
        }
    }

    // --- COLLAPSING: evacuate players, kill monsters, reset cell, free slot ---
    for (int i = (int)activeDungeons.size()-1; i >= 0; i--) {
        DungeonInstance &d = activeDungeons[i];
        if (d.state != DungeonSlotState::COLLAPSING) continue;

        ARegion *surface_r = regions.GetRegion(d.surface_region_num);

        for (int rnum : d.room_nums) {
            ARegion *r = regions.GetRegion(rnum);
            if (!r) continue;

            // Evacuate player units to surface.
            if (surface_r) {
                for (auto *obj : r->objects) {
                    std::vector<Unit*> snap(obj->units.begin(), obj->units.end());
                    for (auto *u : snap) {
                        if (u->faction->num == monfaction) continue;
                        u->MoveUnit(surface_r->GetDummy());
                        u->event("Is expelled as the last passages of "
                                 + dungeon::phrase_name(dungeon::bare_name(d)) + " collapse.", "dungeon");
                    }
                }
            }

            // Remove all objects and their monster units.
            for (auto *obj : r->objects) {
                std::vector<Unit*> snap(obj->units.begin(), obj->units.end());
                for (auto *u : snap) {
                    // Null the ppUnits slot before deleting (standard unit teardown).
                    if (u->num >= 0 && u->num < (int)maxppunits) ppUnits[u->num] = nullptr;
                    delete u;
                }
                obj->units.clear();
                delete obj;
            }
            r->objects.clear();

            // A gate constructed inside this room (CGAT) must not outlive the
            // dungeon: otherwise it stays dialable forever, including into a
            // future dungeon instance that recycles this same grid cell.
            if (r->gate) regions.RemoveGate(r);

            // Recreate the O_DUMMY object. Clearing objects above destroyed it,
            // and every region must own a dummy so GetDummy() never returns null
            // (units/monsters move into a region via MoveUnit(GetDummy())). Without
            // this, a dungeon later recycling this cell would orphan everyone who
            // enters its dummy-less rooms.
            r->objects.push_back(new Object(r));

            // Reset terrain and name.
            r->type = R_BARREN;
            r->set_name("The Barrens");
            // Neighbor pointers stay nulled — they will be restored the next time
            // a dungeon spawns in this cell via coord_neighbors (bypasses neighbors[]).
        }

        logger::write("Dungeon #" + std::to_string(d.id) + " collapsed.");
        activeDungeons.erase(activeDungeons.begin() + i);
    }
}

// ---------------------------------------------------------------------------
// Serialization
// ---------------------------------------------------------------------------

/** @brief Writes live dungeon records followed by the world's naming history. */
void Game::write_dungeons(std::ostream &f)
{
    f << "DUNGEONS\n" << activeDungeons.size() << "\n";
    for (const auto &d : activeDungeons) {
        f << "BEGIN_DUNGEON\n";
        f << "id "               << d.id                    << "\n";
        if (!d.name.empty()) f << "name " << d.name << "\n";
        f << "type "             << (int)d.type             << "\n";
        f << "state "            << (int)d.state            << "\n";
        f << "phase_turn "       << d.phase_turn            << "\n";
        f << "spawn_turn "       << d.spawn_turn            << "\n";
        f << "cell "             << d.cell_x << " " << d.cell_y << "\n";
        f << "surface_region "   << d.surface_region_num    << "\n";
        f << "entrance_object "  << d.entrance_object_num   << "\n";
        f << "entry_region "     << d.entry_region_num      << "\n";
        f << "exit_object "      << d.exit_object_num       << "\n";
        f << "boss_region "      << d.boss_region_num       << "\n";
        f << "rooms "            << d.room_nums.size();
        for (int rnum : d.room_nums) f << " " << rnum;
        f << "\n";
        f << "END_DUNGEON\n";
    }
    f << "END_DUNGEONS\n";
    f << "DUNGEON_NAMING " << nextDungeonId << " " << usedDungeonNames.size() << "\n";
    for (const auto &name : usedDungeonNames) f << std::quoted(name) << "\n";
}

/**
 * @brief Loads the live records and the persistent name and ID history.
 * @param f Stream at the end of the quests section.
 * @param require_naming True for saves stamped with the naming format version.
 * @return False if a present section is malformed or a required section is missing.
 */
bool Game::read_dungeons(std::istream &f, bool require_naming)
{
    activeDungeons.clear();
    usedDungeonNames.clear();
    nextDungeonId = 1;

    std::string kw;
    if (!(f >> kw)) return !require_naming && f.eof() && !f.bad();
    if (kw != "DUNGEONS") return false;

    int count;
    if (!(f >> count) || count < 0) return false;

    for (int i = 0; i < count; i++) {
        if (!(f >> kw) || kw != "BEGIN_DUNGEON") return false;

        DungeonInstance d;
        std::string tag;
        while (f >> tag && tag != "END_DUNGEON") {
            if      (tag == "id")             f >> d.id;
            else if (tag == "name") {
                std::string line;
                std::getline(f, line);
                const auto begin = line.find_first_not_of(" \t\r");
                if (begin != std::string::npos)
                    d.name = line.substr(begin, line.find_last_not_of(" \t\r") - begin + 1);
            }
            else if (tag == "type") {
                int type;
                if (!(f >> type) || type < 0 || static_cast<std::size_t>(type) >= DungeonTypeDefs.size())
                    return false;
                d.type = static_cast<DungeonType>(type);
            }
            else if (tag == "state") {
                int state;
                if (!(f >> state) || state < 0 || state > static_cast<int>(DungeonSlotState::COLLAPSING))
                    return false;
                d.state = static_cast<DungeonSlotState>(state);
            }
            else if (tag == "phase_turn")     f >> d.phase_turn;
            else if (tag == "spawn_turn")     f >> d.spawn_turn;
            else if (tag == "cell")           f >> d.cell_x >> d.cell_y;
            else if (tag == "surface_region") f >> d.surface_region_num;
            else if (tag == "entrance_object")f >> d.entrance_object_num;
            else if (tag == "entry_region")   f >> d.entry_region_num;
            else if (tag == "exit_object")    f >> d.exit_object_num;
            else if (tag == "boss_region")    f >> d.boss_region_num;
            else if (tag == "rooms") {
                int size;
                if (!(f >> size) || size < 0) return false;
                for (int j = 0; j < size; ++j) {
                    int room;
                    if (!(f >> room)) return false;
                    d.room_nums.push_back(room);
                }
            }
            else return false;
        }

        if (!f || tag != "END_DUNGEON" || d.id < 1 || d.id == std::numeric_limits<int>::max()) return false;
        if (!d.name.empty() && !usedDungeonNames.insert(d.name).second) return false;
        if (d.id >= nextDungeonId) nextDungeonId = d.id + 1;
        activeDungeons.push_back(std::move(d));
    }

    if (!(f >> kw) || kw != "END_DUNGEONS") return false;
    if (!(f >> kw)) return !require_naming && f.eof() && !f.bad();
    int saved_next_id;
    int name_count;
    if (kw != "DUNGEON_NAMING" || !(f >> saved_next_id >> name_count) || saved_next_id < 1 || name_count < 0)
        return false;

    std::set<std::string> history;
    for (int i = 0; i < name_count; ++i) {
        std::string name;
        f >> std::ws;
        if (f.peek() != '"' || !(f >> std::quoted(name)) || name.empty() || !history.insert(std::move(name)).second)
            return false;
    }
    usedDungeonNames.merge(history);
    nextDungeonId = std::max(nextDungeonId, saved_next_id);
    return true;
}

// ---------------------------------------------------------------------------
// Game::find_pirate_hideout_spot
// BFS from origin; returns a coastal surface region at distance 2–4 that has
// no town and no existing dungeon entrance within 4 hexes. Returns nullptr if
// no suitable spot is found.
// ---------------------------------------------------------------------------
ARegion* Game::find_pirate_hideout_spot(ARegion* origin)
{
    ARegionArray *surface =
        regions.get_first_region_array_of_type(ARegionArray::LEVEL_SURFACE);
    if (!surface) return nullptr;

    // BFS up to distance 4.
    std::unordered_map<int, int> dist;
    std::queue<ARegion*> q;
    dist[origin->num] = 0;
    q.push(origin);
    while (!q.empty()) {
        ARegion *cur = q.front(); q.pop();
        int d = dist[cur->num];
        if (d >= 4) continue;
        for (int dir = 0; dir < NDIRS; dir++) {
            ARegion *nb = cur->neighbors[dir];
            if (!nb) continue;
            if (nb->level && nb->level->levelType != ARegionArray::LEVEL_SURFACE) continue;
            if (!dist.count(nb->num)) {
                dist[nb->num] = d + 1;
                q.push(nb);
            }
        }
    }

    // Collect candidates: coastal, no town, distance 2–4 from the explorer.
    // NOTE: pirate hideouts intentionally ignore the distance-to-other-entrances
    // rule that regular dungeons use — a hidden cove may sit right next to another
    // dungeon. This guarantees a usable spot exists even on a saturated map, so a
    // successfully deciphered treasure map almost always yields a hideout.
    // The one exception is the hex itself: while any dungeon — including a DYING
    // one whose entrance is already gone — still has an Exit leading into that
    // region, a cove must not open there (see Game::region_has_dungeon_exit).
    std::vector<ARegion*> candidates;
    for (auto &[rnum, d] : dist) {
        if (d < 2) continue;
        ARegion *r = regions.GetRegion(rnum);
        if (!r) continue;
        if (r->type == R_OCEAN || r->type == R_LAKE) continue;
        if (!r->IsCoastal()) continue;
        if (r->town) continue;
        if (region_has_dungeon_exit(r)) continue;
        candidates.push_back(r);
    }

    if (candidates.empty()) return nullptr;
    return candidates[rng::get_random((int)candidates.size())];
}

// ---------------------------------------------------------------------------
// Pirate hideout population (DUNGEON_PIRATE_HIDEOUT)
// Every named NPC (bosun, captain, king) is a separate unit with its own name,
// matching the MakePirateFleet pattern. Crew units remain anonymous ("Pirates").
// ---------------------------------------------------------------------------

/**
 * @brief Creates one monster-faction pirate unit in a hideout room.
 *
 * @param g Game that owns the new unit
 * @param mfac Monster faction
 * @param r Room the unit is placed in (its dummy object)
 * @param unit_name Display name ("Pirates" for crew, a personal name for officers)
 * @param item Monster item (I_PIRATES, I_PIRATE_BOSUN, ...)
 * @param count How many of item the unit holds
 * @param behind Whether the unit fights from the back line (FLAG_BEHIND)
 * @return The new unit: fully mature (free = 0), not guarding
 */
static Unit *make_pirate_mob(Game *g, Faction *mfac, ARegion *r,
                              const char *unit_name, int item, int count,
                              bool behind)
{
    Unit *u = g->GetNewUnit(mfac, 0);
    u->MakeWMon(unit_name, item, count);
    if (behind) u->SetFlag(FLAG_BEHIND, 1);
    u->guard = GUARD_NONE;
    u->free  = 0;
    u->MoveUnit(r->GetDummy());
    u->UpdateMonsterDescription();
    return u;
}

/**
 * @brief Rolls how many of a mob entry spawn.
 *
 * @param m Mob entry with an inclusive min..max range
 * @return A count in m.min..m.max; no RNG is consumed when min == max, so fixed
 *         counts (exactly one king) keep the random sequence unchanged
 */
static int roll_mob_count(const DungeonMobDef &m)
{
    return m.max > m.min ? m.min + rng::get_random(m.max - m.min + 1) : m.min;
}

/**
 * @brief Builds a room's anonymous "Pirates" front-line unit.
 *
 * The first entry makes the unit; any further entries are stacked onto it. The
 * count is rolled before the unit is created.
 *
 * @param g Game that owns the new unit
 * @param mfac Monster faction
 * @param r Room the crew is placed in
 * @param mobs Crew entries; empty spawns nothing
 */
static void spawn_pirate_crew(Game *g, Faction *mfac, ARegion *r,
                               std::span<const DungeonMobDef> mobs)
{
    if (mobs.empty()) return;
    const int count = roll_mob_count(mobs.front());
    Unit *u = make_pirate_mob(g, mfac, r, "Pirates", mobs.front().item, count, false);
    for (const auto &m : mobs.subspan(1))
        u->items.SetNum(m.item, roll_mob_count(m));
}

/**
 * @brief Spawns named officers behind a room's crew, one unit per head.
 *
 * @param g Game that owns the new units
 * @param mfac Monster faction
 * @param r Room the officers are placed in
 * @param mobs Officer entries, each rolled with roll_mob_count()
 * @param king_name Name for I_PIRATE_KING (pre-generated for the dungeon); every
 *        other officer gets a fresh getPirateName()
 */
static void spawn_pirate_officers(Game *g, Faction *mfac, ARegion *r,
                                   std::span<const DungeonMobDef> mobs,
                                   const std::string &king_name)
{
    for (const auto &m : mobs) {
        const int count = roll_mob_count(m);
        for (int i = 0; i < count; i++) {
            const std::string name = (m.item == I_PIRATE_KING) ? king_name : getPirateName();
            make_pirate_mob(g, mfac, r, name.c_str(), m.item, 1, true);
        }
    }
}

/**
 * @brief Fills every room of a new pirate hideout from its DungeonTypeDefs row.
 *
 * Boss room: boss_mobs as the crew, boss_escort as named officers behind it.
 * Entry room: entry_mobs as the crew, no officers. Corridor rooms: the first
 * wander_mobs entry as the crew, the rest as named officers. Every entry always
 * spawns (unlike Game::populate_dungeon's half-count entry guard).
 *
 * @param g Game that owns the new units
 * @param d The hideout instance (rooms, entry and boss room numbers, type)
 * @param king_name Name for the Admiral in the boss room
 * @see spawn_pirate_hideout()
 */
static void populate_pirate_hideout_impl(Game *g, const DungeonInstance &d,
                                          const std::string &king_name)
{
    const auto &td = DungeonTypeDefs[(int)d.type];
    Faction *mfac = GetFaction(g->factions, g->monfaction);

    for (int rnum : d.room_nums) {
        ARegion *r = g->regions.GetRegion(rnum);
        if (!r) continue;

        if (rnum == d.boss_region_num) {
            // Front: heavy crew. Behind: named officers (king, bosuns, captains).
            spawn_pirate_crew(g, mfac, r, td.boss_mobs);
            spawn_pirate_officers(g, mfac, r, td.boss_escort, king_name);

        } else if (rnum == d.entry_region_num) {
            // Entry room: light guard, no named officers.
            spawn_pirate_crew(g, mfac, r, td.entry_mobs);

        } else if (!td.wander_mobs.empty()) {
            // Corridor room: crew (first entry) + named officers (remaining entries).
            const std::span<const DungeonMobDef> wander(td.wander_mobs);
            spawn_pirate_crew(g, mfac, r, wander.first(1));
            spawn_pirate_officers(g, mfac, r, wander.subspan(1), king_name);
        }
    }
}

// ---------------------------------------------------------------------------
// Game::spawn_pirate_hideout
// Called from RunExploreOrders() when a unit successfully uses EXPLORE TMAP.
// Finds a coastal spot, generates a DUNGEON_PIRATE_HIDEOUT cell, populates it
// with custom pirate composition (each named NPC is a separate unit), and
// notifies only the discovering unit.
// Returns true on success, false if no suitable spot was found (fallback).
// ---------------------------------------------------------------------------
bool Game::spawn_pirate_hideout(ARegion *origin, Unit *u)
{
    ARegionArray *da =
        regions.get_first_region_array_of_type(ARegionArray::LEVEL_DUNGEON);
    if (!da) return false;

    ARegion *surface_r = find_pirate_hideout_spot(origin);
    if (!surface_r) return false;
    const int entrance_num = free_dungeon_portal_number(*surface_r);
    if (entrance_num < 0) return false;

    // Find a free dungeon cell.
    int grid_x = da->x / dungeon::CELL_SIZE;
    int grid_y = da->y / dungeon::CELL_SIZE;
    std::unordered_set<int> occupied;
    for (const auto &d : activeDungeons)
        occupied.insert(d.cell_x * 1000 + d.cell_y);

    std::vector<std::pair<int,int>> free_cells;
    for (int cx = 0; cx < grid_x; cx++)
        for (int cy = 0; cy < grid_y; cy++)
            if (!occupied.count(cx * 1000 + cy))
                free_cells.push_back({cx, cy});

    if (free_cells.empty()) return false;

    auto [cx, cy] = free_cells[rng::get_random((int)free_cells.size())];

    DungeonInstance d;
    d.id        = nextDungeonId++;
    d.type      = DungeonType::DUNGEON_PIRATE_HIDEOUT;
    d.state     = DungeonSlotState::ACTIVE;
    d.phase_turn = 0;
    d.spawn_turn = TurnNumber();
    d.cell_x    = cx;
    d.cell_y    = cy;
    d.surface_region_num = surface_r->num;
    d.name = getDungeonName(d.type, d.id, usedDungeonNames);

    generate_dungeon_cell(d);
    if (d.room_nums.empty()) return false;

    place_dungeon_portals(d, *surface_r, entrance_num, regions.GetRegion(d.entry_region_num));
    // Generate boss name and populate.
    std::string king_name = "Dread Admiral " + getPirateName();
    populate_pirate_hideout_impl(this, d, king_name);

    activeDungeons.push_back(d);
    usedDungeonNames.insert(d.name);

    // Notify only the discovering unit (not gazette — competitive advantage).
    u->event("Deciphering the salt-stained charts, " + u->name +
        " locates " + dungeon::phrase_name(d.name) + ", a hidden pirate stronghold at " + surface_r->short_print() +
        ". The entrance is concealed in the cliff face, and " + king_name +
        " commands within. The pirates will receive word and evacuate soon.",
        "explore");

    logger::write("Pirate Hideout #" + std::to_string(d.id) +
        " spawned at region " + std::to_string(surface_r->num) +
        " (" + surface_r->name + "), boss: " + king_name +
        ", " + std::to_string((int)d.room_nums.size()) + " rooms.");
    return true;
}

