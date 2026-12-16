#include "ruleset_config.h"

// NewOrigins values for the typed ruleset parameters. Only what differs from the
// engine defaults in ruleset_config.h is listed here.
const RulesetConfig& ruleset_config()
{
    static constexpr RulesetConfig config {
        .pirates = {
            .treasure_map = { .decipher_chance = 30 },
            .recruit = { .intake_up = 4, .intake_down = 2, .pop_cost = 2 },
            .promotion = { .bosun_chance = 10, .elite_captain_per_mille = 20 },
            .map_drop = { .chance_cap = 60, .hideout_soft_cap_percent = 7 },
            .spawn = {
                .elite_spawn_pct = 4,
                .crew_growth_start_turn = 20,
                .crew_growth_full_turn = 60,
                .crew_growth_max_pct = 200,
            },
        },
        .quests = { .generation = { .delivery = { .world = "trident", .tool_chance_pct = 25 } } },
        .dungeons = { .level = { .width = 128, .height = 32 } },
        .map = {
            .ocean_naming = { .enabled = true, .underground = true },
            .underworld_tunnels = { .enabled = true },
            .underground_lakes = { .landlocked_seas = true },
        },
        .mounts = { .water = {{ { .tag = "TURT", .max_bonus = 1 } }} },
        .town_growth = {
            .over_hab_rate_pct = 2,
            .over_hab_ceiling_pct = 150,
            .dev_trade_bought_points_pct = 1200,
            .dev_trade_sold_points_pct = 300,
            .dev_normal_points_pct = 100,
            .dev_food_points_pct = 150,
            .trade_demand_on_sale_pct = 300,
            .dev_ladder = true,
            .dev_ladder_floor_pct = 15,
        },
    };
    static_assert(valid(config.pirates));
    static_assert(valid(config.quests));
    static_assert(valid(config.dungeons));
    static_assert(valid(config.guards));
    static_assert(valid(config.map));
    static_assert(valid(config.mounts));
    static_assert(valid(config.town_growth));
    return config;
}
