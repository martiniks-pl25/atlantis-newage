#pragma once

#include <vector>
#include <utility>
#include <unordered_map>
#include <iosfwd>
#include <string>
#include <string_view>

class ARegion;
class Object;

// Dynamic Dungeon System — types, constants, dungeon type table.
// See docs/DUNGEON_SYSTEM_DESIGN.md for full design.

// ---------------------------------------------------------------------------
// Dungeon type definition — one entry per dungeon theme.
// ---------------------------------------------------------------------------
struct DungeonMobDef {
    int item;       // monster item ID (I_SKELETON, I_IMP, ...)
    int min, max;   // spawn count range (inclusive)
};

// Layout algorithm: BFS_NETWORK produces open star-shaped rooms; DFS_CORRIDOR produces
// narrow corridors with optional branch_chance% dead ends.
enum class DungeonGenStyle { BFS_NETWORK, DFS_CORRIDOR };

struct DungeonTypeDef {
    const char *name;           // theme name, e.g. "Skeleton Ruins"
    const char *flavor;         // entrance description for this theme

    int rooms_min, rooms_max;   // R_DUNGEON room count range (8×8 cell has 32 hexes)

    // Wandering monster composition per non-entry/non-boss room. All entries are
    // always spawned, stacked onto one unit (see Game::populate_dungeon). In the
    // entry room only the first (primary) entry applies, at half count.
    std::vector<DungeonMobDef> wander_mobs;
    const char *wander_unit_name;   // unit display name, e.g. "Undead"

    // Boss unit composition — all entries always spawned.
    std::vector<DungeonMobDef> boss_mobs;
    const char *boss_unit_name;     // e.g. "Ancient Lich"

    // Boss-alive detection: dungeon closes when no unit in any room has this item.
    int boss_kill_item;             // I_LICH / I_DEVIL / I_DRAGON

    // Generation style and branching probability (0–100 %).
    DungeonGenStyle gen_style;
    int branch_chance;  // % chance to add each additional neighbor as a branch/dead-end

    // Spawn weight at turn 1 and turn 40+. Interpolated linearly between these points.
    // At each turn the weight for this type is: early + (late - early) * min(turn,40)/40
    int weight_early;
    int weight_late;

    // Turns from boss death to collapse (escape window).
    // Short for BFS/small; longer for DFS/large dungeons.
    int dying_turns;

    // Maximum lifetime from spawn (turns). Dungeon starts DYING even if boss is alive.
    int max_lifetime_turns;

    // Entry room guard composition, used only by populate_pirate_hideout_impl()
    // in dungeon.cpp. Empty (the default, i.e. every type except the pirate
    // hideout) — the generic Game::populate_dungeon() never reads this field;
    // it always guards its entry room with wander_mobs[0] at half count.
    std::vector<DungeonMobDef> entry_mobs;

    // Named officers placed FLAG_BEHIND the boss room's crew, one unit per head.
    // Empty (the default) means no named escort. Only the pirate hideout uses
    // this — its boss room has named officers instead of the generic single
    // boss unit (see populate_pirate_hideout_impl in dungeon.cpp).
    std::vector<DungeonMobDef> boss_escort;
};

// Type table — defined in dungeon.cpp, indexed by DungeonType enum.
extern const std::vector<DungeonTypeDef> DungeonTypeDefs;

// True if `item` is the boss_kill_item of a non-pirate dungeon type
// (I_ETTIN / I_LICH / I_DEVIL / I_DRAGON). Pirate hideouts (I_PIRATE_KING)
// are excluded — they have their own richer loot logic in Army::Lose().
// Used to grant the guaranteed resource-map spoil when a dungeon boss dies.
extern bool is_dungeon_boss_kill_race(int item);

// Number of whole CELL_SIZE x CELL_SIZE cells in a dungeon-level grid of the given
// dimensions. Pure — no engine state — shared by ProcessDungeons()'s AUTO-dungeon cap
// and the pirate map-chance hideout-supply throttle. See docs/PIRATE_MAP_CHANCE_RAMP_PLAN.md.
extern int dungeon_total_cells(int levelX, int levelY);

// ---------------------------------------------------------------------------
// Dungeon lifecycle
// ---------------------------------------------------------------------------
enum class DungeonType {
    DUNGEON_KOBOLD_WARRENS  = 0,
    DUNGEON_SKELETON_RUINS  = 1,
    DUNGEON_DEMON_PIT       = 2,
    DUNGEON_DRAGON_LAIR     = 3,
    DUNGEON_PIRATE_HIDEOUT  = 4,
};

enum class DungeonSlotState { FREE, ACTIVE, DYING, COLLAPSING };

struct DungeonInstance {
    int              id          = -1;
    DungeonType      type        = DungeonType::DUNGEON_SKELETON_RUINS;
    DungeonSlotState state       = DungeonSlotState::FREE;
    int              phase_turn  = 0;       // turn when transitioned to DYING
    std::string      name;                  // unique name without its article

    int cell_x = 0, cell_y = 0;            // grid cell in dungeon level (0..width/CELL_SIZE-1, 0..height/CELL_SIZE-1)

    int surface_region_num  = -1;           // LEVEL_SURFACE entrance region
    int entrance_object_num = -1;           // O_DUNGEON_ENTRANCE on surface (-1 after DYING)
    int entry_region_num    = -1;           // entry room region num (dungeon level)
    int exit_object_num     = -1;           // O_DUNGEON_ENTRANCE in entry room (inner→surface)
    int boss_region_num     = -1;           // initial boss spawn location (boss may roam)
    int spawn_turn          = -1;           // TurnNumber() when spawned (-1 = legacy/unknown)

    std::vector<int> room_nums;             // all R_DUNGEON region nums in this dungeon
};

// ---------------------------------------------------------------------------
// JSON report lookup — region_num (and object_num) -> live dungeon instance.
//
// Built once per report from Game::activeDungeons, so the per-region emitters
// (ARegion::build_json_report, Object::build_json_report) resolve a room or an
// entrance/exit object in O(1). The GM report walks every region, so a linear
// rescan of the dungeon list per region would be quadratic.
//
// Only ACTIVE and DYING instances are indexed: a FREE or COLLAPSING cell is a
// recycled slot, and whatever new dungeon appears on those coordinates must
// never be confused with the one that used to hold them.
// ---------------------------------------------------------------------------
class DungeonReportIndex {
public:
    explicit DungeonReportIndex(const std::vector<DungeonInstance> &instances);

    // Instance whose room this region is, or nullptr. Feeds regions[].dungeon.
    const DungeonInstance *room(int region_num) const;

    // Instance whose surface entrance (entrance_object_num) or inner exit
    // (exit_object_num) is this object of this region, or nullptr. Object
    // numbers restart at 0 per region, so the region must match too.
    const DungeonInstance *object(int region_num, int object_num) const;

private:
    std::unordered_map<int, const DungeonInstance *> rooms;
    // region_num -> [(object_num, instance)], entrance and exit objects alike.
    std::unordered_map<int, std::vector<std::pair<int, const DungeonInstance *>>> objects;
};

// ---------------------------------------------------------------------------
// Tuning constants — all dungeon knobs in one place.
// ---------------------------------------------------------------------------
namespace dungeon {
    std::string phrase_name(std::string_view name);
    std::string_view bare_name(const DungeonInstance &d);
    std::string display_name(const DungeonInstance &d);

    // Grid: 8×8 coordinate cell = 32 real hexes per cell
    constexpr int CELL_SIZE = 8;

    // Spawn control
    // AUTO-dungeon cap = total_cells - (total_cells / PIRATE_HIDEOUT_RESERVE_DIV),
    // i.e. ~10% of cells are reserved for on-demand pirate hideouts — see ProcessDungeons()
    constexpr int MIN_DISTANCE       = 5;   // min hex-distance between surface entrances
    constexpr int SPAWN_ATTEMPTS     = 6;   // spawn attempts per turn
    constexpr int SPAWN_CHANCE       = 75;  // % chance per attempt (≈4.5 nominal spawns/turn before placement misses)
    constexpr int PLACEMENT_ATTEMPTS = 100; // random surface region tries per spawn
    constexpr int PIRATE_HIDEOUT_RESERVE_DIV = 10; // reserve total_cells/10 (~10%) for hideouts

    // Monster aggression multiplier inside dungeons
    constexpr int AGGRESSION_MULT    = 2;

    // First turn on which dungeons may spawn (players need time to develop)
    constexpr int MIN_SPAWN_TURN     = 6;
}
