#include "ruleset_config.h"

// Keep delivery generation off in the existing worlds; its fixtures stamp this slug.
const RulesetConfig& ruleset_config()
{
    static constexpr RulesetConfig config {
        .quests = { .generation = { .delivery = { .world = "delivery-test", .tool_chance_pct = 25 } } },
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
