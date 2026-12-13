// unittest/quest_setup.cpp — minimal quest candidate tables for unit tests.
// Mirrors the structure of neworigins/quest_setup.cpp but with a small subset
// of entries sufficient to exercise the quest generation logic.

#include "quest_data.h"
#include "../gamedata.h"
#include "../dungeon.h"
#include "../aregion.h"

void NewOriginsSetupQuests()
{
    ClearQuestCandidates();

    // Minimal hunt_targets for test coverage.
    // Tests use I_WOLF (tier 1) and I_DRAGON (tier 5) to verify token lookup.
    AddHuntTarget(I_WOLF,    1);
    AddHuntTarget(I_DRAGON,  5);
    AddHuntTarget(I_TROLL,   2);
    AddHuntTarget(I_SKELETON,3);

    // Dungeon lair targets (O_DUNGEON_ENTRANCE is matched by dungeon_type).
    // These mirror neworigins/quest_setup.cpp (6/9/12/15 tokens); without them
    // the generator skips every dungeon boss because dtok would be zero.
    AddLairTarget(O_DUNGEON_ENTRANCE, 6,  ARegionArray::LEVEL_SURFACE,
                  static_cast<int>(DungeonType::DUNGEON_KOBOLD_WARRENS));
    AddLairTarget(O_DUNGEON_ENTRANCE, 9,  ARegionArray::LEVEL_SURFACE,
                  static_cast<int>(DungeonType::DUNGEON_SKELETON_RUINS));
    AddLairTarget(O_DUNGEON_ENTRANCE, 12, ARegionArray::LEVEL_SURFACE,
                  static_cast<int>(DungeonType::DUNGEON_DEMON_PIT));
    AddLairTarget(O_DUNGEON_ENTRANCE, 15, ARegionArray::LEVEL_SURFACE,
                  static_cast<int>(DungeonType::DUNGEON_DRAGON_LAIR));

    // Boss targets for pirate captain tests.
    AddBossTarget(I_PIRATE_CAPTAIN, 4);

    // Minimal reward pools — fallback for tests that don't set up their own pools.
    // DISABLED check is absent from pick_quest_reward (pool is GM-curated),
    // so any item with baseprice > 0 works here.
    ClearRewardPools();
    AddRewardMagic    (I_SHIELDSTONE);  // 1,000g
    AddRewardEquipment(I_MBAXE);        // 300g
    AddRewardResource (I_MITHRIL);      // 100g
}
