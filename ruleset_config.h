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
    /// Captain ceiling = max(1, water_hexes * this / 1000).
    int elite_captain_per_mille = 10;
    /// Share of the ceiling reserved for the surface; the deep holds the rest.
    int elite_captain_surface_share_pct = 67;
    bool merge   = true; ///< let two eligible captainless fleets merge
    int cooldown = 6;    ///< turns a fleet waits after its captain died (set in Army::Lose)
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
 * @brief Pirate fleet generation (Game::MakePirateFleet, npc.cpp).
 */
struct SpawnRules {
    int elite_spawn_pct = 10; ///< % chance a newly spawned fleet is born elite (captain + bosun)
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
 * @brief Mayor quest board (quest_generator.cpp).
 */
struct QuestGenerationRules {
    int ttl         = 12; ///< turns before an unfinished local quest expires
    int per_mayor   = 5;  ///< active local quests per mayor
    int dungeon_cap = 1;  ///< dungeon quests per mayor
    int hunt_cap    = 2;  ///< hunt / lair quests per mayor
    int infra_cap   = 1;  ///< road / tower / inn quests per mayor
    int road_tokens  = 1; ///< reward for a road quest
    int tower_tokens = 1; ///< reward for a watchtower quest
    int inn_tokens   = 1; ///< reward for an inn quest
    int domain_water_limit = 16; ///< water hexes kept in a mayor's domain, closest first
    int domain_min_land    = 24; ///< the domain grows until it has this many land hexes...
    int domain_max_depth   = 4;  ///< ...or reaches this radius (it starts at 2)
    int road_search_min = 3;     ///< nearest settlement a road quest may link to
    int road_search_max = 10;    ///< farthest settlement a road quest may link to
};

/// Quest tunables.
struct QuestRules {
    QuestRewardRules reward;
    QuestGenerationRules generation;
};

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
        && g.ttl >= 1 && g.per_mayor >= 0
        && g.dungeon_cap >= 0 && g.hunt_cap >= 0 && g.infra_cap >= 0
        && g.road_tokens >= 1 && g.tower_tokens >= 1 && g.inn_tokens >= 1
        && g.domain_water_limit >= 0 && g.domain_min_land >= 0 && g.domain_max_depth >= 2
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
    MountRules mounts;
    TownGrowthRules town_growth;
};

/**
 * @brief The active ruleset's parameters. Defined by the ruleset, read-only.
 */
[[nodiscard]] const RulesetConfig& ruleset_config();
