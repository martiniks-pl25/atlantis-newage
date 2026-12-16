#pragma once

#include <algorithm>
#include <array>
#include <string_view>

/**
 * @file ruleset_config.h
 * @brief Typed ruleset parameters, grouped by subsystem.
 *
 * The engine declares the structs and their defaults; the defaults describe how the
 * engine behaves with no ruleset opinion. A ruleset provides ruleset_config() and
 * overrides only what differs, by field name with C++20 designated initializers:
 *
 * @code
 *   const RulesetConfig& ruleset_config() {
 *       static const RulesetConfig config {
 *           .pirates = { .treasure_map = { .decipher_chance = 30 } },
 *       };
 *       return config;
 *   }
 * @endcode
 *
 * New tunables go here rather than into GameDefs (positional initializer), the C
 * globals in rules.cpp or Game::rulesetSpecificData (untyped string keys). Player
 * text that states a number reads it from here too, so text and mechanics cannot
 * drift apart.
 *
 * @see neworigins/ruleset_config.cpp, docs/ARCHITECTURE.md ("Ruleset config")
 */

/**
 * @brief EXPLORE TMAP: deciphering a treasure map to find a pirate hideout.
 */
struct TreasureMapRules {
    int decipher_chance    = 25;  ///< % per month of study to decipher the map
    int compass_multiplier = 2;   ///< decipher_chance is multiplied by this with a compass
    int burn_on_fail       = 50;  ///< % a failed attempt destroys the map

    /**
     * @brief Chance, in percent, that one month of EXPLORE TMAP deciphers the map.
     * @param has_compass whether the exploring unit carries a compass
     * @return decipher_chance, times compass_multiplier with a compass, capped at 100
     */
    [[nodiscard]] constexpr int chance(const bool has_compass) const noexcept {
        const int c = has_compass ? decipher_chance * compass_multiplier : decipher_chance;
        return std::clamp(c, 0, 100);
    }
};

/**
 * @brief Pirate land-crew press gangs (Game::PirateRecruitLandCrew, npc.cpp).
 *
 * A docked fleet works the hex it sits in; a fleet standing offshore works the
 * richest land neighbour at a reduced rate.
 */
struct RecruitRules {
    /// The per-turn intake ceiling is Object::GetFleetSize() + rng(intake_up) -
    /// rng(intake_down): at 4 and 2 a cog that needs six hands signs on five to nine.
    int intake_up    = 1;
    int intake_down  = 1;  ///< see intake_up
    int pop_cost     = 1;  ///< people the region loses per hand kept; 1 = what a player's recruiter costs
    int offshore_pct = 50; ///< % of the land intake an offshore fleet gets; 0 disables offshore recruitment
};

/**
 * @brief Pirates merging abandoned ships into their own fleet (Game::PirateSeizeEmptyShips, npc.cpp).
 */
struct SeizeRules {
    int min_crew      = 20;    ///< crew a fleet needs before it boards anything
    int fill_pct      = 50;    ///< "crowded" threshold, % of the hull's crew capacity
    int max_per_turn  = 1;     ///< ships merged into one pirate fleet per turn
    bool allow_slower = false; ///< also take ships slower than the fleet (e.g. a raft)
    bool offshore     = true;  ///< let a fleet in the water seize from land neighbours
};

/**
 * @brief Pirate fleet maturation: bosun, captain, and captainless-fleet rendezvous
 * (Game::PromotePirateFleets, npc.cpp; cooldown consumed in battle.cpp on a captain's death).
 */
struct PromotionRules {
    /// Thresholds are absolute crew counts, officers included, so promoting a pirate
    /// into an officer never drops a fleet back under its own bar.
    int bosun_crew   = 75;
    /// Per-fleet, per-turn % roll for a bosun; paces how fast eligible fleets are
    /// served, not how many eventually carry one.
    int bosun_chance = 30;
    int captain_crew = 120;  ///< effective crew at which a fleet with a bosun earns a captain
    /// Captain ceiling = max(1, water_hexes * this / 1000). Born captains spend the
    /// same ceiling as earned ones: MakePirateFleet refuses the born elite when full.
    int elite_captain_per_mille = 10;
    /// Share of the ceiling reserved for the surface; the deep holds the rest.
    int elite_captain_surface_share_pct = 67;
    bool merge   = true; ///< let two eligible captainless fleets merge
    int cooldown = 6;    ///< turns a fleet waits after its captain died (set in Army::Lose)

    /**
     * @brief Living-captain ceiling for a world with the given amount of water.
     *
     * One formula for both places that spend the ceiling: the promotion pass
     * (PromotePirateFleets) and the born-elite spawn gate (MakePirateFleet), so a
     * spawned captain can never overspend the budget an earned one draws from.
     *
     * @param water_hexes regions whose terrain similar_type is R_OCEAN or R_LAKE,
     *                    counted across every level
     * @return max(1, water_hexes * elite_captain_per_mille / 1000)
     */
    [[nodiscard]] constexpr int captain_ceiling(const int water_hexes) const noexcept
    {
        return std::max(1, water_hexes * elite_captain_per_mille / 1000);
    }

    /**
     * @brief Share of the captain ceiling the levels below the surface may hold.
     *
     * Takes the water count so both ceilings come from one world scan.
     *
     * @param water_hexes regions whose terrain similar_type is R_OCEAN or R_LAKE
     * @return captain_ceiling(water_hexes) * (100 - elite_captain_surface_share_pct) / 100
     */
    [[nodiscard]] constexpr int deep_ceiling(const int water_hexes) const noexcept
    {
        return captain_ceiling(water_hexes) * (100 - elite_captain_surface_share_pct) / 100;
    }
};

/**
 * @brief Pirate special-loot ramp: how often a sunk vessel drops a crew map or
 * treasure map, and the hideout-supply throttle on the treasure-map share
 * (Game::UpdateMapChanceRamp, battle.cpp).
 */
struct MapDropRules {
    /// The mature crew's per-vessel map chance and the treasure-map share both ramp
    /// as "turn N = N%", capped at this percent; 0 leaves the ramp dormant.
    int chance_cap = 0;
    int tmap_share_floor = 10;        ///< % the hideout-supply throttle never pushes the TMAP share below
    /// Active hideouts, as % of dungeon-level cells, at which the TMAP share starts
    /// to throttle down; 0 = throttle off.
    int hideout_soft_cap_percent = 0;
};

/**
 * @brief Pirate fleet and island garrison generation (npc.cpp).
 */
struct SpawnRules {
    int elite_spawn_pct = 10; ///< % chance a newly spawned fleet is born elite (captain + bosun)
    int crew_growth_start_turn = 0; ///< Last turn with the base crew size.
    int crew_growth_full_turn = 1;  ///< First turn with the full crew multiplier.
    int crew_growth_max_pct = 100;  ///< Crew size as % of the base roll at full growth.
};

/**
 * @brief CAST CALL_PIRATES bosun's whistle wear (Game::RunCallPirates, spells.cpp).
 */
struct WhistleRules {
    int break_pct = 5; ///< % chance the whistle breaks after a summon it triggered
};

/**
 * @brief Pirate fleet wandering route length (Unit::DefaultOrders, unit.cpp).
 *
 * A weight table where index + 1 is the number of steps; an empty or zero-sum
 * table falls back to a compiled-in distribution rather than an empty route.
 */
struct RouteRules {
    std::array<int, 3> step_weights = { 30, 40, 30 }; ///< weight per step count: one, two, three steps
};

/// Pirate tunables.
struct PirateRules {
    TreasureMapRules treasure_map;
    RecruitRules recruit;
    SeizeRules seize;
    PromotionRules promotion;
    MapDropRules map_drop;
    SpawnRules spawn;
    WhistleRules whistle;
    RouteRules route;
};

/**
 * @brief Range checks for pirate values, run at compile time by each ruleset
 * (`static_assert(valid(config.pirates))`): an out-of-range value fails the build
 * rather than being clamped at its read site.
 */
[[nodiscard]] consteval bool valid(const PirateRules& p) noexcept
{
    return p.treasure_map.decipher_chance >= 0 && p.treasure_map.decipher_chance <= 100
        && p.treasure_map.compass_multiplier >= 1
        && p.treasure_map.burn_on_fail >= 0 && p.treasure_map.burn_on_fail <= 100
        && p.recruit.intake_up >= 1 && p.recruit.intake_down >= 1 && p.recruit.pop_cost >= 1
        && p.recruit.offshore_pct >= 0
        && p.seize.min_crew >= 0 && p.seize.fill_pct >= 0 && p.seize.max_per_turn >= 0
        && p.promotion.bosun_crew >= 1 && p.promotion.bosun_chance >= 0
        && p.promotion.captain_crew >= 1 && p.promotion.elite_captain_per_mille >= 0
        && p.promotion.elite_captain_surface_share_pct >= 0
        && p.promotion.elite_captain_surface_share_pct <= 100
        && p.promotion.cooldown >= 0
        && p.spawn.elite_spawn_pct >= 0 && p.spawn.elite_spawn_pct <= 100
        && p.spawn.crew_growth_start_turn >= 0
        && p.spawn.crew_growth_full_turn > p.spawn.crew_growth_start_turn
        && p.spawn.crew_growth_max_pct >= 100
        && p.whistle.break_pct >= 0 && p.whistle.break_pct <= 100;
}

/**
 * @brief QUEST order: what a bounty token buys (Game::RunQuestOrders, runorders.cpp).
 *
 * Budget is counted in hundredths of a token: a full-value token is 100, a token
 * turned in with DISCOUNT is discount_pct.
 */
struct QuestRewardRules {
    int token_value    = 1000; ///< silver of purchasing power per full-value token
    int token_variance = 500;  ///< random bonus per full-value token, 0..token_variance
    int magic_one_in   = 3;    ///< an order without a category draws from the magic pool 1 time in N
    int discount_pct   = 50;   ///< % value of a token not covered by debt, QUEST ... DISCOUNT
};

/**
 * @brief Quest board limits for one settlement tier (quest_generator.cpp).
 *
 * The ordinary board is split into categories, each with a soft quota, and
 * the combat category also has a hard ceiling because boss hunts pay the
 * largest rewards. A tier carries the domain shape as well: a city is
 * expected to look further than a village.
 *
 * Existing quests are never rewritten when a settlement changes tier; the
 * tier in force is read afresh each time a mayor fills his board.
 *
 * Indexed by `TownInfo::TownType()`: 0 = Village, 1 = Town, 2 = City.
 */
struct QuestTierRules {
    int active_cap   = 6;  ///< active ordinary local quests per mayor
    int new_per_turn = 3;  ///< new ordinary quests a mayor may issue per turn
    int combat_cap   = 3;  ///< hard ceiling: hunt + ordinary lair + dungeon
    int dungeon_cap  = 1;  ///< hard ceiling on the dungeon subset of combat
    int infra_cap    = 1;  ///< soft quota: road / watchtower / inn / structure builds
    int economy_cap  = 1;  ///< soft quota: economy quests
    int missions_cap = 1;  ///< soft quota: mission quests (no subtype implemented yet)
    int domain_min_land    = 20; ///< the domain grows until it holds this many land hexes...
    int domain_max_depth   = 4;  ///< ...or reaches this radius, counted from the city
    int domain_water_limit = 8;  ///< water hexes kept in the domain, closest first
};

/// Posting and selection rules for one city's trade and tool delivery bounties.
struct QuestDeliveryRules {
    std::string_view world; ///< Exact world slug; empty disables posting.
    int ttl = 6;
    int tokens = 1;
    int batch_value = 1000;
    int tool_batch = 20;
    int tool_chance_pct = 0; ///< Zero disables tool offers; otherwise used only when both pools are available.
    int fresh_weight = 3;
    int recent_weight = 1;
};

/**
 * @brief Mayor quest board (quest_generator.cpp).
 *
 * Defaults are the NewOrigins values; a ruleset overrides only what differs
 * (neworigins/ruleset_config.cpp). The category quotas are soft — a slot one
 * category leaves unused is available to another — and the active cap equals
 * their sum: 4 / 6 / 8 across the three tiers.
 *
 * The designed partition is 6 / 8 / 10. Keep the 4 / 6 / 8 board for the
 * first Economy objective (deliveries); Missions has no objective or quota yet.
 */
struct QuestGenerationRules {
    int dungeon_ttl = 12; ///< dungeon TTL ceiling, further cut by the time to closure
    int hunt_ttl    = 6;  ///< turns a wandering-monster hunt stays on the board
    int lair_ttl    = 9;  ///< turns an ordinary-lair quest stays on the board
    int build_ttl   = 6;  ///< turns a road / watchtower / inn quest stays on the board
    int structure_ttl = 6; ///< turns a LOCAL_BUILD_STRUCTURE quest stays on the board
    int start_depth = 2;  ///< domain radius every tier starts from
    int dungeon_draw_pct       = 25; ///< share of combat draws that go to a dungeon when one is available
    int dungeon_min_turns_left = 6;  ///< turns a dungeon needs before closure to be offered
    int max_new_per_category   = 2;  ///< new quests one category may add in a generation pass
    int max_new_dungeons       = 1;  ///< new dungeon bounties a mayor may issue in one pass
    std::array<QuestTierRules, 3> tier = {{
        { .active_cap = 4, .new_per_turn = 2, .combat_cap = 2, .dungeon_cap = 1,
          .infra_cap = 1, .economy_cap = 1, .missions_cap = 0,
          .domain_min_land = 20, .domain_max_depth = 4, .domain_water_limit = 8 },
        { .active_cap = 6, .new_per_turn = 2, .combat_cap = 3, .dungeon_cap = 2,
          .infra_cap = 1, .economy_cap = 2, .missions_cap = 0,
          .domain_min_land = 25, .domain_max_depth = 5, .domain_water_limit = 12 },
        { .active_cap = 8, .new_per_turn = 3, .combat_cap = 4, .dungeon_cap = 3,
          .infra_cap = 2, .economy_cap = 2, .missions_cap = 0,
          .domain_min_land = 36, .domain_max_depth = 6, .domain_water_limit = 16 },
    }};
    int road_tokens  = 1; ///< reward for a road quest
    int tower_tokens = 1; ///< reward for a watchtower quest
    int inn_tokens   = 1; ///< reward for an inn quest
    int structure_tokens = 1; ///< reward for a LOCAL_BUILD_STRUCTURE quest
    int town_hall_tokens = 2; ///< reward for the starter LOCAL_BUILD_TOWN_HALL quest
    /**
     * Draw weights of the five infrastructure groups, in this order:
     * roads; watchtower + inn; the production buildings (farm, ranch, mine,
     * quarry, timber yard, trapping hut); stables + oasis; temple + caravanserai.
     * A group with no candidate hands its weight to the others, so only the
     * ratios between available groups matter. See
     * docs/QUEST_IDEAS_AND_PLAYER_ACTIVITY.md section 9.9.
     */
    std::array<int, 5> infra_group_weights = { 25, 20, 35, 10, 10 };
    int road_search_min = 3;     ///< nearest settlement a road quest may link to
    int road_search_max = 10;    ///< farthest settlement a road quest may link to
    QuestDeliveryRules delivery;
};

/// Quest tunables.
struct QuestRules {
    QuestRewardRules reward;
    QuestGenerationRules generation;
};

/**
 * @brief Range checks for one tier of the quest board, run at compile time.
 * @param t            Tier values to check.
 * @param start_depth  Shared domain starting radius.
 */
[[nodiscard]] consteval bool valid_tier(const QuestTierRules& t, const int start_depth) noexcept
{
    return t.active_cap >= 0 && t.new_per_turn >= 0 && t.new_per_turn <= t.active_cap
        && t.combat_cap >= 0 && t.combat_cap <= t.active_cap
        && t.dungeon_cap >= 0 && t.dungeon_cap <= t.combat_cap
        && t.infra_cap >= 0 && t.economy_cap >= 0 && t.missions_cap >= 0
        && t.domain_water_limit >= 0 && t.domain_min_land >= 0
        && t.domain_max_depth >= start_depth;
}

/**
 * @brief Range checks for quest values, run at compile time by each ruleset
 * (`static_assert(valid(config.quests))`).
 * @note discount_pct is 1..99: 100 would make debt meaningless, 0 would burn tokens.
 */
[[nodiscard]] consteval bool valid(const QuestRules& q) noexcept
{
    const QuestRewardRules& r = q.reward;
    const QuestGenerationRules& g = q.generation;
    return r.token_value >= 1 && r.token_variance >= 0 && r.magic_one_in >= 1
        && r.discount_pct >= 1 && r.discount_pct <= 99
        && g.dungeon_ttl >= 1 && g.hunt_ttl >= 1 && g.lair_ttl >= 1 && g.build_ttl >= 1
        && g.structure_ttl >= 1
        && g.delivery.ttl >= 1 && g.delivery.tokens >= 1 && g.delivery.batch_value >= 1
        && g.delivery.tool_batch >= 1 && g.delivery.tool_chance_pct >= 0 && g.delivery.tool_chance_pct <= 100
        && g.delivery.recent_weight >= 1 && g.delivery.recent_weight <= g.delivery.fresh_weight
        && g.delivery.fresh_weight <= 100
        && g.start_depth >= 2
        && g.dungeon_draw_pct >= 0 && g.dungeon_draw_pct <= 100
        && g.dungeon_min_turns_left >= 0
        && g.max_new_per_category >= 1 && g.max_new_dungeons >= 0
        && valid_tier(g.tier[0], g.start_depth)
        && valid_tier(g.tier[1], g.start_depth)
        && valid_tier(g.tier[2], g.start_depth)
        && g.road_tokens >= 1 && g.tower_tokens >= 1 && g.inn_tokens >= 1
        && g.structure_tokens >= 1 && g.town_hall_tokens >= 1
        && std::ranges::all_of(g.infra_group_weights, [](const int w) { return w >= 0; })
        && std::ranges::any_of(g.infra_group_weights, [](const int w) { return w > 0; })
        && g.road_search_min >= 1 && g.road_search_max >= g.road_search_min;
}

/**
 * @brief Size of the shared dungeon level (create_dungeon_level, neworigins/map.cpp).
 *
 * Every dungeon instance lives in its own dungeon::CELL_SIZE x CELL_SIZE cell of this
 * level, so the cell count (width / 8) * (height / 8) is also the ceiling on dungeons
 * alive at once (ProcessDungeons, dungeon.cpp). The shape does not matter to the
 * game; a wide, low level fits a monitor in any map client.
 * Read only when a world is created or migrated: the size is saved with the world.
 */
struct DungeonLevelRules {
    int width  = 0; ///< grid width in x coordinates; 0 = the surface width
    int height = 0; ///< grid height in y coordinates; 0 = the surface height

    /**
     * @brief Level width for a world whose surface is surface_width wide.
     * @return width, or surface_width when width is 0
     */
    [[nodiscard]] constexpr int width_for(const int surface_width) const noexcept {
        return width > 0 ? width : surface_width;
    }

    /**
     * @brief Level height for a world whose surface is surface_height tall.
     * @return height, or surface_height when height is 0
     */
    [[nodiscard]] constexpr int height_for(const int surface_height) const noexcept {
        return height > 0 ? height : surface_height;
    }
};

/// Dungeon tunables.
struct DungeonRules {
    DungeonLevelRules level;
};

/**
 * @brief Range checks for dungeon values, run at compile time by each ruleset
 * (`static_assert(valid(config.dungeons))`).
 * @note A set size must be a whole number of 8x8 cells (dungeon::CELL_SIZE); a
 * remainder would be hexes no dungeon can ever use.
 */
[[nodiscard]] consteval bool valid(const DungeonRules& d) noexcept
{
    const auto whole_cells = [](const int n) { return n == 0 || (n >= 8 && n % 8 == 0); };
    return whole_cells(d.level.width) && whole_cells(d.level.height);
}

/**
 * @brief Settlement garrison skill levels by town type (TOWN_VILLAGE / TOWN_TOWN / TOWN_CITY).
 *
 * The single source for every place that creates or upgrades guards (CreateCityMon,
 * CreateGuardMelee/Ranged/Mage*, CreateGuardCommander, CreateMayor, AdjustCityMon), so
 * a guard restored after a battle or upgraded when its settlement grows gets the same
 * levels as one created with the world. With the defaults:
 *
 *   militia COMB / archers LBOW        2 / 3 / 4   fighter_skill()
 *   every guard unit's OBSE            3 / 4 / 5   observation()
 *   energy shield mage (FORC + ESHI)   3 / 4 / 5   mage_level(..., true, ...)
 *   force shield / fire mage           2 / 3 / 4   mage_level(..., false, ...)
 *
 * Starting cities and the Nexus count as TOWN_CITY.
 */
struct GuardRules {
    int fighter_base     = 2;  ///< militia / archer combat skill = towntype + fighter_base
    int observation_base = 3;  ///< guard OBSE = towntype + observation_base
    int mage_base        = 2;  ///< garrison mage FORC and spell = towntype + mage_base
    int eshi_bonus       = 1;  ///< extra levels for the energy shield mage, the garrison's main protection

    /**
     * @brief Combat skill (COMB or LBOW) of militia and archers.
     * @param towntype TOWN_VILLAGE, TOWN_TOWN or TOWN_CITY
     * @return towntype + fighter_base
     */
    [[nodiscard]] constexpr int fighter_skill(const int towntype) const noexcept {
        return towntype + fighter_base;
    }

    /**
     * @brief Observation of every guard unit: militia, archers, mages, commander, mayor.
     * @param towntype TOWN_VILLAGE, TOWN_TOWN or TOWN_CITY
     * @return towntype + observation_base
     * @note Observation doubles as the unit's rank: a name is upgraded when it grows.
     */
    [[nodiscard]] constexpr int observation(const int towntype) const noexcept {
        return towntype + observation_base;
    }

    /**
     * @brief FORC and combat spell level of a garrison mage.
     *
     * Base towntype + mage_base, raised to start_city_mages in a starting city or the
     * Nexus when that is higher; the energy shield mage adds eshi_bonus on top.
     *
     * @param towntype         TOWN_VILLAGE, TOWN_TOWN or TOWN_CITY
     * @param energy_shield    the mage's combat spell is ENERGY_SHIELD
     * @param start_city_mages minimum base level (GameDefs START_CITY_MAGES); 0 outside
     *                         starting cities and the Nexus
     * @return the level for both FORC and the combat spell
     * @example mage_level(TOWN_CITY, true, 0) == 5, mage_level(TOWN_CITY, false, 6) == 6
     */
    [[nodiscard]] constexpr int mage_level(const int towntype, const bool energy_shield,
                                           const int start_city_mages) const noexcept {
        const int base = std::max(towntype + mage_base, start_city_mages);
        return energy_shield ? base + eshi_bonus : base;
    }

    /**
     * @brief Observation of a militia/archer unit, following the highest tier it reached.
     *
     * The combat skill is never lowered, so it records the highest tier the settlement
     * reached; Observation is set to that tier's level. It survives a shrinking
     * settlement, and anything above it is lowered.
     *
     * @param towntype      current TOWN_VILLAGE, TOWN_TOWN or TOWN_CITY
     * @param fighter_level the unit's COMB or LBOW after the tier upgrade
     * @return observation(towntype) + (fighter_level - fighter_skill(towntype))
     * @example a town that shrank to a village: reached_observation(TOWN_VILLAGE, 3) == 4
     */
    [[nodiscard]] constexpr int reached_observation(const int towntype,
                                                    const int fighter_level) const noexcept {
        return observation(towntype) + fighter_level - fighter_skill(towntype);
    }
};

/**
 * @brief Range checks for garrison values, run at compile time by each ruleset
 * (`static_assert(valid(config.guards))`).
 */
[[nodiscard]] consteval bool valid(const GuardRules& g) noexcept
{
    return g.fighter_base >= 1 && g.observation_base >= 0 && g.mage_base >= 1 && g.eshi_bonus >= 0;
}

/**
 * @brief Naming of the surface water by the parametric generator (ocean_naming.hpp).
 *
 * Off: every connected water body gets one name, which on a map with polar sea lanes
 * and an equatorial sea means one ocean for nearly all the water. On: that water is
 * split along its narrows into oceans (equatorial and polar) and seas (the water
 * between the landmasses), so a player can tell which ocean a fleet sails in.
 * Only the names change: terrain, rivers and the random-number stream are untouched.
 * Read only when a world is created.
 */
struct OceanNamingRules {
    bool enabled     = false;
    int polar_lat    = 80;   ///< latitude (degrees) from which water counts as a polar ocean
    int ocean_target = 180;  ///< hexes per ocean; an ocean or sea stretch is cut into size / this parts
    int bay_min      = 6;    ///< parts smaller than this fold into their neighbour
    int strait_max   = 14;   ///< band parts up to this size are straits (2+ landmasses) or bays (1)
    int neck_depth   = 2;    ///< a narrows splits two basins only if it is this many hexes shallower than both
    int ocean_min    = 60;   ///< an ocean (equatorial or polar) smaller than this folds into a neighbouring ocean
    /// Also name the underground water by basin, with the same numbers but no latitude
    /// belts: a basin of underground_sea_min hexes or more is a sea ("X Undersea",
    /// "X Deep Sea"), a smaller one or an isolated pocket a sump ("X Sump", "X Deep Sump").
    bool underground = false;
    int underground_sea_min = 10;  ///< smallest underground basin named a sea rather than a sump
};

/**
 * @brief Underworld chambers joined by tunnel corridors (underworld_tunnels.hpp,
 * carve_underworld_tunnels() in neworigins/map.cpp).
 *
 * Off: tunnels are seeded like any other terrain and grow into patches, and
 * MakeUWMaze() cuts links at random, tunnels most of all. On: the anchors seed only
 * cavern and underforest, each grown patch is a chamber, and tunnels are carved as
 * short corridors through the wall between two chambers. Links between chambers are
 * mostly cut, links along a corridor never, and every piece of land that was connected
 * before the cuts stays connected. The underdeep is unaffected.
 * Read only when a world is created.
 */
struct UnderworldTunnelRules {
    bool enabled       = false;
    int max_share_pct  = 18;  ///< corridor budget: tunnel hexes as % of the level's land
    int half_length    = 3;   ///< most hexes a corridor reaches into each of its two chambers
    int min_chamber    = 6;   ///< a chamber smaller than this folds into its neighbour
    int extra_link_pct = 25;  ///< % a neighbouring chamber pair beyond the spanning tree also gets a corridor
    int chamber_cut    = 15;  ///< % a link inside one chamber is cut
    int wall_cut       = 90;  ///< % a link between two chambers, not through their corridor, is cut
    int coast_cut      = 60;  ///< % a land-sea link is cut; every coastal chamber keeps one open
};

/**
 * @brief Underground water that the anchors leave as a single hex of sea shut in by land
 * (landlocked_seas_to_lakes() in neworigins/map.cpp).
 *
 * Off: it stays sea, a one-hex ocean no ship can reach or leave. On: it becomes a lake
 * and takes a lake name like any other. Underworld and underdeep only; the surface is
 * built by another generator and is never touched.
 * Read only when a world is created.
 */
struct UndergroundLakeRules {
    bool landlocked_seas = false;  ///< turn a sea hex with no water neighbour into a lake
};

/// World generation tunables.
struct MapRules {
    OceanNamingRules ocean_naming;
    UnderworldTunnelRules underworld_tunnels;
    UndergroundLakeRules underground_lakes;
};

/**
 * @brief Range checks for map values, run at compile time by each ruleset
 * (`static_assert(valid(config.map))`).
 */
[[nodiscard]] consteval bool valid(const MapRules& m) noexcept
{
    const OceanNamingRules& o = m.ocean_naming;
    const UnderworldTunnelRules& t = m.underworld_tunnels;
    const auto pct = [](const int v) { return v >= 0 && v <= 100; };
    return o.polar_lat > 0 && o.polar_lat <= 90 && o.ocean_target >= 1
        && o.bay_min >= 1 && o.strait_max >= o.bay_min && o.neck_depth >= 1 && o.ocean_min >= o.bay_min
        && o.underground_sea_min >= 1
        && pct(t.max_share_pct) && t.half_length >= 1 && t.min_chamber >= 1
        && pct(t.extra_link_pct) && pct(t.chamber_cut) && pct(t.wall_cut) && pct(t.coast_cut);
}

/// One mount that also gives its riding bonus in water.
struct WaterMount {
    std::string_view tag;  ///< mount item tag, e.g. "TURT"; empty marks an unused slot
    int max_bonus = 0;     ///< highest riding bonus it gives in water terrain
};

/**
 * @brief Combat mounts that fight in water (ocean, lake, deadwater).
 *
 * On land and in the air the mount table (MountDefs) decides: a ridden mount gives its
 * bonus where the terrain allows ridden mounts, a flying one where it allows flying
 * mounts. Water allows only flying mounts, so a swimming mount gives nothing there
 * unless it is listed here. The engine default lists none.
 *
 * Read by mount_bonus_cap() (items.cpp), and through it by battle, the rules and the
 * JSON report.
 */
struct MountRules {
    std::array<WaterMount, 4> water {};

    /// @return the water cap of the mount with this tag, or -1 when it is not listed
    [[nodiscard]] constexpr int water_cap(const std::string_view tag) const noexcept {
        for (const WaterMount& w : water)
            if (!w.tag.empty() && w.tag == tag) return w.max_bonus;
        return -1;
    }
};

/**
 * @brief Range checks for mount values, run at compile time by each ruleset
 * (`static_assert(valid(config.mounts))`).
 */
[[nodiscard]] consteval bool valid(const MountRules& m) noexcept
{
    return std::ranges::all_of(m.water, [](const WaterMount& w) {
        return w.tag.empty() || (w.max_bonus >= 1 && w.max_bonus <= 5);
    });
}

/**
 * @brief Town growth: past the town's capacity, the market tally and the development roll.
 *
 * Market tally and development (dev_*_points_pct, trade_demand_on_sale_pct, dev_ladder,
 * dev_ladder_floor_pct) are read by ARegion::TallyTownMarkets() and ARegion::PostTurn();
 * the defaults keep the original weights, the full trade market in the demand and three
 * independent development rolls.
 *
 * Growth past hab: Grow() first fills the free space of the town and of the region, each
 * side getting at most its own free space. Growth that does not fit goes to the town above hab,
 * at most over_hab_allowance() people per turn: over_hab_rate_pct % of hab while the
 * town is at hab, falling linearly to zero at over_hab_ceiling_pct % of hab. The rest
 * is lost. A town above hab shrinks back by the idle decay in Grow() when nobody
 * produces or sells goods there.
 *
 * The engine default (rate 0) stops a town at hab. Read by ARegion::DistributeGrowth()
 * (economy.cpp).
 */
struct TownGrowthRules {
    int over_hab_rate_pct    = 0;    ///< growth per turn above hab while the town is at hab, % of hab; 0 = off
    int over_hab_ceiling_pct = 100;  ///< town population where growth above hab reaches zero, % of hab

    /// Development points per unit traded in a town market, in hundredths (1200 = 12 points).
    /// Independent of the unit's weight in population growth. Read by
    /// ARegion::TallyTownMarkets().
    int dev_trade_bought_points_pct = 1200;  ///< trade good bought from the town
    int dev_trade_sold_points_pct   = 300;   ///< trade good sold to the town
    int dev_normal_points_pct       = 100;   ///< other goods sold to the town
    int dev_food_points_pct         = 50;    ///< food sold to the town (fish too)
    /// Trade-good demand counted in the growth denominator, as % of the goods on sale this
    /// turn, never above the full market: min(pct * on_sale / 100, maxamt). The goods on sale
    /// grow with the town from minpop to maxpop, so 300 counts the full market from a third of
    /// that way on and a newly opened good enters the denominator gradually.
    /// 0 = the full market (maxamt) at once. Read by ARegion::TallyTownMarkets().
    int trade_demand_on_sale_pct = 0;
    /// true: a town's development grows by the ladder roll (development_ladder_expectation());
    /// false: three independent rolls. Read by ARegion::PostTurn().
    bool dev_ladder = false;
    /// Ladder: below this share of the +3 boundary, in %, development does not grow.
    int dev_ladder_floor_pct = 15;

    /**
     * @brief The most people the town may gain above hab this turn.
     *
     * allow = rate * (ceiling * hab - 100 * max(pop, hab)) / (100 * (ceiling - 100))
     *
     * @param pop town population after it got its share of the free space
     * @param hab town capacity (town->hab)
     * @return 0 when off, when hab <= 0, or when pop is at or above the ceiling
     * @example rate 2, ceiling 150, hab 8000: pop 8000 -> 160, pop 10000 -> 80, pop 12000 -> 0
     */
    [[nodiscard]] constexpr int over_hab_allowance(const int pop, const int hab) const noexcept {
        if (over_hab_rate_pct <= 0 || over_hab_ceiling_pct <= 100 || hab <= 0) return 0;
        const long long room = static_cast<long long>(over_hab_ceiling_pct) * hab
            - 100LL * std::max(pop, hab);
        if (room <= 0) return 0;
        return static_cast<int>(over_hab_rate_pct * room / (100LL * (over_hab_ceiling_pct - 100)));
    }
};

/**
 * @brief Range checks for town growth values, run at compile time by each ruleset
 * (`static_assert(valid(config.town_growth))`).
 */
[[nodiscard]] consteval bool valid(const TownGrowthRules& t) noexcept
{
    return t.over_hab_rate_pct >= 0 && t.over_hab_rate_pct <= 100
        && t.over_hab_ceiling_pct >= 100 && t.over_hab_ceiling_pct <= 1000
        && t.dev_trade_bought_points_pct >= 0 && t.dev_trade_bought_points_pct <= 10000
        && t.dev_trade_sold_points_pct >= 0 && t.dev_trade_sold_points_pct <= 10000
        && t.dev_normal_points_pct >= 0 && t.dev_normal_points_pct <= 10000
        && t.dev_food_points_pct >= 0 && t.dev_food_points_pct <= 10000
        && t.trade_demand_on_sale_pct >= 0 && t.trade_demand_on_sale_pct <= 1000
        && t.dev_ladder_floor_pct >= 0 && t.dev_ladder_floor_pct <= 99;
}

/// All typed ruleset parameters.
struct RulesetConfig {
    PirateRules pirates;
    QuestRules quests;
    DungeonRules dungeons;
    GuardRules guards;
    MapRules map;
    MountRules mounts;
    TownGrowthRules town_growth;
};

/**
 * @brief The active ruleset's parameters. Defined by the ruleset, read-only.
 */
[[nodiscard]] const RulesetConfig& ruleset_config();
