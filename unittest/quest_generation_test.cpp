#include "external/boost/ut.hpp"
#include "game.h"
#include "gamedata.h"
#include "quests.h"
#include "quest_data.h"
#include "ruleset_config.h"
#include "object.h"
#include "production.h"
#include "unit.h"
#include "dungeon.h"
#include "market.h"
#include "rng.hpp"
#include "testhelper.hpp"
#include "text_report_generator.hpp"

#include <algorithm>
#include <initializer_list>
#include <list>
#include <map>
#include <queue>
#include <set>
#include <sstream>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace ut = boost::ut;
using namespace std;

namespace {

// --- Helpers ----------------------------------------------------------------

Unit *find_mayor_in_hall(ARegion *r) {
    for (const auto o : r->objects) {
        if (o->type != O_TOWN_HALL || o->incomplete > 0) continue;
        for (const auto u : o->units)
            if (u->type == U_MAYOR && u->GetMen() > 0) return u;
    }
    return nullptr;
}

Object *find_town_hall(ARegion *r) {
    for (const auto o : r->objects)
        if (o->type == O_TOWN_HALL && o->incomplete <= 0) return o;
    return nullptr;
}

// Spawn a completed Town Hall and move a fresh mayor into it, invested with his
// seal of office - CreateMayor spawns him bare and AdjustCityMon hands the
// cornucopia over a turn later, which quest generation requires.
// Returns {hall, mayor}.
pair<Object*, Unit*> setup_hall_with_mayor(UnitTestHelper& helper, ARegion *r) {
    helper.create_building(r, nullptr, O_TOWN_HALL);
    Object *hall = find_town_hall(r);
    if (hall) hall->incomplete = 0;
    helper.spawn_mayor(r, hall);
    Unit *mayor = find_mayor_in_hall(r);
    if (mayor) mayor->items.SetNum(I_CORNUCOPIA, 1);
    return {hall, mayor};
}

// Count active LOCAL quests issued by mayor_num.
int count_mayor_quests(int mayor_num) {
    int n = 0;
    for (const auto& q : quests)
        if (q->scope == Quest::SCOPE_LOCAL && q->issuer_unit == mayor_num) n++;
    return n;
}

// Hand-built LOCAL quest issued by mayor_num from city r, with a unique number.
// A road quest needs no monster target, so completion is driven directly.
shared_ptr<Quest> make_issued_road_quest(int num, int mayor_num, ARegion *r, int road_type) {
    auto q = make_shared<Quest>();
    q->num           = num;
    q->type          = -1;
    q->scope         = Quest::SCOPE_LOCAL;
    q->subtype       = Quest::LOCAL_BUILD_ROAD;
    q->tokens        = 1;
    q->issuer_unit   = mayor_num;
    q->issuer_region = r->num;
    q->created_turn  = 1;
    q->expires_turn  = 99;
    q->target        = -1;
    q->regionnum     = r->num;
    q->building      = road_type;
    q->regionname    = "Testburg";
    quests.push_back(q);
    return q;
}

// --- Starter Town Hall quest helpers ---------------------------------------

Unit *find_living_mayor(ARegion *r) {
    for (const auto o : r->objects)
        for (const auto u : o->units)
            if (u->type == U_MAYOR && u->GetMen() > 0) return u;
    return nullptr;
}

// Return the settlement's living mayor, spawning a test mayor if none exists.
Unit *ensure_mayor(UnitTestHelper& helper, ARegion *r) {
    Unit *mayor = find_living_mayor(r);
    if (!mayor) {
        helper.spawn_mayor(r);
        mayor = find_living_mayor(r);
    }
    return mayor;
}

// Each test starts with an empty quest list and an outdoor mayor.
struct StarterSettlement {
    UnitTestHelper helper;
    Faction *settlers;
    ARegion *region;
    Unit *mayor;

    StarterSettlement() {
        helper.initialize_game();
        helper.setup_turn();
        settlers = helper.create_faction("Settlers");
        region = helper.get_first_unit(settlers)->object->region;
        mayor = ensure_mayor(helper, region);
    }

    void generate() {
        helper.run_generate_town_hall_quest_for_mayor(region, mayor);
    }

    shared_ptr<Quest> starter() const {
        for (const auto& q : quests)
            if (q->scope == Quest::SCOPE_LOCAL && q->subtype == Quest::LOCAL_BUILD_TOWN_HALL &&
                q->issuer_region == region->num) return q;
        return nullptr;
    }
};

// ---------------------------------------------------------------------------
// Tier-based generation helpers (approved 2026-12-13)
//
// The approved numbers live in RulesetConfig quests.generation; the helpers
// below read them so the suite never duplicates the contract.
//
// The board, TTL and uniqueness tests run on the default 2x4 fixture. The
// domain shape and real road routes need a bigger world, so those tests ask
// NewGame for one flat 16x16 surface level through
// UnitTestHelper::set_surface_world_size instead of changing the fixture.
// ---------------------------------------------------------------------------
enum QuestTier { TIER_VILLAGE = 0, TIER_TOWN = 1, TIER_CITY = 2 };

// The approved numbers live in RulesetConfig (neworigins values are the
// defaults in ruleset_config.h). Reading them here keeps the tests in step
// with the contract instead of duplicating it.
const QuestGenerationRules& quest_gen() {
    return ruleset_config().quests.generation;
}

const QuestTierRules& tier_rules(int tier) {
    return quest_gen().tier[tier];
}

/**
 * @brief Places a settlement in the requested tier with a fixed population.
 *
 * TownInfo::TownType() derives the tier from pop and dev. With dev = 0 and the
 * unittest ruleset's CITY_POP = 20000 the thresholds are pop 2000 (village),
 * 8000 (town) and 30000 (city). hab is kept equal to pop so a tier computed
 * from habitat sees the same shape.
 *
 * A missing town is created as a village first; add_town rolls markets and
 * village size, so the explicit pop/hab/dev assignment afterwards is what makes
 * the tier exact. Existing settlements are re-levelled in place, not rebuilt.
 */
void set_town_tier(ARegion *r, int tier) {
    if (!r->town) r->add_town(TOWN_VILLAGE, "Tier Test Town");
    int pop = tier == TIER_VILLAGE ? 2000 : tier == TIER_TOWN ? 8000 : 30000;
    r->town->pop = pop;
    r->town->hab = pop;
    r->town->dev = 0;
}

// Spawn a completed hall, seat an invested mayor and give him the city key.
pair<Object*, Unit*> make_mayor_site(UnitTestHelper& helper, ARegion *r, int tier) {
    set_town_tier(r, tier);
    return setup_hall_with_mayor(helper, r);
}

bool is_combat_quest(const Quest& q) {
    return q.subtype == Quest::LOCAL_HUNT || q.subtype == Quest::LOCAL_LAIR_CLEAR;
}

bool is_dungeon_quest(const Quest& q) {
    return q.subtype == Quest::LOCAL_LAIR_CLEAR && q.building < 0;
}

bool is_infra_quest(const Quest& q) {
    return q.subtype == Quest::LOCAL_BUILD_ROAD ||
           q.subtype == Quest::LOCAL_BUILD_TOWER ||
           q.subtype == Quest::LOCAL_BUILD_INN ||
           q.subtype == Quest::LOCAL_BUILD_STRUCTURE;
}

// TTL of a non-dungeon quest. Dungeon quests are checked separately because
// their expiry is clamped to the dungeon's remaining life.
int plain_ttl(const Quest& q) {
    const QuestGenerationRules& gen = quest_gen();
    switch (q.subtype) {
        case Quest::LOCAL_HUNT:            return gen.hunt_ttl;
        case Quest::LOCAL_LAIR_CLEAR:      return q.building < 0 ? gen.dungeon_ttl : gen.lair_ttl;
        case Quest::LOCAL_BUILD_ROAD:
        case Quest::LOCAL_BUILD_TOWER:
        case Quest::LOCAL_BUILD_INN:       return gen.build_ttl;
        case Quest::LOCAL_BUILD_STRUCTURE: return gen.structure_ttl;
        case Quest::LOCAL_BUILD_TOWN_HALL: return 0;
        default:                           return -1;
    }
}

template <typename Pred>
int count_local_quests(int mayor_num, Pred pred) {
    int n = 0;
    for (const auto& q : quests)
        if (q->scope == Quest::SCOPE_LOCAL && q->issuer_unit == mayor_num && pred(*q))
            ++n;
    return n;
}

int count_local_quests(int mayor_num) {
    return count_local_quests(mayor_num, [](const Quest&) { return true; });
}

set<int> quest_numbers() {
    set<int> nums;
    for (const auto& q : quests) nums.insert(q->num);
    return nums;
}

// Quests targeting a specific unit (kill / lair / dungeon bounties).
int count_quests_targeting(int unit_num) {
    int n = 0;
    for (const auto& q : quests)
        if (q->target == unit_num) ++n;
    return n;
}

int count_dungeon_quests(int mayor_num) {
    return count_local_quests(mayor_num, is_dungeon_quest);
}

// The unittest surface level, in fixed coordinates.
vector<ARegion*> test_surface_regions(UnitTestHelper& helper) {
    return { helper.get_region(0, 0, 0), helper.get_region(0, 2, 0),
             helper.get_region(1, 1, 0), helper.get_region(1, 3, 0) };
}

void give_wolves(UnitTestHelper& helper, ARegion *r, int n) {
    for (int i = 0; i < n; ++i) helper.create_monster(r, I_WOLF, 3);
}

// Drops every production resource from r, so no production structure can be
// offered there.
void clear_products(ARegion *r) {
    for (auto p : r->products) delete p;
    r->products.clear();
}

// Removes structure-build candidates from r: the hex keeps no production
// resource and a settlement receives the one settlement-only structure, so no
// LOCAL_BUILD_STRUCTURE candidate remains.
void block_structure_candidates(UnitTestHelper& helper, ARegion *r) {
    clear_products(r);
    if (r->town) helper.create_building(r, nullptr, O_CARAVANSERAI);
}

// Installs an inn and a watchtower and clears the structure candidates, so r
// offers no infrastructure candidate of any kind.
void block_infrastructure(UnitTestHelper& helper, ARegion *r) {
    helper.create_building(r, nullptr, O_TOWER);
    helper.create_building(r, nullptr, O_INN);
    block_structure_candidates(helper, r);
}

// A lair object holding a monster: LOCAL_LAIR_CLEAR candidate with a 9-turn TTL.
Object *add_lair_with_monster(UnitTestHelper& helper, ARegion *r, int monster_item) {
    helper.create_building(r, nullptr, O_CAVE);
    int lair_num = r->buildingseq - 1;
    Object *lair = nullptr;
    for (auto o : r->objects)
        if (o->num == lair_num) { lair = o; break; }
    Unit *u = helper.create_monster(r, monster_item, 3);
    if (lair) u->MoveUnit(lair);
    return lair;
}

// ---------------------------------------------------------------------------
// Dungeon fixtures. Bosses live on the underworld level so their kill items
// never enter the surface domain's ordinary-monster candidate scan.
// ---------------------------------------------------------------------------
Object *add_dungeon_entrance(ARegion *surf, int obj_num) {
    Object *o = new Object(surf);
    o->num = obj_num;
    o->type = O_DUNGEON_ENTRANCE;
    o->set_name("Test Dungeon");
    o->incomplete = 0;
    surf->objects.push_back(o);
    return o;
}

int boss_item_for(DungeonType type) {
    switch (type) {
        case DungeonType::DUNGEON_KOBOLD_WARRENS: return I_ETTIN;
        case DungeonType::DUNGEON_SKELETON_RUINS: return I_LICH;
        case DungeonType::DUNGEON_DEMON_PIT:      return I_DEVIL;
        case DungeonType::DUNGEON_DRAGON_LAIR:    return I_DRAGON;
        default:                                  return -1;
    }
}

DungeonInstance make_test_dungeon(DungeonType type, ARegion *surf, ARegion *room,
                                  int entrance_obj_num, int spawn_turn) {
    DungeonInstance d;
    d.id = 5000 + surf->num;
    d.type = type;
    d.state = DungeonSlotState::ACTIVE;
    d.surface_region_num = surf->num;
    d.entrance_object_num = entrance_obj_num;
    d.entry_region_num = room->num;
    d.boss_region_num = room->num;
    d.spawn_turn = spawn_turn;
    d.room_nums = { room->num };
    return d;
}

Unit *spawn_boss(UnitTestHelper& helper, ARegion *room, DungeonType type) {
    Faction *mon = helper.get_faction(helper.get_monfaction());
    Unit *boss = helper.create_unit(mon, room);
    int item = boss_item_for(type);
    if (item >= 0) boss->items.SetNum(item, 3);
    return boss;
}

} // anonymous namespace

// ---------------------------------------------------------------------------

ut::suite<"QuestGeneration"> quest_generation_suite = [] {
    using namespace ut;

    // -----------------------------------------------------------------------
    // Test 1: No monsters in domain → no kill quests generated
    // (infrastructure quests like road/tower may still be created)
    // -----------------------------------------------------------------------
    "no candidates → no kill quests generated"_test = [] {
        UnitTestHelper helper;
        helper.initialize_game();
        helper.setup_turn();

        ARegion *r = helper.get_region(0, 0, 0);
        auto [hall, mayor] = setup_hall_with_mayor(helper, r);
        expect(mayor != nullptr) << "mayor must exist";

        helper.run_generate_quests_for_mayor(r, mayor);

        int kill_quests = 0;
        for (const auto& q : quests) {
            if (q->scope == Quest::SCOPE_LOCAL && q->issuer_unit == mayor->num &&
                (q->subtype == Quest::LOCAL_HUNT || q->subtype == Quest::LOCAL_LAIR_CLEAR))
                kill_quests++;
        }
        expect(kill_quests == 0) << "no kill quests without monsters";
    };

    // -----------------------------------------------------------------------
    // Test 2: Wandering monster in domain → LOCAL_HUNT quest created
    // -----------------------------------------------------------------------
    "wandering monster → LOCAL_HUNT quest"_test = [] {
        UnitTestHelper helper;
        helper.initialize_game();
        helper.setup_turn();

        ARegion *r = helper.get_region(0, 0, 0);
        auto [hall, mayor] = setup_hall_with_mayor(helper, r);
        expect(mayor != nullptr) << "mayor must exist";

        // Spawn a wolf (I_WOLF, tokens=1 in hunt_targets).
        Unit *wolf = helper.create_monster(r, I_WOLF, 5);

        helper.run_generate_quests_for_mayor(r, mayor);

        expect(count_mayor_quests(mayor->num) >= 1)
            << "should create at least 1 quest";

        // A LOCAL_HUNT quest must have been issued by this mayor. The wolf is
        // only one of the domain candidates and the per-turn quota draws
        // randomly among them, so another monster may win the slot.
        bool found_hunt = false;
        bool wolf_quest_valid = true;
        for (const auto& q : quests) {
            if (q->scope != Quest::SCOPE_LOCAL || q->subtype != Quest::LOCAL_HUNT) continue;
            if (q->issuer_unit != mayor->num) continue;
            found_hunt = true;
            if (q->target == wolf->num) {
                // Validate wolf quest fields.
                if (q->tokens <= 0) wolf_quest_valid = false;
                if (q->issuer_region != r->num) wolf_quest_valid = false;
                // Approved hunt TTL from RulesetConfig.
                if (q->expires_turn != q->created_turn + ruleset_config().quests.generation.hunt_ttl)
                    wolf_quest_valid = false;
            }
        }
        expect(found_hunt) << "must find at least one LOCAL_HUNT from this mayor";
        expect(wolf_quest_valid) << "wolf quest fields must be valid if wolf was chosen";

        // Cleanup.
        r->Kill(wolf);
    };

    // -----------------------------------------------------------------------
    // Test 3: First pass respects the village per-turn quota (2) and the
    // combat hard ceiling (half the active cap).
    // -----------------------------------------------------------------------
    "village first pass respects its per-turn quota"_test = [] {
        UnitTestHelper helper;
        helper.initialize_game();
        helper.setup_turn();

        ARegion *r = helper.get_region(0, 0, 0);
        auto [hall, mayor] = make_mayor_site(helper, r, TIER_VILLAGE);
        expect(mayor != nullptr) << "mayor must exist";
        if (!mayor) return;

        give_wolves(helper, r, 10);
        helper.run_generate_quests_for_mayor(r, mayor);

        int created = count_mayor_quests(mayor->num);
        expect(created == tier_rules(TIER_VILLAGE).new_per_turn)
            << "an empty village board fills exactly its per-turn quota";
        expect(count_local_quests(mayor->num, is_combat_quest) <= tier_rules(TIER_VILLAGE).combat_cap)
            << "combat may not exceed half the village active cap";
    };

    // -----------------------------------------------------------------------
    // Test 4: Repeated passes never duplicate a target unit.
    // -----------------------------------------------------------------------
    "second generation pass does not duplicate a target"_test = [] {
        UnitTestHelper helper;
        helper.initialize_game();
        helper.setup_turn();

        ARegion *r = helper.get_region(0, 0, 0);
        auto [hall, mayor] = make_mayor_site(helper, r, TIER_VILLAGE);
        expect(mayor != nullptr) << "mayor must exist";
        if (!mayor) return;

        Unit *wolf = helper.create_monster(r, I_WOLF, 3);

        helper.run_generate_quests_for_mayor(r, mayor);
        helper.run_generate_quests_for_mayor(r, mayor);

        expect(count_quests_targeting(wolf->num) == 1)
            << "a target unit may appear in exactly one active quest";

        set<int> targets;
        for (const auto& q : quests) {
            if (q->scope != Quest::SCOPE_LOCAL || !is_combat_quest(*q)) continue;
            if (q->target < 0) continue;
            expect(targets.insert(q->target).second)
                << "kill targets must be unique across the active board";
        }
    };

    // -----------------------------------------------------------------------
    // Test 5: TTL expiry removes quests
    // -----------------------------------------------------------------------
    "expired quests are removed by ExpireLocalQuests"_test = [] {
        UnitTestHelper helper;
        helper.initialize_game();
        helper.setup_turn();

        ARegion *r = helper.get_region(0, 0, 0);
        auto [hall, mayor] = setup_hall_with_mayor(helper, r);
        expect(mayor != nullptr) << "mayor must exist";

        helper.create_monster(r, I_DRAGON, 1);
        helper.run_generate_quests_for_mayor(r, mayor);
        expect(count_mayor_quests(mayor->num) >= 1) << "quest created";

        // Artificially set expires_turn to current turn.
        int cur = helper.turn_number();
        for (const auto& q : quests)
            if (q->scope == Quest::SCOPE_LOCAL)
                const_cast<Quest&>(*q).expires_turn = cur;

        helper.run_expire_local_quests();
        expect(count_mayor_quests(mayor->num) == 0)
            << "all expired quests must be removed";
    };

    // -----------------------------------------------------------------------
    // Test 6: Awareness — faction unit in region gains quest awareness
    // -----------------------------------------------------------------------
    "unit in issuer region gains quest awareness"_test = [] {
        UnitTestHelper helper;
        helper.initialize_game();
        helper.setup_turn();

        ARegion *r = helper.get_region(0, 0, 0);
        auto [hall, mayor] = setup_hall_with_mayor(helper, r);
        expect(mayor != nullptr) << "mayor must exist";

        helper.create_monster(r, I_WOLF, 3);
        helper.run_generate_quests_for_mayor(r, mayor);
        expect(count_mayor_quests(mayor->num) >= 1) << "quest created";

        Faction *fac = helper.create_faction("Observer");
        Unit *obs = helper.create_unit(fac, r);

        helper.run_update_quest_awareness();

        bool has_awareness = false;
        for (const auto& q : quests) {
            if (q->scope == Quest::SCOPE_LOCAL &&
                fac->known_local_quests.count(q->num)) {
                has_awareness = true;
                break;
            }
        }
        expect(has_awareness) << "faction in region must gain quest awareness";
        (void)obs;
    };

    // -----------------------------------------------------------------------
    // Test 7: Awareness not gained for faction outside region
    // -----------------------------------------------------------------------
    "faction not in region does not gain awareness"_test = [] {
        UnitTestHelper helper;
        helper.initialize_game();
        helper.setup_turn();

        ARegion *r     = helper.get_region(0, 0, 0);
        ARegion *other = helper.get_region(0, 2, 0);
        auto [hall, mayor] = setup_hall_with_mayor(helper, r);
        expect(mayor != nullptr) << "mayor must exist";

        helper.create_monster(r, I_WOLF, 3);
        helper.run_generate_quests_for_mayor(r, mayor);

        Faction *fac = helper.create_faction("Far Away");
        // SetupFaction puts a starting unit in regions.front() == r — kill it
        // so fac has NO unit in the quest's issuer region.
        Unit *start = helper.get_first_unit(fac);
        if (start) start->SetMen(I_LEADERS, 0);
        helper.create_unit(fac, other); // only unit: in a different region

        helper.run_update_quest_awareness();

        bool has_awareness = false;
        for (const auto& q : quests)
            if (fac->known_local_quests.count(q->num)) { has_awareness = true; break; }

        expect(!has_awareness) << "faction outside region must NOT gain awareness";
    };

    // -----------------------------------------------------------------------
    // Test 8: Mayor death erases LOCAL quests and cleans awareness
    // -----------------------------------------------------------------------
    "mayor death erases quests and purges awareness"_test = [] {
        UnitTestHelper helper;
        helper.initialize_game();
        helper.setup_turn();

        ARegion *r = helper.get_region(0, 0, 0);
        auto [hall, mayor] = setup_hall_with_mayor(helper, r);
        expect(mayor != nullptr) << "mayor must exist";

        helper.create_monster(r, I_WOLF, 3);
        helper.run_generate_quests_for_mayor(r, mayor);
        expect(count_mayor_quests(mayor->num) >= 1) << "quests created";

        // Give a faction awareness.
        Faction *fac = helper.create_faction("Witness");
        helper.create_unit(fac, r);
        helper.run_update_quest_awareness();

        // Kill the mayor the way a battle does: his men drop to zero and
        // DeleteEmptyUnits takes the unit out of the region long before the
        // end-of-turn sweep runs.
        int mayor_num = mayor->num;
        mayor->SetMen(I_LEADERS, 0);
        helper.run_delete_empty_units();
        helper.run_expire_local_quests();

        expect(count_mayor_quests(mayor_num) == 0)
            << "all mayor quests must be erased on death";

        // Awareness must be cleaned from faction.
        bool still_aware = false;
        for (int qnum : fac->known_local_quests) {
            // Check if this quest still exists globally.
            for (const auto& q : quests)
                if (q->num == qnum) { still_aware = true; break; }
        }
        expect(!still_aware)
            << "faction awareness must be purged for erased quests";
    };

    // -----------------------------------------------------------------------
    // Test 8b: a quest completed in the turn its mayor died is still paid.
    //
    // The sweep runs at the end of the turn, after every player action: the
    // builder's completion (and the debt it records) happens first, and the
    // debt is untouched by the sweep. Quests nobody completed are erased.
    // -----------------------------------------------------------------------
    "quest completed in the turn the mayor died keeps its debt"_test = [] {
        UnitTestHelper helper;
        helper.initialize_game();
        helper.setup_turn();

        ARegion *r = helper.get_region(0, 0, 0);
        auto [hall, mayor] = setup_hall_with_mayor(helper, r);
        expect(mayor != nullptr) << "mayor must exist";
        const int mayor_num = mayor->num;

        make_issued_road_quest(7001, mayor_num, r, O_ROADSE);   // will be completed
        make_issued_road_quest(7002, mayor_num, r, O_ROADNE);   // will not

        Faction *fac = helper.create_faction("Builders");
        Unit *builder = helper.create_unit(fac, r);

        // Combat phase: the mayor dies and his unit leaves the region.
        mayor->SetMen(I_LEADERS, 0);
        helper.run_delete_empty_units();

        // Month phase: the builder finishes the road after the mayor is dead.
        string rewards;
        int done = quests.check_road_quest(r, O_ROADSE, builder, &rewards, helper.get_regions());
        expect(done == 1) << "a dead mayor must not stop the quest from completing";
        expect(fac->quest_debts.count(r->num) > 0) << "debt must be recorded";
        expect(fac->quest_debts.at(r->num) == 1) << "debt owes the quest's token";

        // End of turn: the sweep removes what is left, and only that.
        helper.run_expire_local_quests();
        expect(count_mayor_quests(mayor_num) == 0)
            << "the unfinished quest of the dead mayor must be erased";
        expect(fac->quest_debts.count(r->num) > 0 && fac->quest_debts.at(r->num) == 1)
            << "the sweep must not touch faction debts";
        expect(builder->items.GetNum(I_BOUNTY) == 1) << "the builder keeps the token";
    };

    // -----------------------------------------------------------------------
    // Test 8c: the sweep drops only the dead mayor's quests.
    //
    // A living mayor outside the Town Hall (he stands in the dummy object) is a
    // mayor all the same; a replacement is a new unit and inherits nothing.
    // -----------------------------------------------------------------------
    "sweep spares a living mayor and drops his dead predecessor's quests"_test = [] {
        UnitTestHelper helper;
        helper.initialize_game();
        helper.setup_turn();

        ARegion *r = helper.get_region(0, 0, 0);
        auto [hall, old_mayor] = setup_hall_with_mayor(helper, r);
        expect(old_mayor != nullptr) << "mayor must exist";
        const int old_num = old_mayor->num;

        // Replacement mayor in the dummy object (no empty hall to move into).
        old_mayor->SetMen(I_LEADERS, 0);
        helper.run_delete_empty_units();
        helper.spawn_mayor(r);
        Unit *new_mayor = nullptr;
        for (const auto o : r->objects)
            for (const auto u : o->units)
                if (u->type == U_MAYOR && u->GetMen() > 0) new_mayor = u;
        expect(new_mayor != nullptr) << "replacement mayor must exist";
        if (!new_mayor) return;
        expect(new_mayor->num != old_num) << "replacement is a new unit";

        make_issued_road_quest(7101, old_num, r, O_ROADSE);
        make_issued_road_quest(7102, new_mayor->num, r, O_ROADNE);

        helper.run_expire_local_quests();

        expect(count_mayor_quests(old_num) == 0)
            << "the predecessor's quest must be erased";
        expect(count_mayor_quests(new_mayor->num) == 1)
            << "the living mayor's quest must stay, wherever he stands";
    };

    // -----------------------------------------------------------------------
    // Test 9: ComputeMayorDomain includes city region
    // -----------------------------------------------------------------------
    "ComputeMayorDomain always includes city region"_test = [] {
        UnitTestHelper helper;
        helper.initialize_game();
        helper.setup_turn();

        ARegion *r = helper.get_region(0, 0, 0);
        auto domain = helper.compute_mayor_domain(r);

        expect(domain.count(r->num) > 0u)
            << "domain must include the city's own region";
        expect(!domain.empty()) << "domain must not be empty";
    };

    // -----------------------------------------------------------------------
    // Test 10: each subtype gets its approved TTL (hunt 6, ordinary lair 9,
    // simple builds 6). Several passes because one pass may fill only one
    // combat slot.
    // -----------------------------------------------------------------------
    "expires_turn follows the subtype TTL"_test = [] {
        UnitTestHelper helper;
        helper.initialize_game();
        helper.setup_turn();

        ARegion *r = helper.get_region(0, 0, 0);
        auto [hall, mayor] = make_mayor_site(helper, r, TIER_VILLAGE);
        expect(mayor != nullptr) << "mayor must exist";
        if (!mayor) return;

        helper.create_monster(r, I_WOLF, 3);          // LOCAL_HUNT candidate
        add_lair_with_monster(helper, r, I_WOLF);     // ordinary LOCAL_LAIR_CLEAR

        bool saw_hunt = false, saw_lair = false;
        for (int pass = 0; pass < 4; ++pass) {
            helper.run_generate_quests_for_mayor(r, mayor);
            for (const auto& q : quests) {
                if (q->scope != Quest::SCOPE_LOCAL || q->issuer_unit != mayor->num) continue;
                if (q->subtype == Quest::LOCAL_HUNT) saw_hunt = true;
                if (q->subtype == Quest::LOCAL_LAIR_CLEAR && q->building >= 0) saw_lair = true;

                int ttl = plain_ttl(*q);
                if (ttl < 0) continue;  // dungeon quests are checked in the tier suite
                expect(q->expires_turn == q->created_turn + ttl)
                    << "subtype " << q->subtype << " must use its approved TTL";
            }
        }
        expect(saw_hunt) << "a hunt bounty must appear";
        expect(saw_lair) << "an ordinary lair bounty must appear";
    };

    // -----------------------------------------------------------------------
    // Test 11: only an invested mayor speaks for the town.
    //
    // CreateMayor seats him bare and AdjustCityMon hands over the cornucopia a
    // turn later (covered by the Mayor Town Hall suite), so a mayor who has just
    // replaced a killed predecessor holds no authority for one turn.
    // -----------------------------------------------------------------------
    "a mayor without his seal of office issues no quests"_test = [] {
        UnitTestHelper helper;
        helper.initialize_game();
        helper.setup_turn();

        ARegion *r = helper.get_region(0, 0, 0);
        helper.create_building(r, nullptr, O_TOWN_HALL);
        Object *hall = find_town_hall(r);
        if (hall) hall->incomplete = 0;
        helper.spawn_mayor(r, hall);

        Unit *mayor = find_mayor_in_hall(r);
        expect(mayor != nullptr) << "mayor must exist";
        if (!mayor) return;
        expect(mayor->items.GetNum(I_CORNUCOPIA) == 0_i) << "a fresh mayor is seated bare";

        // A candidate is available, so silence can only come from the gate.
        helper.create_monster(r, I_WOLF, 5);

        helper.run_generate_quests_for_mayor(r, mayor);
        expect(count_mayor_quests(mayor->num) == 0_i)
            << "an uninvested mayor must issue nothing";

        // Investiture opens the office.
        mayor->items.SetNum(I_CORNUCOPIA, 1);
        helper.run_generate_quests_for_mayor(r, mayor);
        expect(count_mayor_quests(mayor->num) > 0_i)
            << "once invested, the mayor issues quests again";
    };

    // =======================================================================
    // Stage 4 — starter Town Hall construction quest
    // =======================================================================

    // -----------------------------------------------------------------------
    "outdoor mayor issues one indefinite quest visible to settlers"_test = [] {
        StarterSettlement town;
        auto& [helper, settlers, r, mayor] = town;
        expect(r->town != nullptr && mayor != nullptr);
        if (!r->town || !mayor) return;
        mayor->items.SetNum(I_CORNUCOPIA, 0);
        town.generate();
        auto q = town.starter();
        expect(q != nullptr);
        if (!q) return;
        expect(q->tokens == quest_gen().town_hall_tokens) << "starter quest pays the configured reward";
        expect(q->expires_turn == 0_i) << "starter quest is indefinite";
        expect(q->issuer_unit == mayor->num) << "issuer is the outdoor mayor";
        expect(q->issuer_region == r->num) << "issuer region is the settlement";
        expect(q->regionnum == r->num) << "hall must be built in the settlement";
        expect(q->building == O_TOWN_HALL) << "target building is the Town Hall";
        expect(q->regionname == r->town->name) << "regionname stores the settlement";
        expect(q->created_turn == helper.turn_number());

        town.generate();
        expect(quests.size() == 1_ul);
        expect(town.starter() == q) << "repeat generation must keep the original offer";
        expect(settlers->known_local_quests.count(q->num) == 0_ul);
        helper.run_update_quest_awareness();
        expect(settlers->known_local_quests.count(q->num) == 1_ul);
    };

    "indoor mayor or unfinished hall prevents a new offer"_test = [] {
        StarterSettlement town;
        auto& [helper, settlers, r, mayor] = town;
        expect(mayor != nullptr);
        if (!mayor) return;
        helper.create_building(r, mayor, O_INN);
        town.generate();
        expect(quests.size() == 0_ul) << "mayor is inside the inn";

        mayor->MoveUnit(r->GetDummy());
        helper.create_building(r, nullptr, O_TOWN_HALL);
        Object *hall = find_town_hall(r);
        expect(hall != nullptr);
        if (!hall) return;
        hall->incomplete = 1;
        town.generate();
        expect(quests.size() == 0_ul) << "construction already started";
    };

    "mayor death erases the starter Town Hall quest"_test = [] {
        StarterSettlement town;
        town.generate();
        expect(town.starter() != nullptr);
        if (!town.mayor) return;
        town.mayor->SetMen(I_LEADERS, 0);
        town.helper.run_delete_empty_units();
        town.helper.run_expire_local_quests();
        expect(quests.size() == 0_ul);
    };

    "starter Town Hall quest survives save/load"_test = [] {
        StarterSettlement town;
        town.generate();
        auto original = town.starter();
        expect(original != nullptr);
        if (!original) return;
        stringstream ss;
        quests.write_quests(ss);
        quests = QuestList{};
        quests.read_quests(ss, CURRENT_ATL_VER);
        auto loaded = town.starter();
        expect(loaded != nullptr);
        if (!loaded) return;
        expect(loaded->num == original->num);
        expect(loaded->tokens == quest_gen().town_hall_tokens);
        expect(loaded->expires_turn == 0_i);
        expect(loaded->issuer_unit == original->issuer_unit);
        expect(loaded->regionnum == town.region->num);
        expect(loaded->building == O_TOWN_HALL);
        expect(loaded->regionname == original->regionname);
    };

    "full hall lifecycle pays once and reopens the starter quest after demolition"_test = [] {
        StarterSettlement town;
        auto& helper = town.helper;
        ARegion *r = town.region;
        town.generate();
        auto first = town.starter();
        expect(first != nullptr);
        if (!first) return;

        Faction *builder_fac = helper.create_faction("Builders");
        Unit *builder = helper.create_unit(builder_fac, r);
        helper.create_building(r, builder, O_TOWN_HALL);
        Object *hall = builder->object;
        expect(hall != nullptr) << "hall must be created";
        if (!hall) return;
        hall->incomplete = 1;
        helper.run_expire_local_quests();
        town.generate();
        expect(quests.size() == 1_ul);
        expect(town.starter() == first) << "construction must preserve the original offer";
        expect(builder_fac->known_local_quests.count(first->num) == 0_ul);
        builder->items.SetNum(I_WOOD, 30);
        helper.set_skill_level(builder, S_BUILDING, 3);

        stringstream ss;
        ss << "#atlantis " << builder_fac->num << " \"mypassword\"\n";
        ss << "unit " << builder->num << "\n";
        ss << "build\n";
        helper.parse_orders(builder_fac->num, ss, nullptr);
        helper.run_month_orders();

        expect(hall->incomplete <= 0) << "the hall must be complete";
        expect(builder->items.GetNum(I_BOUNTY) == quest_gen().town_hall_tokens)
            << "completion pays the builder";
        expect(quests.size() == 0_ul);
        expect(builder_fac->quest_debts[r->num] == quest_gen().town_hall_tokens);
        int notices = 0;
        for (const auto& event : builder_fac->events)
            if (event.category == "quest" && event.message.find("Town Hall quest") != string::npos)
                ++notices;
        expect(notices == 1_i);
        town.generate();
        expect(quests.size() == 0_ul) << "a standing hall blocks another offer";

        // Destroy the final structure point through the regular order handler.
        expect(hall->GetOwner() == builder) << "the builder must own the hall";
        hall->incomplete = ObjectDefs[O_TOWN_HALL].cost - 1;  // one point left
        builder->destroy = 1;
        helper.run_destroy();

        bool hall_still_exists = false;
        for (const auto o : r->objects)
            if (o->type == O_TOWN_HALL) hall_still_exists = true;
        expect(!hall_still_exists) << "DESTROY must remove the hall";

        town.generate();
        auto second = town.starter();
        expect(second && second->num != first->num);
        expect(builder->items.GetNum(I_BOUNTY) == quest_gen().town_hall_tokens);
    };

    "starter quest does not consume the regular mayor budget"_test = [] {
        StarterSettlement town;
        town.generate();
        auto starter = town.starter();
        expect(starter != nullptr);
        if (!town.mayor || !starter) return;

        // Put the issuer in office with the starter still on the list. If the
        // starter counted against the ordinary board the mayor would have no
        // free slot left; it must not, so a regular quest is still issued.
        town.helper.create_building(town.region, town.mayor, O_TOWN_HALL);
        town.mayor->items.SetNum(I_CORNUCOPIA, 1);
        town.helper.create_monster(town.region, I_WOLF, 5);
        town.helper.run_generate_quests_for_mayor(town.region, town.mayor);

        int regular = 0;
        for (const auto& q : quests) {
            if (q->scope != Quest::SCOPE_LOCAL || q->issuer_unit != town.mayor->num) continue;
            if (q->subtype == Quest::LOCAL_BUILD_TOWN_HALL) continue;
            ++regular;
        }
        expect(regular >= 1) << "the starter quest must not occupy an ordinary slot";
        expect(town.starter() == starter) << "the starter quest stays active alongside the board";
    };
};

// ===========================================================================
// Tier-based generation regression suite (approved 2026-12-13)
//
// Numbers are the contract: active caps 4/6/8, per-turn quotas 2/2/3,
// combat hard halves 2/3/4, dungeon subsets 1/2/3, soft infrastructure quotas
// 1/1/2, TTLs hunt 6 / ordinary lair 9 / simple builds 6 / dungeon 12 cut to
// the turns left before the entrance closes.
// The caps sit two slots below the designed 6/8/10 because Economy (1/2/2) and
// Missions (0) have no implemented candidates: the redistribution tests watch
// their unused slots flow into infrastructure.
// ===========================================================================
namespace {

struct PassStats {
    int new_total   = 0;
    int new_combat  = 0;
    int new_dungeon = 0;
    int new_infra   = 0;
    int total       = 0;
    int combat      = 0;
    int infra       = 0;
};

// Adds wolves (if any) and runs one generation pass for the mayor.
PassStats generate_one_pass(UnitTestHelper& helper, ARegion *city, Unit *mayor, int wolves) {
    if (wolves > 0) give_wolves(helper, city, wolves);
    set<int> before = quest_numbers();
    helper.run_generate_quests_for_mayor(city, mayor);

    PassStats s;
    for (const auto& q : quests) {
        if (q->scope != Quest::SCOPE_LOCAL || q->issuer_unit != mayor->num) continue;
        bool is_new = before.count(q->num) == 0;
        ++s.total;
        if (is_new) ++s.new_total;
        if (is_combat_quest(*q)) {
            ++s.combat;
            if (is_new) ++s.new_combat;
        }
        if (is_new && is_dungeon_quest(*q)) ++s.new_dungeon;
        if (is_infra_quest(*q)) {
            ++s.infra;
            if (is_new) ++s.new_infra;
        }
    }
    return s;
}

struct FirstPass { bool ok = false; PassStats stats; };

FirstPass run_first_pass(int tier) {
    FirstPass out;
    UnitTestHelper helper;
    helper.initialize_game();
    helper.setup_turn();
    ARegion *city = helper.get_region(0, 0, 0);
    auto [hall, mayor] = make_mayor_site(helper, city, tier);
    if (!mayor) return out;
    out.stats = generate_one_pass(helper, city, mayor, 40);
    out.ok = true;
    return out;
}

struct BoardState { bool ok = false; int active = 0; int combat = 0; int infra = 0; };

// Fills an empty board with both combat and infrastructure candidates. The
// approved design fills 4/6/8 slots in two or three turns, so three passes
// are enough and the tests assert the cap is reached that quickly.
BoardState run_fill(int tier, int passes = 3) {
    BoardState out;
    UnitTestHelper helper;
    helper.initialize_game();
    helper.setup_turn();
    ARegion *city = helper.get_region(0, 0, 0);
    auto [hall, mayor] = make_mayor_site(helper, city, tier);
    if (!mayor) return out;
    for (int pass = 0; pass < passes; ++pass)
        generate_one_pass(helper, city, mayor, 12);
    out.active = count_local_quests(mayor->num);
    out.combat = count_local_quests(mayor->num, is_combat_quest);
    out.infra  = count_local_quests(mayor->num, is_infra_quest);
    out.ok = true;
    return out;
}

// Active ordinary quests after each pass on a fresh empty board with plenty of
// supplies. Four passes are enough to observe the fill time and the stop.
vector<int> fill_pass_totals(int tier, int passes = 4) {
    vector<int> totals;
    UnitTestHelper helper;
    helper.initialize_game();
    helper.setup_turn();
    ARegion *city = helper.get_region(0, 0, 0);
    auto [hall, mayor] = make_mayor_site(helper, city, tier);
    if (!mayor) return totals;
    for (int pass = 0; pass < passes; ++pass) {
        generate_one_pass(helper, city, mayor, 12);
        totals.push_back(count_local_quests(mayor->num));
    }
    return totals;
}

// Only combat candidates: every surface region already has a tower and an inn
// and the sole settlement is too close for a road quest.
BoardState run_combat_only(int tier, int passes = 6) {
    BoardState out;
    UnitTestHelper helper;
    helper.initialize_game();
    helper.setup_turn();
    ARegion *city = helper.get_region(0, 0, 0);
    auto [hall, mayor] = make_mayor_site(helper, city, tier);
    if (!mayor) return out;
    for (ARegion *r : test_surface_regions(helper)) block_infrastructure(helper, r);
    for (int pass = 0; pass < passes; ++pass)
        generate_one_pass(helper, city, mayor, 12);
    out.active = count_local_quests(mayor->num);
    out.combat = count_local_quests(mayor->num, is_combat_quest);
    out.infra  = count_local_quests(mayor->num, is_infra_quest);
    out.ok = true;
    return out;
}

struct DungeonCapState {
    bool ok = false;
    int max_dungeons = 0;
    int max_delta    = 0;
    int max_combat   = 0;
};

// Four eligible dungeons, no other candidates. Each seed starts from an empty
// board so the dungeon subset cap and the one-new-dungeon-per-turn limit can
// both be observed. Sweeping seeds keeps the 25% combat draw from deciding the
// test outcome on a single deterministic stream.
DungeonCapState run_dungeon_cap(int tier, int seeds = 12, int passes = 12) {
    DungeonCapState out;
    UnitTestHelper helper;
    helper.initialize_game();
    helper.setup_turn();
    ARegion *city = helper.get_region(0, 0, 0);
    auto [hall, mayor] = make_mayor_site(helper, city, tier);
    if (!mayor) return out;

    vector<ARegion*> regs = test_surface_regions(helper);
    for (ARegion *r : regs) block_infrastructure(helper, r);

    ARegion *room = helper.get_region(0, 0, 1);
    const DungeonType types[4] = {
        DungeonType::DUNGEON_KOBOLD_WARRENS,
        DungeonType::DUNGEON_SKELETON_RUINS,
        DungeonType::DUNGEON_DEMON_PIT,
        DungeonType::DUNGEON_DRAGON_LAIR,
    };
    for (int i = 0; i < 4; ++i) {
        add_dungeon_entrance(regs[i], 700 + i);
        helper.inject_dungeon(make_test_dungeon(types[i], regs[i], room, 700 + i,
                                                helper.turn_number()));
        spawn_boss(helper, room, types[i]);
    }

    for (int seed = 0; seed < seeds; ++seed) {
        quests = QuestList{};
        rng::seed_random(seed);
        for (int pass = 0; pass < passes; ++pass) {
            int before = count_dungeon_quests(mayor->num);
            helper.run_generate_quests_for_mayor(city, mayor);
            int after = count_dungeon_quests(mayor->num);
            if (after - before > out.max_delta) out.max_delta = after - before;
            if (after > out.max_dungeons) out.max_dungeons = after;
            int combat = count_local_quests(mayor->num, is_combat_quest);
            if (combat > out.max_combat) out.max_combat = combat;
        }
    }
    out.ok = true;
    return out;
}

struct DungeonChanceState {
    bool ok = false;
    int zero = 0;
    int one  = 0;
    int over_one = 0;
};

// One eligible dungeon and no other combat candidate: the bounty must be drawn
// probabilistically, never forced. Both outcomes must appear across the sweep.
DungeonChanceState run_dungeon_chance(int seeds = 32) {
    DungeonChanceState out;
    UnitTestHelper helper;
    helper.initialize_game();
    helper.setup_turn();
    ARegion *city = helper.get_region(0, 0, 0);
    auto [hall, mayor] = make_mayor_site(helper, city, TIER_VILLAGE);
    if (!mayor) return out;

    for (ARegion *r : test_surface_regions(helper)) block_infrastructure(helper, r);
    ARegion *surf = helper.get_region(1, 3, 0);
    ARegion *room = helper.get_region(0, 0, 1);
    add_dungeon_entrance(surf, 901);
    helper.inject_dungeon(make_test_dungeon(DungeonType::DUNGEON_KOBOLD_WARRENS, surf, room,
                                            901, helper.turn_number()));
    spawn_boss(helper, room, DungeonType::DUNGEON_KOBOLD_WARRENS);

    for (int seed = 0; seed < seeds; ++seed) {
        quests = QuestList{};
        rng::seed_random(seed);
        helper.run_generate_quests_for_mayor(city, mayor);
        int d = count_dungeon_quests(mayor->num);
        if (d == 0) ++out.zero;
        else if (d == 1) ++out.one;
        else ++out.over_one;
    }
    out.ok = true;
    return out;
}

struct DungeonProbe {
    bool ok    = false;
    bool found = false;
    int created = 0;
    int expires = 0;
};

// One dungeon whose entrance closes `turns_to_close` turns from now.
DungeonProbe probe_dungeon(int turns_to_close, int seeds = 64) {
    DungeonProbe out;
    UnitTestHelper helper;
    helper.initialize_game();
    helper.setup_turn();
    ARegion *city = helper.get_region(0, 0, 0);
    auto [hall, mayor] = make_mayor_site(helper, city, TIER_VILLAGE);
    if (!mayor) return out;

    for (ARegion *r : test_surface_regions(helper)) block_infrastructure(helper, r);
    ARegion *surf = helper.get_region(1, 3, 0);
    ARegion *room = helper.get_region(0, 0, 1);
    add_dungeon_entrance(surf, 902);
    const DungeonType type = DungeonType::DUNGEON_KOBOLD_WARRENS;
    const int lifetime = DungeonTypeDefs[static_cast<int>(type)].max_lifetime_turns;
    int spawn_turn = helper.turn_number() + turns_to_close - lifetime;
    helper.inject_dungeon(make_test_dungeon(type, surf, room, 902, spawn_turn));
    spawn_boss(helper, room, type);

    for (int seed = 0; seed < seeds && !out.found; ++seed) {
        quests = QuestList{};
        rng::seed_random(seed);
        helper.run_generate_quests_for_mayor(city, mayor);
        for (const auto& q : quests) {
            if (q->scope != Quest::SCOPE_LOCAL || !is_dungeon_quest(*q)) continue;
            out.found   = true;
            out.created = q->created_turn;
            out.expires = q->expires_turn;
            break;
        }
    }
    out.ok = true;
    return out;
}

// Finds the quest (if any) that targets `unit_num` and returns its issuer.
int issuer_of_target(int unit_num) {
    for (const auto& q : quests)
        if (q->target == unit_num) return q->issuer_unit;
    return -1;
}

} // anonymous namespace

ut::suite<"QuestGenerationTiers"> quest_generation_tiers_suite = [] {
    using namespace ut;

    // -----------------------------------------------------------------------
    // The tier table itself: categories partition the active cap, combat is
    // exactly half of it, and the domain grows with the settlement tier.
    // -----------------------------------------------------------------------
    "tier rules partition the board and the domain shape"_test = [] {
        const QuestGenerationRules& gen = quest_gen();
        expect(gen.start_depth == 2) << "every tier starts its domain at radius 2";
        for (int t = 0; t < 3; ++t) {
            const QuestTierRules& r = gen.tier[t];
            expect(r.combat_cap == r.active_cap / 2)
                << "combat is hard-capped at half the active cap";
            expect(r.combat_cap + r.infra_cap + r.economy_cap + r.missions_cap
                   == r.active_cap)
                << "the soft quotas partition the active cap";
            expect(r.dungeon_cap <= r.combat_cap);
            expect(r.new_per_turn <= r.active_cap);
            if (t > 0) {
                const QuestTierRules& prev = gen.tier[t - 1];
                expect(r.active_cap > prev.active_cap);
                expect(r.domain_min_land > prev.domain_min_land);
                expect(r.domain_max_depth > prev.domain_max_depth);
                expect(r.domain_water_limit > prev.domain_water_limit);
            }
        }
    };

    // -----------------------------------------------------------------------
    // Mayor domain: whole named province, same level. The per-tier land and
    // depth limits are exercised on the synthetic map in
    // QuestGenerationRegionMaps below.
    // -----------------------------------------------------------------------
    "domain covers the whole named province on one level"_test = [] {
        UnitTestHelper helper;
        helper.initialize_game();
        helper.setup_turn();

        ARegion *city = helper.get_region(0, 0, 0);
        set_town_tier(city, TIER_CITY);
        auto domain = helper.compute_mayor_domain(city);

        for (ARegion *r : test_surface_regions(helper))
            expect(domain.count(r->num) == 1u)
                << "every hex of the shared province belongs to the domain";
        ARegion *under = helper.get_region(0, 0, 1);
        expect(domain.count(under->num) == 0u) << "the domain never crosses map levels";
    };

    // -----------------------------------------------------------------------
    // Per-turn quota and the two-round composition rule.
    // -----------------------------------------------------------------------
    "village first pass adds 2, at most 2 per category"_test = [] {
        auto out = run_first_pass(TIER_VILLAGE);
        expect(out.ok);
        if (!out.ok) return;
        expect(out.stats.new_total == tier_rules(TIER_VILLAGE).new_per_turn)
            << "empty village board fills its per-turn quota";
        expect(out.stats.new_combat <= 2) << "second round may add at most one more per category";
        expect(out.stats.new_infra <= 2)  << "second round may add at most one more per category";
        expect(out.stats.new_combat >= 1 && out.stats.new_infra >= 1)
            << "the first round visits every available category";
    };

    "town first pass adds 2, at most 2 per category"_test = [] {
        auto out = run_first_pass(TIER_TOWN);
        expect(out.ok);
        if (!out.ok) return;
        expect(out.stats.new_total == tier_rules(TIER_TOWN).new_per_turn);
        expect(out.stats.new_combat <= 2);
        expect(out.stats.new_infra <= 2);
        expect(out.stats.new_combat >= 1 && out.stats.new_infra >= 1);
    };

    "city first pass adds 3, at most 2 per category"_test = [] {
        auto out = run_first_pass(TIER_CITY);
        expect(out.ok);
        if (!out.ok) return;
        expect(out.stats.new_total == tier_rules(TIER_CITY).new_per_turn);
        expect(out.stats.new_combat <= 2);
        expect(out.stats.new_infra <= 2);
        expect(out.stats.new_combat >= 1 && out.stats.new_infra >= 1);
    };

    // -----------------------------------------------------------------------
    // Active caps and redistribution of the unimplemented economy / missions
    // slots into infrastructure.
    // -----------------------------------------------------------------------
    "village board fills to 4 and infrastructure absorbs unused slots"_test = [] {
        auto out = run_fill(TIER_VILLAGE);
        expect(out.ok);
        if (!out.ok) return;
        expect(out.active == tier_rules(TIER_VILLAGE).active_cap);
        expect(out.combat <= tier_rules(TIER_VILLAGE).combat_cap);
        expect(out.infra > tier_rules(TIER_VILLAGE).infra_cap)
            << "unused economy/missions slots must flow to infrastructure";
    };

    "town board fills to 6 and infrastructure absorbs unused slots"_test = [] {
        auto out = run_fill(TIER_TOWN);
        expect(out.ok);
        if (!out.ok) return;
        expect(out.active == tier_rules(TIER_TOWN).active_cap);
        expect(out.combat <= tier_rules(TIER_TOWN).combat_cap);
        expect(out.infra > tier_rules(TIER_TOWN).infra_cap);
    };

    "city board fills to 8 and infrastructure absorbs unused slots"_test = [] {
        auto out = run_fill(TIER_CITY);
        expect(out.ok);
        if (!out.ok) return;
        expect(out.active == tier_rules(TIER_CITY).active_cap);
        expect(out.combat <= tier_rules(TIER_CITY).combat_cap);
        expect(out.infra > tier_rules(TIER_CITY).infra_cap);
    };

    // -----------------------------------------------------------------------
    // Combat (hunt + ordinary lair + dungeon) hard maximum = half the board.
    // -----------------------------------------------------------------------
    "village combat is hard-capped at 2"_test = [] {
        auto out = run_combat_only(TIER_VILLAGE);
        expect(out.ok);
        if (!out.ok) return;
        expect(out.combat == tier_rules(TIER_VILLAGE).combat_cap);
        expect(out.infra == 0) << "no infrastructure candidate was available";
    };

    "town combat is hard-capped at 3"_test = [] {
        auto out = run_combat_only(TIER_TOWN);
        expect(out.ok);
        if (!out.ok) return;
        expect(out.combat == tier_rules(TIER_TOWN).combat_cap);
        expect(out.infra == 0);
    };

    "city combat is hard-capped at 4"_test = [] {
        auto out = run_combat_only(TIER_CITY);
        expect(out.ok);
        if (!out.ok) return;
        expect(out.combat == tier_rules(TIER_CITY).combat_cap);
        expect(out.infra == 0);
    };

    // -----------------------------------------------------------------------
    // Simple builds use a 6-turn TTL (roads keep their separate route logic;
    // the tiny map cannot generate a real road candidate).
    // -----------------------------------------------------------------------
    "simple builds use a 6-turn TTL"_test = [] {
        UnitTestHelper helper;
        helper.initialize_game();
        helper.setup_turn();
        ARegion *city = helper.get_region(0, 0, 0);
        auto [hall, mayor] = make_mayor_site(helper, city, TIER_VILLAGE);
        expect(mayor != nullptr);
        if (!mayor) return;

        bool saw_build = false;
        for (int pass = 0; pass < 3; ++pass) {
            helper.run_generate_quests_for_mayor(city, mayor);
            for (const auto& q : quests) {
                if (q->scope != Quest::SCOPE_LOCAL || q->issuer_unit != mayor->num) continue;
                if (!is_infra_quest(*q)) continue;
                saw_build = true;
                expect(q->expires_turn == q->created_turn + quest_gen().build_ttl);
            }
        }
        expect(saw_build) << "an infrastructure bounty must appear";
    };

    // -----------------------------------------------------------------------
    // Tier changes preserve active quests and their expiry, on both upgrade and
    // downgrade.
    // -----------------------------------------------------------------------
    "tier changes preserve active quests and expiry"_test = [] {
        UnitTestHelper helper;
        helper.initialize_game();
        helper.setup_turn();
        ARegion *city = helper.get_region(0, 0, 0);
        auto [hall, mayor] = make_mayor_site(helper, city, TIER_VILLAGE);
        expect(mayor != nullptr);
        if (!mayor) return;

        for (int pass = 0; pass < 6; ++pass) generate_one_pass(helper, city, mayor, 12);
        int before = count_local_quests(mayor->num);
        expect(before == tier_rules(TIER_VILLAGE).active_cap);
        map<int, int> expiry;
        for (const auto& q : quests)
            if (q->scope == Quest::SCOPE_LOCAL && q->issuer_unit == mayor->num)
                expiry[q->num] = q->expires_turn;

        // Upgrade village -> city: old quests stay, new ones appear.
        set_town_tier(city, TIER_CITY);
        PassStats up = generate_one_pass(helper, city, mayor, 12);
        expect(up.new_total > 0) << "an upgraded board has room for new quests";
        for (auto& [num, exp] : expiry) {
            int now = -1;
            bool found = false;
            for (const auto& q : quests)
                if (q->num == num) { found = true; now = q->expires_turn; }
            expect(found) << "upgrade must not drop an active quest";
            expect(now == exp) << "upgrade must not rewrite an active expiry";
        }
        int after_up = count_local_quests(mayor->num);
        expect(after_up == before + up.new_total);
        map<int, int> upgraded;
        for (const auto& q : quests)
            if (q->scope == Quest::SCOPE_LOCAL && q->issuer_unit == mayor->num)
                upgraded[q->num] = q->expires_turn;

        // Downgrade city -> village: the smaller board adds nothing but keeps
        // everything already active.
        set_town_tier(city, TIER_VILLAGE);
        PassStats down = generate_one_pass(helper, city, mayor, 12);
        expect(down.new_total == 0) << "a board above the smaller cap adds nothing";
        expect(count_local_quests(mayor->num) == after_up)
            << "downgrade must not erase active quests";
        for (auto& [num, exp] : upgraded) {
            int now = -1;
            bool found = false;
            for (const auto& q : quests)
                if (q->num == num) { found = true; now = q->expires_turn; }
            expect(found) << "downgrade must not drop an active quest";
            expect(now == exp) << "downgrade must not rewrite an active expiry";
        }
        helper.run_expire_local_quests();
        expect(count_local_quests(mayor->num) == after_up)
            << "the sweep must not trim quests above the smaller cap";
    };

    // -----------------------------------------------------------------------
    // Global pirate bounties never consume the ordinary board.
    // -----------------------------------------------------------------------
    "global bounties are outside the ordinary budget"_test = [] {
        UnitTestHelper helper;
        helper.initialize_game();
        helper.setup_turn();
        ARegion *city = helper.get_region(0, 0, 0);
        auto [hall, mayor] = make_mayor_site(helper, city, TIER_VILLAGE);
        expect(mayor != nullptr);
        if (!mayor) return;

        for (int i = 0; i < 12; ++i) {
            auto g = make_shared<Quest>();
            g->num = 9000 + i;
            g->scope = Quest::SCOPE_GLOBAL;
            g->subtype = Quest::GLOBAL_BOSS_HUNT;
            g->tokens = 6;
            g->issuer_unit = -1;
            g->issuer_region = -1;
            g->expires_turn = 0;
            g->target = -1;
            quests.push_back(g);
        }

        PassStats s = generate_one_pass(helper, city, mayor, 40);
        expect(s.new_total == tier_rules(TIER_VILLAGE).new_per_turn)
            << "globals must not reduce the local per-turn quota";
        expect(count_local_quests(mayor->num) == tier_rules(TIER_VILLAGE).new_per_turn);
        int globals = 0;
        for (const auto& q : quests) if (q->scope == Quest::SCOPE_GLOBAL) ++globals;
        expect(globals == 12) << "global bounties are untouched";
    };

    // -----------------------------------------------------------------------
    // Unique targets across mayors; closest eligible mayor wins regardless of
    // generation order.
    // -----------------------------------------------------------------------
    "a kill target goes to the closest eligible mayor only"_test = [] {
        UnitTestHelper helper;
        helper.initialize_game();
        helper.setup_turn();
        ARegion *a   = helper.get_region(0, 0, 0);  // two hops from the target
        ARegion *b   = helper.get_region(0, 2, 0);  // one hop from the target
        ARegion *far = helper.get_region(1, 3, 0);

        auto [hall_a, mayor_a] = make_mayor_site(helper, a, TIER_VILLAGE);
        auto [hall_b, mayor_b] = make_mayor_site(helper, b, TIER_VILLAGE);
        expect(mayor_a != nullptr && mayor_b != nullptr);
        if (!mayor_a || !mayor_b) return;

        helper.clear_domain_monsters(a);
        Unit *wolf = helper.create_monster(far, I_WOLF, 3);

        // Farther mayor first.
        helper.run_generate_quests_for_mayor(a, mayor_a);
        helper.run_generate_quests_for_mayor(b, mayor_b);
        expect(count_quests_targeting(wolf->num) == 1)
            << "a kill target may only be offered once";
        expect(issuer_of_target(wolf->num) == mayor_b->num)
            << "the closer mayor has priority";

        // Reverse the generation order: the outcome must not change.
        quests = QuestList{};
        helper.run_generate_quests_for_mayor(b, mayor_b);
        helper.run_generate_quests_for_mayor(a, mayor_a);
        expect(count_quests_targeting(wolf->num) == 1);
        expect(issuer_of_target(wolf->num) == mayor_b->num)
            << "closest-mayor priority is order independent";
    };

    "a tied target goes to the lower city region number in either order"_test = [] {
        UnitTestHelper helper;
        helper.initialize_game();
        helper.setup_turn();
        ARegion *a   = helper.get_region(0, 0, 0);  // lower region number
        ARegion *b   = helper.get_region(0, 2, 0);
        ARegion *mid = helper.get_region(1, 1, 0);  // one hop from both cities

        auto [hall_a, mayor_a] = make_mayor_site(helper, a, TIER_VILLAGE);
        auto [hall_b, mayor_b] = make_mayor_site(helper, b, TIER_VILLAGE);
        expect(mayor_a != nullptr && mayor_b != nullptr);
        if (!mayor_a || !mayor_b) return;

        helper.clear_domain_monsters(a);
        Unit *wolf = helper.create_monster(mid, I_WOLF, 3);

        helper.run_generate_quests_for_mayor(a, mayor_a);
        helper.run_generate_quests_for_mayor(b, mayor_b);
        expect(count_quests_targeting(wolf->num) == 1);
        expect(issuer_of_target(wolf->num) == mayor_a->num)
            << "distance ties go to the lower city region number";

        quests = QuestList{};
        helper.run_generate_quests_for_mayor(b, mayor_b);
        helper.run_generate_quests_for_mayor(a, mayor_a);
        expect(count_quests_targeting(wolf->num) == 1);
        expect(issuer_of_target(wolf->num) == mayor_a->num)
            << "the tie-break is order independent";
    };

    "an ineligible mayor does not block a target from its neighbour"_test = [] {
        UnitTestHelper helper;
        helper.initialize_game();
        helper.setup_turn();
        ARegion *a   = helper.get_region(0, 0, 0);
        ARegion *b   = helper.get_region(0, 2, 0);
        ARegion *mid = helper.get_region(1, 1, 0);

        auto [hall_a, mayor_a] = make_mayor_site(helper, a, TIER_VILLAGE);
        auto [hall_b, mayor_b] = make_mayor_site(helper, b, TIER_VILLAGE);
        expect(mayor_a != nullptr && mayor_b != nullptr);
        if (!mayor_a || !mayor_b) return;

        // Take the seal of office away: a is still a mayor but may not post.
        mayor_a->items.SetNum(I_CORNUCOPIA, 0);
        helper.clear_domain_monsters(a);
        Unit *wolf = helper.create_monster(mid, I_WOLF, 3);

        helper.run_generate_quests_for_all_mayors();
        expect(count_quests_targeting(wolf->num) == 1);
        expect(issuer_of_target(wolf->num) == mayor_b->num)
            << "an uninvested mayor must not reserve a contested target";
    };

    "the batch pass gives a contested target to the closer mayor"_test = [] {
        UnitTestHelper helper;
        helper.initialize_game();
        helper.setup_turn();
        ARegion *a   = helper.get_region(0, 0, 0);
        ARegion *b   = helper.get_region(0, 2, 0);
        ARegion *far = helper.get_region(1, 3, 0);

        auto [hall_a, mayor_a] = make_mayor_site(helper, a, TIER_VILLAGE);
        auto [hall_b, mayor_b] = make_mayor_site(helper, b, TIER_VILLAGE);
        expect(mayor_a != nullptr && mayor_b != nullptr);
        if (!mayor_a || !mayor_b) return;

        helper.clear_domain_monsters(a);
        Unit *wolf = helper.create_monster(far, I_WOLF, 3);

        helper.run_generate_quests_for_all_mayors();
        expect(count_quests_targeting(wolf->num) == 1)
            << "the batch pass must not duplicate a contested target";
        expect(issuer_of_target(wolf->num) == mayor_b->num)
            << "the closer mayor wins inside the single batch pass";
    };

    "a shared build target goes to the closest mayor and stays unique"_test = [] {
        UnitTestHelper helper;
        helper.initialize_game();
        helper.setup_turn();
        ARegion *a    = helper.get_region(0, 0, 0);  // two hops from the bare hex
        ARegion *b    = helper.get_region(0, 2, 0);  // one hop from the bare hex
        ARegion *mid  = helper.get_region(1, 1, 0);
        ARegion *bare = helper.get_region(1, 3, 0);

        auto [hall_a, mayor_a] = make_mayor_site(helper, a, TIER_VILLAGE);
        auto [hall_b, mayor_b] = make_mayor_site(helper, b, TIER_VILLAGE);
        expect(mayor_a != nullptr && mayor_b != nullptr);
        if (!mayor_a || !mayor_b) return;

        // Only `bare` offers infrastructure targets, and it offers just the
        // tower and inn: no production resource is left there to compete with.
        block_infrastructure(helper, a);
        block_infrastructure(helper, b);
        block_infrastructure(helper, mid);
        block_structure_candidates(helper, bare);
        helper.clear_domain_monsters(a);

        auto check_targets = [&]() {
            int far_side = 0, near_side = 0;
            set<pair<int, int>> keys;
            for (const auto& q : quests) {
                if (q->scope != Quest::SCOPE_LOCAL || !is_infra_quest(*q)) continue;
                expect(keys.insert({q->regionnum, q->building}).second)
                    << "a build target (region + type/direction) is unique across mayors";
                if (q->regionnum != bare->num) continue;
                if (q->issuer_unit == mayor_a->num) ++far_side;
                if (q->issuer_unit == mayor_b->num) ++near_side;
            }
            expect(far_side == 0) << "the farther mayor must not claim the shared target";
            expect(near_side >= 1) << "the closer mayor must receive the shared target";
        };

        helper.run_generate_quests_for_mayor(a, mayor_a);
        helper.run_generate_quests_for_mayor(b, mayor_b);
        check_targets();

        quests = QuestList{};
        helper.run_generate_quests_for_mayor(b, mayor_b);
        helper.run_generate_quests_for_mayor(a, mayor_a);
        check_targets();
    };

    "build targets are unique across two mayors"_test = [] {
        UnitTestHelper helper;
        helper.initialize_game();
        helper.setup_turn();
        ARegion *a = helper.get_region(0, 0, 0);
        ARegion *b = helper.get_region(0, 2, 0);

        auto [hall_a, mayor_a] = make_mayor_site(helper, a, TIER_VILLAGE);
        auto [hall_b, mayor_b] = make_mayor_site(helper, b, TIER_VILLAGE);
        expect(mayor_a != nullptr && mayor_b != nullptr);
        if (!mayor_a || !mayor_b) return;

        helper.clear_domain_monsters(a);
        helper.run_generate_quests_for_mayor(a, mayor_a);
        helper.run_generate_quests_for_mayor(b, mayor_b);

        set<pair<int, int>> keys;
        for (const auto& q : quests) {
            if (q->scope != Quest::SCOPE_LOCAL || !is_infra_quest(*q)) continue;
            expect(keys.insert({q->regionnum, q->building}).second)
                << "one physical build target may not carry two bounties";
        }
    };

    "a dungeon boss is targeted by one mayor only"_test = [] {
        UnitTestHelper helper;
        helper.initialize_game();
        helper.setup_turn();
        ARegion *a    = helper.get_region(0, 0, 0);
        ARegion *b    = helper.get_region(0, 2, 0);
        ARegion *surf = helper.get_region(1, 3, 0);
        ARegion *room = helper.get_region(0, 0, 1);

        auto [hall_a, mayor_a] = make_mayor_site(helper, a, TIER_VILLAGE);
        auto [hall_b, mayor_b] = make_mayor_site(helper, b, TIER_VILLAGE);
        expect(mayor_a != nullptr && mayor_b != nullptr);
        if (!mayor_a || !mayor_b) return;

        for (ARegion *r : test_surface_regions(helper)) block_infrastructure(helper, r);
        helper.clear_domain_monsters(a);
        add_dungeon_entrance(surf, 903);
        helper.inject_dungeon(make_test_dungeon(DungeonType::DUNGEON_KOBOLD_WARRENS, surf, room,
                                                903, helper.turn_number()));
        Unit *boss = spawn_boss(helper, room, DungeonType::DUNGEON_KOBOLD_WARRENS);

        bool found = false;
        for (int seed = 0; seed < 64 && !found; ++seed) {
            quests = QuestList{};
            rng::seed_random(seed);
            helper.run_generate_quests_for_mayor(a, mayor_a);
            helper.run_generate_quests_for_mayor(b, mayor_b);
            int targeting = count_quests_targeting(boss->num);
            if (targeting > 0) {
                found = true;
                expect(targeting == 1) << "a dungeon boss is one bounty, not two";
            }
        }
        expect(found) << "an eligible dungeon bounty must appear within the sweep";
    };

    // -----------------------------------------------------------------------
    // Dungeon subset: caps 1/2/3, at most one new per turn, probabilistic draw.
    // -----------------------------------------------------------------------
    "village dungeon subset is capped at 1"_test = [] {
        auto out = run_dungeon_cap(TIER_VILLAGE);
        expect(out.ok);
        if (!out.ok) return;
        expect(out.max_dungeons == tier_rules(TIER_VILLAGE).dungeon_cap)
            << "the sweep must exercise the cap";
        expect(out.max_delta <= 1) << "at most one new dungeon bounty per turn";
        expect(out.max_combat <= tier_rules(TIER_VILLAGE).combat_cap);
    };

    "town dungeon subset is capped at 2"_test = [] {
        auto out = run_dungeon_cap(TIER_TOWN);
        expect(out.ok);
        if (!out.ok) return;
        expect(out.max_dungeons == tier_rules(TIER_TOWN).dungeon_cap);
        expect(out.max_delta <= 1);
        expect(out.max_combat <= tier_rules(TIER_TOWN).combat_cap);
    };

    "city dungeon subset is capped at 3"_test = [] {
        auto out = run_dungeon_cap(TIER_CITY);
        expect(out.ok);
        if (!out.ok) return;
        expect(out.max_dungeons == tier_rules(TIER_CITY).dungeon_cap);
        expect(out.max_delta <= 1);
        expect(out.max_combat <= tier_rules(TIER_CITY).combat_cap);
    };

    "a dungeon bounty is drawn, not forced"_test = [] {
        auto out = run_dungeon_chance();
        expect(out.ok);
        if (!out.ok) return;
        expect(out.over_one == 0) << "at most one new dungeon bounty per turn";
        expect(out.zero > 0 && out.one > 0)
            << "a 25% combat draw must produce both hits and misses, never force a fill";
    };

    "a fresh dungeon bounty expires after 12 turns"_test = [] {
        auto out = probe_dungeon(12);
        expect(out.ok);
        if (!out.ok) return;
        expect(out.found) << "an eligible dungeon must be offered";
        expect(out.expires == out.created + quest_gen().dungeon_ttl)
            << "a dungeon with a full lifetime keeps the 12-turn ceiling";
    };

    "a dungeon with fewer than 6 turns left is not offered"_test = [] {
        auto out = probe_dungeon(5);
        expect(out.ok);
        if (!out.ok) return;
        expect(!out.found) << "the min-6 eligibility gate must block a short-lived dungeon";
    };

    "a dungeon with exactly 6 turns left is still offered"_test = [] {
        auto out = probe_dungeon(6);
        expect(out.ok);
        if (!out.ok) return;
        expect(out.found) << "the min-6 gate must admit a dungeon with exactly 6 turns left";
        expect(out.expires == out.created + 6)
            << "the bounty expires on the turn the entrance closes";
    };

    "a dungeon with 7 turns left is offered with a shortened TTL"_test = [] {
        auto out = probe_dungeon(7);
        expect(out.ok);
        if (!out.ok) return;
        expect(out.found) << "7 turns left clears the min-6 eligibility gate";
        expect(out.expires == out.created + 7)
            << "the bounty is shortened to the turns left before the entrance closes";
    };

    // -----------------------------------------------------------------------
    // Board fill time. With enough supplies the board fills in two to three
    // turns at the tier's per-turn quota and then stops; a fourth pass adds
    // nothing. Totals are deterministic even though the draws are random.
    // -----------------------------------------------------------------------
    "a supplied board fills in two to three turns and then stops"_test = [] {
        for (const int tier : { TIER_VILLAGE, TIER_TOWN, TIER_CITY }) {
            const QuestTierRules& t = tier_rules(tier);
            const vector<int> totals = fill_pass_totals(tier);
            expect(totals.size() == 4u);
            if (totals.size() < 4) continue;
            expect(totals[0] == t.new_per_turn)
                << "the first pass fills only the per-turn quota";
            expect(totals[1] == min(2 * t.new_per_turn, t.active_cap));
            expect(totals[2] == t.active_cap)
                << "three turns of supplies must reach the active cap";
            expect(totals[3] == t.active_cap) << "a full board adds nothing";
        }
    };

    // -----------------------------------------------------------------------
    // The turn's single aggregate [quest] line. It counts new LOCAL quests by
    // subtype (dungeon bounties are reported apart from ordinary lairs),
    // excludes global bounties from both the new and the active totals, and
    // carries the sweep counts.
    // -----------------------------------------------------------------------
    "the aggregate [quest] line counts only LOCAL quests"_test = [] {
        UnitTestHelper helper;
        helper.initialize_game();
        helper.setup_turn();

        const int turn = helper.turn_number();
        ARegion *r = helper.get_region(0, 0, 0);

        const auto add = [&](int num, int scope, int subtype, int created,
                             int building = -1) {
            auto q = make_shared<Quest>();
            q->num           = num;
            q->type          = -1;
            q->scope         = scope;
            q->subtype       = subtype;
            q->created_turn  = created;
            q->building      = building;
            q->issuer_unit   = scope == Quest::SCOPE_LOCAL ? 42 : -1;
            q->issuer_region = scope == Quest::SCOPE_LOCAL ? r->num : -1;
            quests.push_back(q);
        };

        // New this turn: hunt, an ordinary lair (explicit building), a road,
        // the starter hall, one dungeon (a negative building) and one structure
        // build. One old tower from a previous turn is active but not new.
        add(100, Quest::SCOPE_LOCAL, Quest::LOCAL_HUNT, turn);
        add(101, Quest::SCOPE_LOCAL, Quest::LOCAL_LAIR_CLEAR, turn, O_CAVE);
        add(102, Quest::SCOPE_LOCAL, Quest::LOCAL_BUILD_ROAD, turn);
        add(103, Quest::SCOPE_LOCAL, Quest::LOCAL_BUILD_TOWN_HALL, turn);
        add(104, Quest::SCOPE_LOCAL, Quest::LOCAL_LAIR_CLEAR, turn, -1);
        add(105, Quest::SCOPE_LOCAL, Quest::LOCAL_BUILD_TOWER, turn - 1);
        add(106, Quest::SCOPE_LOCAL, Quest::LOCAL_BUILD_STRUCTURE, turn, O_FARM);
        // Global bounties are outside the mayor's board and its line.
        add(107, Quest::SCOPE_GLOBAL, Quest::GLOBAL_BOSS_HUNT, turn);
        add(108, Quest::SCOPE_GLOBAL, Quest::GLOBAL_BOSS_HUNT, turn);

        Game::LocalQuestSweep sweep;
        sweep.expired  = 2;
        sweep.orphaned = 1;
        helper.game_object().LogLocalQuestSummary(sweep, turn);

        // Order inside the line is not part of the contract; check every count.
        const string log = helper.log_output();
        expect(log.find("[quest] turn=" + to_string(turn)) != string::npos)
            << "the aggregate line must be logged";
        for (const char* token : {
                 "hunt=1", "lair=1", "dungeon=1", "road=1", "tower=0",
                 "inn=0", "structure=1", "hall=1",
                 "expired=2", "orphaned=1", "active=7" }) {
            expect(log.find(token) != string::npos)
                << "the aggregate line must report " << token;
        }
    };
};

// ===========================================================================
// Synthetic-surface regression suite (approved 2026-12-13)
//
// The default 2x4 fixture is too small for the domain shape and for real road
// routes. These tests ask NewGame for one flat 16x16 surface level through
// UnitTestHelper::set_surface_world_size and shape it themselves; the default
// fixture stays untouched.
// ===========================================================================
namespace {

// Hex distance from start over neighbours on the same level. Used only to
// select map cells; ComputeMayorDomain computes its own distances.
unordered_map<int, int> hex_distances(ARegion *start) {
    unordered_map<int, int> dist;
    queue<ARegion*> q;
    dist[start->num] = 0;
    q.push(start);
    while (!q.empty()) {
        ARegion *cur = q.front(); q.pop();
        for (int d = 0; d < NDIRS; ++d) {
            ARegion *nb = cur->neighbors[d];
            if (!nb || dist.count(nb->num)) continue;
            if (nb->level->levelType != start->level->levelType) continue;
            dist[nb->num] = dist[cur->num] + 1;
            q.push(nb);
        }
    }
    return dist;
}

bool is_water(ARegion *r) {
    return TerrainDefs[r->type].similar_type == R_OCEAN || r->type == R_LAKE;
}

// Regions at exactly `distance` from the city, in region-number order.
vector<ARegion*> regions_at(UnitTestHelper& helper,
                            const unordered_map<int, int>& dist, int distance) {
    vector<ARegion*> out;
    for (ARegion *r : helper.get_regions()) {
        const auto it = dist.find(r->num);
        if (it != dist.end() && it->second == distance) out.push_back(r);
    }
    return out;
}

// The whole synthetic world is open sea; the test raises land hexes itself.
void make_sea_world(UnitTestHelper& helper) {
    for (ARegion *r : helper.get_regions()) {
        r->type = R_OCEAN;
        r->set_name("Great Sea");
    }
}

void make_land(ARegion *r, const string& name) {
    r->type = R_PLAIN;
    r->set_name(name);
}

int domain_water_count(UnitTestHelper& helper, const set<int>& domain) {
    int n = 0;
    for (int num : domain) {
        ARegion *r = helper.get_regions().GetRegion(num);
        if (r && is_water(r)) ++n;
    }
    return n;
}

// The tier's water cap keeps the closest hexes. Ties at the cut distance may
// fall either way, so the check is: everything kept is at most the cut
// distance and everything dropped is at least it.
void expect_closest_water(UnitTestHelper& helper, const set<int>& domain,
                          const unordered_map<int, int>& dist, int limit) {
    vector<int> sea;
    for (ARegion *r : helper.get_regions())
        if (is_water(r)) sea.push_back(dist.at(r->num));
    ut::expect(static_cast<int>(sea.size()) >= limit);
    if (static_cast<int>(sea.size()) < limit) return;

    sort(sea.begin(), sea.end());
    const int cut = sea[limit - 1];

    int kept = 0;
    for (ARegion *r : helper.get_regions()) {
        if (!is_water(r)) continue;
        const int d = dist.at(r->num);
        if (domain.count(r->num)) {
            ++kept;
            ut::expect(d <= cut) << "the water cap must keep the closest hexes";
        } else {
            ut::expect(d >= cut) << "the water cap must drop the farthest hexes";
        }
    }
    ut::expect(kept == limit) << "the domain keeps exactly the tier's water limit";
}

// A city province that reaches its land minimum at the shared start radius,
// plus provinces that only a deeper search can find.
struct ProvinceMap {
    UnitTestHelper helper;
    ARegion *city = nullptr;
    unordered_map<int, int> dist;
    vector<ARegion*> far_outposts;  // Kingsport land beyond the start radius
    vector<ARegion*> northwood;     // four hexes at distance 3, two at distance 4
    ARegion *mid_isle = nullptr;    // distance 6
    ARegion *far_isle = nullptr;    // distance 7

    explicit ProvinceMap(int tier) {
        helper.set_surface_world_size(16, 16);
        helper.initialize_game();
        helper.setup_turn();
        city = helper.get_region(8, 8, 0);
        dist = hex_distances(city);
        make_sea_world(helper);
        make_land(city, "Kingsport");

        // The inner province: every hex within two moves. It fills the land
        // minimum together with the far outposts below.
        for (ARegion *r : regions_at(helper, dist, 1)) make_land(r, "Kingsport");
        for (ARegion *r : regions_at(helper, dist, 2)) make_land(r, "Kingsport");

        // Same name, far beyond the radius: only the whole-province rule can
        // bring these into a radius-2 domain.
        for (ARegion *r : regions_at(helper, dist, 5)) {
            if (far_outposts.size() == 3) break;
            make_land(r, "Kingsport");
            far_outposts.push_back(r);
        }

        // A second province first named at distance 3; its last two hexes are
        // at distance 4 and arrive only through the whole-province rule.
        for (ARegion *r : regions_at(helper, dist, 3)) {
            if (northwood.size() == 4) break;
            make_land(r, "Northwood");
            northwood.push_back(r);
        }
        for (ARegion *r : regions_at(helper, dist, 4)) {
            if (northwood.size() == 6) break;
            make_land(r, "Northwood");
            northwood.push_back(r);
        }

        mid_isle = regions_at(helper, dist, 6).front();
        make_land(mid_isle, "Mid Isle");
        far_isle = regions_at(helper, dist, 7).front();
        make_land(far_isle, "Far Isle");

        set_town_tier(city, tier);
    }

    set<int> domain() { return helper.compute_mayor_domain(city); }
};

// A single-hex-wide land corridor marks distances 0..7 with one name each.
// Eight land hexes stay below every tier's land minimum, so each tier runs to
// its depth ceiling.
struct DepthMap {
    UnitTestHelper helper;
    ARegion *city = nullptr;
    unordered_map<int, int> dist;
    vector<ARegion*> marker;  // marker[d] is the land hex at distance d

    explicit DepthMap(int tier) {
        helper.set_surface_world_size(16, 16);
        helper.initialize_game();
        helper.setup_turn();
        city = helper.get_region(8, 8, 0);
        dist = hex_distances(city);
        make_sea_world(helper);
        make_land(city, "Kingsport");
        marker.assign(8, nullptr);
        marker[0] = city;
        for (int d = 1; d <= 7; ++d) {
            marker[d] = regions_at(helper, dist, d).front();
            make_land(marker[d], "Marker " + to_string(d));
        }
        set_town_tier(city, tier);
    }

    set<int> domain() { return helper.compute_mayor_domain(city); }
};

// One settlement three moves from the city: the only road destination.
struct RoadMap {
    UnitTestHelper helper;
    ARegion *city = nullptr;
    Unit *mayor = nullptr;
    ARegion *dest = nullptr;

    RoadMap() {
        helper.set_surface_world_size(16, 16);
        helper.initialize_game();
        helper.setup_turn();
        city = helper.get_region(8, 8, 0);
        auto [hall, seated] = make_mayor_site(helper, city, TIER_VILLAGE);
        mayor = seated;
        dest = helper.get_region(11, 5, 0);
        dest->add_town(TOWN_VILLAGE, "Dest Town");
    }
};

// Road object type back to its direction index, or -1.
int road_direction(ARegion *r, int road_type) {
    for (int d = 0; d < NDIRS; ++d)
        if (r->GetRoadDirection(d) == road_type) return d;
    return -1;
}

shared_ptr<Quest> find_road_quest(int mayor_num) {
    for (const auto& q : quests)
        if (q->scope == Quest::SCOPE_LOCAL && q->issuer_unit == mayor_num &&
            q->subtype == Quest::LOCAL_BUILD_ROAD)
            return q;
    return nullptr;
}

// One generation pass over a fixed RNG stream; sweeps seeds because the road
// candidate competes with tower and inn candidates in the infrastructure slot.
shared_ptr<Quest> generate_road_quest(RoadMap& map, int seeds = 64) {
    for (int seed = 0; seed < seeds; ++seed) {
        quests = QuestList{};
        rng::seed_random(seed);
        map.helper.run_generate_quests_for_mayor(map.city, map.mayor);
        if (auto q = find_road_quest(map.mayor->num)) return q;
    }
    return nullptr;
}

} // anonymous namespace

ut::suite<"QuestGenerationRegionMaps"> quest_generation_region_maps_suite = [] {
    using namespace ut;

    // -----------------------------------------------------------------------
    // Minimum land: a village stops at the shared start radius once its
    // province already holds enough land, even though most of that land is
    // far outside the radius. Same-name hexes are whole-province territory.
    // -----------------------------------------------------------------------
    "village domain stops when its province already meets the land minimum"_test = [] {
        ProvinceMap map(TIER_VILLAGE);
        const set<int> domain = map.domain();

        expect(domain.count(map.city->num) == 1u);
        expect(domain_water_count(map.helper, domain) == 0)
            << "no water name is reachable at the start radius";
        for (ARegion *r : map.far_outposts)
            expect(domain.count(r->num) == 1u)
                << "a hex sharing the city's name belongs to the domain at any distance";
        expect(domain.count(map.northwood.front()->num) == 0u)
            << "a province first named at distance 3 is outside the radius-2 domain";
        expect(domain.count(map.mid_isle->num) == 0u);
    };

    // -----------------------------------------------------------------------
    // Minimum land: a town needs 25 land hexes, so it expands to distance 3
    // and picks up the second province, whole.
    // -----------------------------------------------------------------------
    "town domain expands to the next radius and takes the second province whole"_test = [] {
        ProvinceMap map(TIER_TOWN);
        const set<int> domain = map.domain();

        for (ARegion *r : map.northwood)
            expect(domain.count(r->num) == 1u)
                << "once named within the radius, the whole province joins the domain";
        expect(domain.count(map.mid_isle->num) == 0u)
            << "distance 6 is beyond the town depth ceiling";
    };

    // -----------------------------------------------------------------------
    // Maximum depth: the city needs 36 land hexes and keeps expanding to its
    // ceiling of 6, but never reaches the province first named at distance 7.
    // -----------------------------------------------------------------------
    "city domain reaches its depth ceiling and stops before distance 7"_test = [] {
        ProvinceMap map(TIER_CITY);
        const set<int> domain = map.domain();

        expect(domain.count(map.mid_isle->num) == 1u)
            << "distance 6 is inside the city depth ceiling";
        expect(domain.count(map.far_isle->num) == 0u)
            << "a province named only at distance 7 stays outside";
        for (ARegion *r : map.northwood)
            expect(domain.count(r->num) == 1u);
    };

    // -----------------------------------------------------------------------
    // Per-tier depth ceilings on land that never meets the minimum, so every
    // tier expands as far as it is allowed. The sea around the corridor also
    // exercises the nearest-water limits 8/12/16.
    // -----------------------------------------------------------------------
    "domain depth ceilings and nearest-water limits follow the tier"_test = [] {
        for (const int tier : { TIER_VILLAGE, TIER_TOWN, TIER_CITY }) {
            const QuestTierRules& t = tier_rules(tier);
            DepthMap map(tier);
            const set<int> domain = map.domain();

            for (int d = 0; d <= t.domain_max_depth; ++d)
                expect(domain.count(map.marker[d]->num) == 1u)
                    << "tier " << tier << " must reach distance " << d;
            const int first_out = t.domain_max_depth + 1;
            expect(domain.count(map.marker[first_out]->num) == 0u)
                << "tier " << tier << " must stop at its depth ceiling";

            expect(domain_water_count(map.helper, domain) == t.domain_water_limit);
            expect_closest_water(map.helper, domain, map.dist, t.domain_water_limit);
        }
    };
};

ut::suite<"QuestGenerationRoads"> quest_generation_roads_suite = [] {
    using namespace ut;

    // -----------------------------------------------------------------------
    // The first real road bounty asks for the departure segment out of the
    // city; completing that side moves the offer to the arrival segment in
    // the next hex. The pair is unique: the active segment is never repeated.
    // -----------------------------------------------------------------------
    "road bounty asks for both sides of the first connection, once"_test = [] {
        RoadMap map;
        expect(map.mayor != nullptr);
        if (!map.mayor) return;

        const auto first = generate_road_quest(map);
        expect(first != nullptr) << "a settlement three moves away must offer a road";
        if (!first) return;

        expect(first->regionnum == map.city->num)
            << "the first missing segment leaves the city";
        expect(first->regionname == "Dest Town");
        expect(first->tokens == quest_gen().road_tokens);

        const int dir = road_direction(map.city, first->building);
        expect(dir >= 0) << "the bounty must name a real road direction";
        if (dir < 0) return;

        ARegion *step = map.city->neighbors[dir];
        expect(step != nullptr) << "the departure road leads to a neighbour";
        if (!step) return;

        set<pair<int, int>> keys;
        for (const auto& q : quests) {
            if (q->scope != Quest::SCOPE_LOCAL || !is_infra_quest(*q)) continue;
            expect(keys.insert({ q->regionnum, q->building }).second)
                << "a build target (region + object type) is unique";
        }

        // Build the departure side, then ask again.
        Object *road = new Object(map.city);
        road->num = map.city->buildingseq++;
        road->type = first->building;
        road->set_name("Test Road");
        road->incomplete = 0;
        map.city->objects.push_back(road);

        const auto second = generate_road_quest(map);
        expect(second != nullptr) << "the arrival side must be offered next";
        if (!second) return;

        const int back = (dir + 3) % NDIRS;
        expect(map.city->neighbors[dir]->neighbors[back] == map.city)
            << "the return direction points back at the city";
        expect(second->regionnum == step->num)
            << "the arrival road is built in the next hex";
        expect(second->building == step->GetRoadDirection(back))
            << "the arrival side uses the opposite direction";
        expect(second->regionnum != first->regionnum || second->building != first->building)
            << "the completed segment is not asked for twice";

        // The open arrival segment is already on the board: another pass adds
        // no second bounty for the same connection.
        map.helper.run_generate_quests_for_mayor(map.city, map.mayor);
        int roads = 0;
        for (const auto& q : quests)
            if (q->scope == Quest::SCOPE_LOCAL && q->issuer_unit == map.mayor->num &&
                q->subtype == Quest::LOCAL_BUILD_ROAD)
                ++roads;
        expect(roads == 1) << "an active road bounty is not duplicated";
    };
};

ut::suite<"QuestGenerationHandoff"> quest_generation_handoff_suite = [] {
    using namespace ut;

    // -----------------------------------------------------------------------
    // The closest eligible mayor takes what he can post. Several shared
    // targets exceed his free slot, and the production all-mayor pass offers
    // the surplus to the next eligible mayor in the same turn, without
    // duplicating a target and without breaking either board's quotas.
    // -----------------------------------------------------------------------
    "surplus shared targets reach the farther mayor in the same turn"_test = [] {
        UnitTestHelper helper;
        helper.initialize_game();
        helper.setup_turn();

        ARegion *near   = helper.get_region(0, 2, 0);  // one hop from the targets
        ARegion *far    = helper.get_region(0, 0, 0);  // two hops
        ARegion *shared = helper.get_region(1, 3, 0);

        auto [near_hall, near_mayor] = make_mayor_site(helper, near, TIER_VILLAGE);
        auto [far_hall, far_mayor]   = make_mayor_site(helper, far, TIER_VILLAGE);
        expect(near_mayor != nullptr && far_mayor != nullptr);
        if (!near_mayor || !far_mayor) return;

        // Combat is the only category, so both quotas are fully comparable.
        for (ARegion *r : test_surface_regions(helper)) block_infrastructure(helper, r);
        helper.clear_domain_monsters(near);

        for (int i = 0; i < 6; ++i) helper.create_monster(shared, I_WOLF, 3);

        const int near_start_num = 7200;
        const QuestTierRules& tier = tier_rules(TIER_VILLAGE);
        const auto prefill_near = [&]() {
            quests = QuestList{};
            int num = near_start_num;
            const int roads[] = { O_ROADN, O_ROADNE, O_ROADSE, O_ROADS, O_ROADSW };
            for (int i = 0; i < tier.active_cap - 1; ++i)
                make_issued_road_quest(num++, near_mayor->num, near, roads[i]);
        };
        const auto wolf_bounties = [&]() {
            int n = 0;
            for (const auto& q : quests)
                if (q->scope == Quest::SCOPE_LOCAL && is_combat_quest(*q) && q->target >= 0)
                    ++n;
            return n;
        };

        // One free slot for the near mayor, six targets only he may post.
        prefill_near();
        helper.run_generate_quests_for_mayor(far, far_mayor);
        expect(wolf_bounties() == 0)
            << "the single-mayor API keeps closest-mayor semantics: no handoff";

        prefill_near();
        helper.run_generate_quests_for_all_mayors();

        int near_new = 0, far_new = 0;
        set<int> targeted;
        for (const auto& q : quests) {
            if (q->scope != Quest::SCOPE_LOCAL || !is_combat_quest(*q)) continue;
            if (q->target < 0) continue;
            if (q->issuer_unit == near_mayor->num) ++near_new;
            else if (q->issuer_unit == far_mayor->num) ++far_new;
            else expect(false) << "a shared target must stay with the two mayors";
            expect(targeted.insert(q->target).second)
                << "no target may carry two bounties";
        }
        expect(near_new == 1) << "the near mayor posts only his free slot";
        // Every shared target is Combat, and one pass adds at most
        // max_new_per_category and at most new_per_turn, so the farther mayor
        // takes two.
        const int far_slots = min(tier.new_per_turn, quest_gen().max_new_per_category);
        expect(far_new == far_slots)
            << "the surplus reaches the farther mayor, bounded by the per-category cap";
        expect(targeted.size() == static_cast<size_t>(near_new + far_new));
        expect(count_local_quests(near_mayor->num) == tier.active_cap)
            << "the near board stops at its active cap";
        expect(count_local_quests(far_mayor->num) == far_slots)
            << "the farther board holds exactly the handed-off quests";
    };
};

// ===========================================================================
// Step 7 — structure build quests (approved 2026-12-13, section 9.9)
//
// The weighted infrastructure draw now also offers LOCAL_BUILD_STRUCTURE
// bounties. These tests pin the observable contract: a bounty names one object
// type at one site, the site must actually support that type, finished and
// unfinished objects close the site, a missing group hands its weight to the
// groups that are present, and the ordinary handoff and save rules still hold.
// ===========================================================================
namespace {

const int kProductionStructures[] = { O_FARM, O_RANCH, O_MINE, O_QUARRY,
                                      O_TIMBERYARD, O_TRAPPINGHUT };
const int kMountStructures[]      = { O_STABLE, O_OASIS };
const int kSpecialStructures[]    = { O_TEMPLE, O_CARAVANSERAI };

bool is_structure_quest(const Quest& q) {
    return q.subtype == Quest::LOCAL_BUILD_STRUCTURE;
}

int count_structure_quests(int mayor_num) {
    return count_local_quests(mayor_num, is_structure_quest);
}

template <size_t N>
bool in_group(int building, const int (&group)[N]) {
    for (const int b : group)
        if (b == building) return true;
    return false;
}

bool is_known_structure(int building) {
    return in_group(building, kProductionStructures)
        || in_group(building, kMountStructures)
        || in_group(building, kSpecialStructures);
}

bool region_has_object(ARegion *r, int type) {
    for (const auto o : r->objects)
        if (o->type == type) return true;
    return false;
}

void add_object_if_absent(UnitTestHelper& helper, ARegion *r, int type) {
    if (!region_has_object(r, type)) helper.create_building(r, nullptr, type);
}

// Adds one production line so the hex can support the matching structure.
void add_product(ARegion *r, int item, int amount) {
    auto *p = new Production(item, amount);
    p->amount     = amount;
    p->baseamount = amount;
    r->products.push_back(p);
}

// Blocks the tower and inn and clears productions, but leaves a settlement
// without its Caravanserai so that build stays a candidate.
void block_basic_infrastructure(UnitTestHelper& helper, ARegion *r) {
    add_object_if_absent(helper, r, O_TOWER);
    add_object_if_absent(helper, r, O_INN);
    clear_products(r);
}

// Adds every road direction so the road search finds no missing segment.
void block_roads(UnitTestHelper& helper, ARegion *r) {
    for (const int road : { O_ROADN, O_ROADNE, O_ROADSE, O_ROADS, O_ROADSW, O_ROADNW })
        add_object_if_absent(helper, r, road);
}

// Temporarily enables the structure objects the unittest ruleset leaves
// disabled. The flags are restored when the test ends, so no other suite sees
// them enabled.
struct ScopedStructureObjects {
    vector<pair<int,int>> saved;
    ScopedStructureObjects() {
        for (const int id : { O_STABLE, O_OASIS, O_TEMPLE }) {
            saved.push_back({ id, ObjectDefs[id].flags });
            ObjectDefs[id].flags &= ~ObjectType::DISABLED;
        }
    }
    ~ScopedStructureObjects() {
        for (auto& [id, flags] : saved) ObjectDefs[id].flags = flags;
    }
};

// One mayor on a synthetic 16x16 world with every domain region stripped of
// ordinary infrastructure. Tests add exactly the resources and settlements they
// want the structure draw to see.
struct StructureWorld {
    UnitTestHelper helper;
    ARegion *city = nullptr;
    Unit *mayor = nullptr;
    set<int> domain;

    explicit StructureWorld(int tier = TIER_VILLAGE) {
        helper.set_surface_world_size(16, 16);
        helper.initialize_game();
        helper.setup_turn();
        city = helper.get_region(8, 8, 0);
        auto [hall, seated] = make_mayor_site(helper, city, tier);
        mayor = seated;
        domain = helper.compute_mayor_domain(city);
        for (int num : domain) {
            ARegion *r = helper.get_regions().GetRegion(num);
            if (r) block_infrastructure(helper, r);
        }
    }

    // Lowest-numbered domain region at a given BFS distance from the city.
    ARegion *region_at(int distance) {
        const auto dist = hex_distances(city);
        for (ARegion *r : helper.get_regions()) {
            const auto it = dist.find(r->num);
            if (it != dist.end() && it->second == distance) return r;
        }
        return nullptr;
    }

    void generate() { helper.run_generate_quests_for_mayor(city, mayor); }
};

vector<shared_ptr<Quest>> structure_board() {
    vector<shared_ptr<Quest>> out;
    for (const auto& q : quests)
        if (q->scope == Quest::SCOPE_LOCAL && is_structure_quest(*q))
            out.push_back(q);
    return out;
}

} // anonymous namespace

ut::suite<"QuestGenerationStructures"> quest_generation_structures_suite = [] {
    using namespace ut;

    // -----------------------------------------------------------------------
    // A lone eligible site yields exactly one bounty naming that object type
    // and that hex, with the approved reward and TTL.
    // -----------------------------------------------------------------------
    "a structure bounty names one object type and one site"_test = [] {
        StructureWorld world;
        expect(world.mayor != nullptr) << "mayor must exist";
        if (!world.mayor) return;

        // The Farm must be the real definition: its construction material is the
        // negative I_WOOD_OR_STONE pseudo-item, which the candidate filter accepts.
        expect(ObjectDefs[O_FARM].item == I_WOOD_OR_STONE)
            << "the Farm must use the real wood-or-stone definition";

        ARegion *site = world.region_at(1);
        expect(site != nullptr) << "the synthetic domain must contain a distance-1 hex";
        if (!site) return;
        add_product(site, I_GRAIN, 200);

        world.generate();

        auto found = structure_board();
        expect(found.size() == 1_ul) << "the single eligible site must post one bounty";
        if (found.empty()) return;
        const Quest& q = *found.front();
        expect(q.building == O_FARM) << "the bounty names the Farm";
        expect(q.regionnum == site->num) << "the bounty names the grain hex";
        expect(q.issuer_unit == world.mayor->num);
        expect(q.regionname == world.city->town->name)
            << "regionname carries the issuing settlement, as the Inn quest does";
        expect(q.tokens == quest_gen().structure_tokens);
        expect(q.expires_turn == q.created_turn + quest_gen().structure_ttl);
        expect(q.target == -1_i) << "a build bounty targets no unit";
    };

    // -----------------------------------------------------------------------
    // Every structure bounty is buildable at the site it names: a production
    // building finds its resource in the hex, a settlement-only building finds
    // a town. This holds for a mixed board filled across all five groups.
    // -----------------------------------------------------------------------
    "every structure bounty is buildable at its site"_test = [] {
        ScopedStructureObjects enable_mounts_and_special;
        StructureWorld world(TIER_CITY);
        expect(world.mayor != nullptr);
        if (!world.mayor) return;

        // A settlement site offers the settlement-only Caravanserai.
        ARegion *settlement_site = world.region_at(1);
        expect(settlement_site != nullptr);
        if (!settlement_site) return;
        settlement_site->add_town(TOWN_VILLAGE, "Trade Stop");
        block_basic_infrastructure(world.helper, settlement_site);

        // Two open hexes carry the production, mount and special resources.
        ARegion *works = world.region_at(2);
        ARegion *herbs = world.region_at(3);
        expect(works != nullptr && herbs != nullptr);
        if (!works || !herbs) return;
        add_product(works, I_GRAIN, 200);
        add_product(works, I_IRON, 200);
        add_product(works, I_WOOD, 200);
        add_product(herbs, I_HORSE, 200);
        add_product(herbs, I_CAMEL, 200);
        add_product(herbs, I_HERBS, 200);

        for (int pass = 0; pass < 4; ++pass) world.generate();

        auto board = structure_board();
        expect(!board.empty()) << "a mixed board must offer structure bounties";
        set<pair<int,int>> keys;
        for (const auto& q : board) {
            expect(is_known_structure(q->building))
                << "building " << q->building << " is outside the approved ten";
            expect(keys.insert({ q->regionnum, q->building }).second)
                << "one site and type may carry only one bounty";

            ARegion *site = world.helper.get_regions().GetRegion(q->regionnum);
            expect(site != nullptr);
            if (!site) continue;
            if (ObjectDefs[q->building].productionAided >= 0)
                expect(site->produces_item(ObjectDefs[q->building].productionAided) > 0)
                    << "a production structure needs its resource in the hex";
            if (ObjectDefs[q->building].flags & ObjectType::SETTLEMENT_ONLY)
                expect(site->town != nullptr)
                    << "a settlement-only structure needs a settlement";
            expect(q->tokens == quest_gen().structure_tokens);
            expect(q->expires_turn == q->created_turn + quest_gen().structure_ttl);
            expect(q->regionname == world.city->town->name);
        }
    };

    // -----------------------------------------------------------------------
    // Missing groups redistribute their weight: with only one group holding a
    // candidate, that group is drawn, whatever its nominal weight.
    // -----------------------------------------------------------------------
    "only the production group pays when it is the only group available"_test = [] {
        StructureWorld world;
        expect(world.mayor != nullptr);
        if (!world.mayor) return;

        ARegion *site = world.region_at(2);
        expect(site != nullptr);
        if (!site) return;
        add_product(site, I_GRAIN, 200);
        add_product(site, I_IRON, 200);

        world.generate();

        auto board = structure_board();
        expect(!board.empty()) << "the 35% production group must still be drawn alone";
        for (const auto& q : board)
            expect(in_group(q->building, kProductionStructures));
    };

    "only the mounts group pays when it is the only group available"_test = [] {
        ScopedStructureObjects enable_mounts;
        StructureWorld world;
        expect(world.mayor != nullptr);
        if (!world.mayor) return;

        ARegion *site = world.region_at(2);
        expect(site != nullptr);
        if (!site) return;
        add_product(site, I_HORSE, 200);
        add_product(site, I_CAMEL, 200);

        world.generate();

        auto board = structure_board();
        expect(!board.empty()) << "the 10% mounts group must still be drawn alone";
        for (const auto& q : board)
            expect(in_group(q->building, kMountStructures));
    };

    "only the special group pays when it is the only group available"_test = [] {
        ScopedStructureObjects enable_special;
        StructureWorld world;
        expect(world.mayor != nullptr);
        if (!world.mayor) return;

        ARegion *temple_site = world.region_at(2);
        ARegion *settlement_site = world.region_at(1);
        expect(temple_site != nullptr && settlement_site != nullptr);
        if (!temple_site || !settlement_site) return;
        add_product(temple_site, I_HERBS, 200);
        // A settlement without a Caravanserai offers the second special build.
        settlement_site->add_town(TOWN_VILLAGE, "Trade Stop");
        block_basic_infrastructure(world.helper, settlement_site);

        world.generate();

        auto board = structure_board();
        expect(!board.empty()) << "the 10% special group must still be drawn alone";
        for (const auto& q : board)
            expect(in_group(q->building, kSpecialStructures));
    };

    // -----------------------------------------------------------------------
    // A site without the required resource is never offered; the eligible hex
    // stays the only target.
    // -----------------------------------------------------------------------
    "a hex without the resource is never offered a production bounty"_test = [] {
        StructureWorld world;
        expect(world.mayor != nullptr);
        if (!world.mayor) return;

        ARegion *grain_site = world.region_at(2);
        ARegion *barren = world.region_at(3);
        expect(grain_site != nullptr && barren != nullptr);
        if (!grain_site || !barren) return;
        add_product(grain_site, I_GRAIN, 200);

        for (int pass = 0; pass < 3; ++pass) world.generate();

        auto board = structure_board();
        expect(!board.empty()) << "the eligible grain hex must offer a Farm";
        for (const auto& q : board) {
            expect(q->regionnum == grain_site->num)
                << "a hex with no resource may not carry a bounty";
            expect(q->building == O_FARM);
        }
    };

    // -----------------------------------------------------------------------
    // A finished or unfinished object of the same type closes the site; a
    // different type does not.
    // -----------------------------------------------------------------------
    "a finished or unfinished structure closes the site"_test = [] {
        StructureWorld world;
        expect(world.mayor != nullptr);
        if (!world.mayor) return;

        ARegion *done = world.region_at(1);
        ARegion *wip  = world.region_at(2);
        expect(done != nullptr && wip != nullptr);
        if (!done || !wip) return;
        add_product(done, I_GRAIN, 200);
        add_product(wip, I_GRAIN, 200);
        world.helper.create_building(done, nullptr, O_FARM);  // complete
        world.helper.create_building(wip, nullptr, O_FARM);   // under construction
        Object *wip_farm = nullptr;
        for (const auto o : wip->objects)
            if (o->type == O_FARM) wip_farm = o;
        expect(wip_farm != nullptr);
        if (wip_farm) wip_farm->incomplete = 1;

        world.generate();

        expect(count_structure_quests(world.mayor->num) == 0_i)
            << "a complete or in-progress Farm closes the site";
    };

    "a different building type does not close the site"_test = [] {
        StructureWorld world;
        expect(world.mayor != nullptr);
        if (!world.mayor) return;

        ARegion *site = world.region_at(1);
        expect(site != nullptr);
        if (!site) return;
        add_product(site, I_GRAIN, 200);
        world.helper.create_building(site, nullptr, O_MINE);  // no iron, not a candidate

        world.generate();

        auto board = structure_board();
        expect(board.size() == 1_ul)
            << "the grain hex still offers a Farm next to the Mine";
        if (board.empty()) return;
        expect(board.front()->building == O_FARM);
        expect(board.front()->regionnum == site->num);
    };

    // -----------------------------------------------------------------------
    // Repeated passes never duplicate the site-and-type target.
    // -----------------------------------------------------------------------
    "generation does not repeat a site-and-type bounty"_test = [] {
        StructureWorld world;
        expect(world.mayor != nullptr);
        if (!world.mayor) return;

        ARegion *site = world.region_at(1);
        expect(site != nullptr);
        if (!site) return;
        add_product(site, I_GRAIN, 200);

        world.generate();
        world.generate();

        expect(count_structure_quests(world.mayor->num) == 1_i)
            << "the same site and type may carry only one active bounty";
    };

    // -----------------------------------------------------------------------
    // Handoff: the near mayor's free slot takes one structure target and the
    // surplus reaches the farther mayor in the same turn, without duplicates.
    // -----------------------------------------------------------------------
    "an unposted structure target reaches the farther mayor in the same turn"_test = [] {
        UnitTestHelper helper;
        helper.initialize_game();
        helper.setup_turn();

        ARegion *near = helper.get_region(0, 2, 0);  // one hop from (1,3)
        ARegion *far  = helper.get_region(0, 0, 0);  // two hops from it
        auto [near_hall, near_mayor] = make_mayor_site(helper, near, TIER_VILLAGE);
        auto [far_hall, far_mayor]   = make_mayor_site(helper, far, TIER_VILLAGE);
        expect(near_mayor != nullptr && far_mayor != nullptr);
        if (!near_mayor || !far_mayor) return;

        // Structure builds are the only infrastructure candidates.
        for (ARegion *r : test_surface_regions(helper)) {
            block_roads(helper, r);
            block_infrastructure(helper, r);
            add_product(r, I_GRAIN, 200);  // one Farm candidate per hex
        }

        // Pre-existing infrastructure bounties leave the near mayor one slot.
        quests = QuestList{};
        int num = 7300;
        const int roads[] = { O_ROADN, O_ROADNE, O_ROADSE, O_ROADS, O_ROADSW };
        for (int i = 0; i < tier_rules(TIER_VILLAGE).active_cap - 1; ++i)
            make_issued_road_quest(num++, near_mayor->num, near, roads[i]);

        helper.run_generate_quests_for_all_mayors();

        const int near_new = count_structure_quests(near_mayor->num);
        const int far_new  = count_structure_quests(far_mayor->num);
        expect(near_new == 1) << "the near mayor posts only his one free slot";
        expect(far_new == 2)
            << "the surplus reaches the farther mayor, capped per category";

        set<pair<int,int>> keys;
        for (const auto& q : quests) {
            if (q->scope != Quest::SCOPE_LOCAL || !is_structure_quest(*q)) continue;
            expect(keys.insert({ q->regionnum, q->building }).second)
                << "a shared structure target may not carry two bounties";
        }
        expect(keys.size() == static_cast<size_t>(near_new + far_new));
    };

    // -----------------------------------------------------------------------
    // Save/load keeps every structure-specific field.
    // -----------------------------------------------------------------------
    "a structure bounty survives save and load"_test = [] {
        UnitTestHelper helper;
        helper.initialize_game();

        auto original = make_shared<Quest>();
        original->num           = 4401;
        original->type          = -1;
        original->scope         = Quest::SCOPE_LOCAL;
        original->subtype       = Quest::LOCAL_BUILD_STRUCTURE;
        original->tokens        = quest_gen().structure_tokens;
        original->issuer_unit   = 17;
        original->issuer_region = 3;
        original->created_turn  = 9;
        original->expires_turn  = 9 + quest_gen().structure_ttl;
        original->target        = -1;
        original->regionnum     = 11;
        original->building      = O_QUARRY;
        original->regionname    = "Stonehaven";
        quests.push_back(original);

        stringstream ss;
        quests.write_quests(ss);
        quests = QuestList{};
        quests.read_quests(ss, CURRENT_ATL_VER);

        expect(quests.size() == 1_ul);
        auto it = quests.begin();
        if (it == quests.end()) return;
        const Quest& loaded = **it;
        expect(loaded.subtype == Quest::LOCAL_BUILD_STRUCTURE);
        expect(loaded.building == O_QUARRY);
        expect(loaded.regionnum == 11);
        expect(loaded.regionname == "Stonehaven");
        expect(loaded.tokens == original->tokens);
        expect(loaded.issuer_unit == 17);
        expect(loaded.issuer_region == 3);
        expect(loaded.created_turn == 9);
        expect(loaded.expires_turn == 9 + quest_gen().structure_ttl);
    };

    // -----------------------------------------------------------------------
    // Report advertising: the entry carries the structure subtype and the
    // building name, and the prose names the building.
    // -----------------------------------------------------------------------
    "the report names the structure subtype and building"_test = [] {
        UnitTestHelper helper;
        helper.initialize_game();
        helper.setup_turn();

        ARegion *r = helper.get_region(0, 0, 0);
        Faction *fac = helper.create_faction("Readers");

        auto q = make_shared<Quest>();
        q->num           = 8801;
        q->type          = -1;
        q->scope         = Quest::SCOPE_LOCAL;
        q->subtype       = Quest::LOCAL_BUILD_STRUCTURE;
        q->tokens        = quest_gen().structure_tokens;
        q->issuer_unit   = 0;
        q->issuer_region = r->num;
        q->created_turn  = helper.turn_number();
        q->expires_turn  = q->created_turn + quest_gen().structure_ttl;
        q->target        = -1;
        q->regionnum     = r->num;
        q->building      = O_FARM;
        q->regionname    = r->town ? r->town->name : "Testburg";
        quests.push_back(q);
        fac->known_local_quests.insert(q->num);
        helper.setup_reports();

        json report;
        fac->build_json_report(report, &helper.game_object(), nullptr);

        bool found = false;
        for (const auto& entry : report["bounty_quests"]["local"]) {
            if (entry.value("num", -1) != q->num) continue;
            found = true;
            const json& subtype = entry.at("subtype");
            expect(subtype.is_number_integer() &&
                   subtype.get<int>() == Quest::LOCAL_BUILD_STRUCTURE)
                << "the report must identify the structure subtype as integer 13";
            expect(entry.contains("building")) << "the report must name the building";
            if (entry.contains("building")) {
                expect(entry["building"].is_string());
                if (entry["building"].is_string())
                    expect(entry["building"].get<string>() == ObjectDefs[O_FARM].name);
            }
            const string description = entry.value("description", string{});
            expect(description.find(ObjectDefs[O_FARM].name) != string::npos)
                << "the prose must name the building";
        }
        expect(found) << "the structure bounty must reach an aware faction's report";
    };
};

// ===========================================================================
// Construction notices and Gazette copy (docs/QUEST_CONSTRUCTION_COPY.md,
// approved 2026-12-13)
//
// Each of the fourteen construction objectives carries its authored notices
// selected by the quest number modulo the count (three, or twelve for the Town
// Hall), plus a separate location sentence, and one Gazette line of its own
// (five for the Town Hall). These tests pin the observable contract only: quest
// ID repeatability, distinct variants, the exact building name, the issuer, the
// site grammar (1 hex / N hexes), the road segment and destination, and the
// per-type Gazette text. The full prose stays in the copy document.
// ===========================================================================
namespace {

struct NoticeType {
    int subtype;
    int building;  ///< ObjectDefs index; road types encode the direction
    int variants;  ///< Authored notice count; the quest id modulo this picks one
};

// Ten structures plus road, tower, inn and town hall - fourteen objectives.
// The Town Hall has twelve authored notices, every other objective three.
const NoticeType kNoticeTypes[] = {
    { Quest::LOCAL_BUILD_STRUCTURE, O_FARM,         3  },
    { Quest::LOCAL_BUILD_STRUCTURE, O_RANCH,        3  },
    { Quest::LOCAL_BUILD_STRUCTURE, O_MINE,         3  },
    { Quest::LOCAL_BUILD_STRUCTURE, O_QUARRY,       3  },
    { Quest::LOCAL_BUILD_STRUCTURE, O_TIMBERYARD,   3  },
    { Quest::LOCAL_BUILD_STRUCTURE, O_TRAPPINGHUT,  3  },
    { Quest::LOCAL_BUILD_STRUCTURE, O_STABLE,       3  },
    { Quest::LOCAL_BUILD_STRUCTURE, O_OASIS,        3  },
    { Quest::LOCAL_BUILD_STRUCTURE, O_TEMPLE,       3  },
    { Quest::LOCAL_BUILD_STRUCTURE, O_CARAVANSERAI, 3  },
    { Quest::LOCAL_BUILD_TOWER,     O_TOWER,        3  },
    { Quest::LOCAL_BUILD_INN,       O_INN,          3  },
    { Quest::LOCAL_BUILD_TOWN_HALL, O_TOWN_HALL,    12 },
    { Quest::LOCAL_BUILD_ROAD,      O_ROADNE,       3  },
};
static_assert(sizeof(kNoticeTypes) / sizeof(kNoticeTypes[0]) == 14u,
              "the approved copy covers fourteen construction objectives");

// One identifying fragment of each authored Town Hall notice, in copy order.
// The quest number modulo twelve selects the entry, so the order is contract.
const char *const kTownHallNoticeFragments[] = {
    "has heard the last petition in the rain",
    "public records in a chest beneath his bed",
    "could hear only the geese",
    "petitions at the kitchen table",
    "a door they can shut when a bargain is nearly struck",
    "elders have met beneath the old oak",
    "council seal in a stout chest beside the good silver",
    "The oldest bench gave way at the last meeting",
    "carries the public purse wherever he goes",
    "A visiting herald asked where to find the council chamber",
    "hears cases in the square",
    "has already chosen the words to carve above the entrance",
};
static_assert(sizeof(kTownHallNoticeFragments) / sizeof(kTownHallNoticeFragments[0]) == 12u,
              "the Town Hall has twelve authored notices");

// One Gazette line per objective. Each fragment is a short phrase unique to
// that line, so the test does not duplicate the approved prose. The Town Hall
// entry is line one, which is what the default quest number (zero) selects;
// its other four lines are covered by their own test below.
struct GazetteType {
    int    subtype;
    int    building;
    const char *fragment;
};

const GazetteType kGazetteTypes[] = {
    { Quest::LOCAL_BUILD_STRUCTURE, O_FARM,         "new name to enter in their ledgers" },
    { Quest::LOCAL_BUILD_STRUCTURE, O_RANCH,        "first cattle bells" },
    { Quest::LOCAL_BUILD_STRUCTURE, O_MINE,         "raised a toast" },
    { Quest::LOCAL_BUILD_STRUCTURE, O_QUARRY,       "first block to be cut" },
    { Quest::LOCAL_BUILD_STRUCTURE, O_TIMBERYARD,   "stacked by length" },
    { Quest::LOCAL_BUILD_STRUCTURE, O_TRAPPINGHUT,  "drying racks" },
    { Quest::LOCAL_BUILD_STRUCTURE, O_STABLE,       "fresh straw" },
    { Quest::LOCAL_BUILD_STRUCTURE, O_OASIS,        "watering stop" },
    { Quest::LOCAL_BUILD_STRUCTURE, O_TEMPLE,       "scent of crushed herbs" },
    { Quest::LOCAL_BUILD_STRUCTURE, O_CARAVANSERAI, "great gates" },
    { Quest::LOCAL_BUILD_ROAD,      O_ROADNE,       "first to try" },
    { Quest::LOCAL_BUILD_TOWER,     O_TOWER,        "first pair of sentries" },
    { Quest::LOCAL_BUILD_INN,       O_INN,          "common room" },
    { Quest::LOCAL_BUILD_TOWN_HALL, O_TOWN_HALL,    "first petitioners" },
};

// One identifying fragment of each authored Town Hall Gazette line, in copy
// order. The completed quest number modulo five selects the entry.
const char *const kTownHallGazetteFragments[] = {
    "The first petitioners were waiting outside.",
    "he can see the floor beneath his bed.",
    "a long debate over who should have the honour of opening it.",
    "pressed it into warm wax on the deed to the new Town Hall.",
    "the townsfolk had pinned seven petitions to them.",
};
static_assert(sizeof(kTownHallGazetteFragments) / sizeof(kTownHallGazetteFragments[0]) == 5u,
              "the Town Hall has five authored Gazette lines");

// Issuer settlement used by every notice assertion.
constexpr const char *kNoticeTown = "Stonehaven";

// Quiet flat 16x16 world with one settled issuer at (8,8). The site at (9,9)
// is one hex away and (10,10) two hexes away, so the location sentence can be
// asserted without depending on generated map names.
struct NoticeWorld {
    static constexpr const char *town_name = kNoticeTown;
    static constexpr const char *road_destination = "Eastford";

    UnitTestHelper helper;
    Faction *reader = nullptr;
    ARegion *town = nullptr;
    ARegion *one_hex = nullptr;
    ARegion *two_hexes = nullptr;

    NoticeWorld() {
        helper.set_surface_world_size(16, 16);
        helper.initialize_game();
        helper.setup_turn();
        town      = helper.get_region(8, 8, 0);
        one_hex   = helper.get_region(9, 9, 0);
        two_hexes = helper.get_region(10, 10, 0);
        if (town && !town->town) town->add_town(TOWN_VILLAGE, town_name);
        reader = helper.create_faction("Readers");
        helper.setup_reports();
    }

    // Adds a LOCAL construction quest the reader is aware of. For a structure
    // the regionname stays the issuer settlement; a road stores its destination.
    shared_ptr<Quest> add_quest(int subtype, int building, ARegion *site, int num) {
        auto q = make_shared<Quest>();
        q->num           = num;
        q->type          = -1;
        q->scope         = Quest::SCOPE_LOCAL;
        q->subtype       = subtype;
        q->tokens        = 1;
        q->issuer_unit   = 1;
        q->issuer_region = town->num;
        q->created_turn  = helper.turn_number();
        q->expires_turn  = q->created_turn + 6;
        q->target        = -1;
        q->regionnum     = site->num;
        q->building      = building;
        q->regionname    = (subtype == Quest::LOCAL_BUILD_ROAD)
                           ? std::string(road_destination) : std::string(town_name);
        quests.push_back(q);
        reader->known_local_quests.insert(num);
        return q;
    }

    // Quest number -> description, as the portal and text report read it.
    map<int, string> descriptions() {
        json report;
        reader->build_json_report(report, &helper.game_object(), nullptr);
        map<int, string> out;
        for (const auto& entry : report["bounty_quests"]["local"])
            out[entry.value("num", -1)] = entry.value("description", string{});
        return out;
    }
};

} // anonymous namespace

ut::suite<"QuestConstructionNotices"> quest_construction_notices_suite = [] {
    using namespace ut;

    // -----------------------------------------------------------------------
    // Every objective rotates its authored notices by quest number modulo the
    // count: three for most types, twelve for the Town Hall. The same residue
    // repeats and every residue differs. Each notice names its building and the
    // issuing settlement.
    // -----------------------------------------------------------------------
    "each construction type rotates its notices by quest ID modulo the count"_test = [] {
        NoticeWorld world;
        expect(world.town != nullptr && world.one_hex != nullptr && world.two_hexes != nullptr)
            << "the notice fixture must provide a town and two sites";
        if (!world.town || !world.one_hex || !world.two_hexes) return;

        const size_t type_count = sizeof(kNoticeTypes) / sizeof(kNoticeTypes[0]);
        for (size_t i = 0; i < type_count; ++i) {
            const NoticeType& type = kNoticeTypes[i];
            const bool town_hall = (type.subtype == Quest::LOCAL_BUILD_TOWN_HALL);
            const bool road      = (type.subtype == Quest::LOCAL_BUILD_ROAD);
            ARegion *site = town_hall ? world.town : world.two_hexes;
            const int count = type.variants;

            // Sixty is a multiple of every authored count, so the block starts
            // at residue zero and holds one full cycle plus a repeat of the
            // first. One extra quest per type keeps the numbers disjoint.
            const int base = 9000 + static_cast<int>(i) * 60;
            for (int k = 0; k <= count; ++k)
                world.add_quest(type.subtype, type.building, site, base + k);

            const map<int, string> desc = world.descriptions();
            const string name = ObjectDefs[type.building].name;
            for (int k = 0; k <= count; ++k)
                if (!desc.count(base + k))
                    expect(false) << name << ": the report must carry all " << (count + 1) << " quests";
            if (!desc.count(base) || !desc.count(base + count)) continue;

            expect(desc.at(base) == desc.at(base + count))
                << name << ": the notice is chosen by quest ID modulo " << count << ", not stored";

            set<string> distinct;
            for (int k = 0; k < count; ++k) {
                if (!desc.count(base + k)) continue;
                expect(distinct.insert(desc.at(base + k)).second)
                    << name << ": each residue of " << count << " must select a different notice";
            }
            expect(distinct.size() == static_cast<size_t>(count))
                << name << ": all " << count << " authored notices must differ";

            for (int k = 0; k < count; ++k) {
                if (!desc.count(base + k)) continue;
                const string& text = desc.at(base + k);
                expect(text.find(name) != string::npos)
                    << name << ": every notice must name the exact building";
                expect(text.find(world.town_name) != string::npos)
                    << name << ": every notice must name the issuing settlement";

                if (town_hall) {
                    expect(text.find(kTownHallNoticeFragments[k]) != string::npos)
                        << "quest number residue " << k << " must select notice " << (k + 1);
                    expect(text.find(string("Build it in ") + world.town_name + " itself.")
                           != string::npos)
                        << "the Town Hall site is the issuing settlement";
                } else if (road) {
                    expect(text.find(string("Build ") + name + " (Northeast) in " +
                                      site->name + " toward " + world.road_destination + ".")
                           != string::npos)
                        << "a road notice names the exact segment, direction and destination";
                } else {
                    expect(text.find(string("The site lies in ") + site->name + ",")
                           != string::npos)
                        << name << ": the location sentence names the site region";
                    expect(text.find(", 2 hexes ") != string::npos)
                        << name << ": a two-hex site uses the plural";
                    expect(text.find(string(" of ") + world.town_name + ".") != string::npos)
                        << name << ": the location sentence names the issuer";
                }
            }
        }

        // A repeated report keeps every notice unchanged: no RNG draw and no
        // stored story decides the variant.
        const map<int, string> first  = world.descriptions();
        const map<int, string> second = world.descriptions();
        expect(first == second) << "the same quest keeps its notice across reports";
    };

    // -----------------------------------------------------------------------
    // Singular grammar: one hex away reads "1 hex", never "1 hexes".
    // -----------------------------------------------------------------------
    "a one-hex site reads 1 hex, not 1 hexes"_test = [] {
        NoticeWorld world;
        expect(world.one_hex != nullptr);
        if (!world.one_hex) return;

        const int base = 9300;  // divisible by three
        for (int k = 0; k < 3; ++k)
            world.add_quest(Quest::LOCAL_BUILD_STRUCTURE, O_FARM, world.one_hex, base + k);

        const map<int, string> desc = world.descriptions();
        for (int k = 0; k < 3; ++k) {
            if (!desc.count(base + k)) {
                expect(false) << "the report must carry the one-hex quests";
                continue;
            }
            const string& text = desc.at(base + k);
            expect(text.find(string("The site lies in ") + world.one_hex->name + ", 1 hex ")
                   != string::npos)
                << "a single-hex offset must read '1 hex'";
            expect(text.find("1 hexes") == string::npos)
                << "the singular must not be pluralised";
        }
    };

    // -----------------------------------------------------------------------
    // A structure sited in the issuing hex uses the "at the town itself" form
    // rather than a zero-distance offset.
    // -----------------------------------------------------------------------
    "a site in the issuing hex reads at the town itself"_test = [] {
        NoticeWorld world;
        expect(world.town != nullptr);
        if (!world.town) return;

        const int base = 9400;  // not divisible by three; any residue is fine
        for (int k = 0; k < 3; ++k)
            world.add_quest(Quest::LOCAL_BUILD_STRUCTURE, O_FARM, world.town, base + k);

        const map<int, string> desc = world.descriptions();
        for (int k = 0; k < 3; ++k) {
            if (!desc.count(base + k)) {
                expect(false) << "the report must carry the in-town quests";
                continue;
            }
            const string& text = desc.at(base + k);
            expect(text.find(string("The site lies in ") + world.town->name + ", at " +
                             world.town_name + " itself.") != string::npos)
                << "a site in the issuer's hex must read 'at the town itself'";
        }
    };

    // -----------------------------------------------------------------------
    // The Town Hall objective is local: its site is the issuing settlement.
    // -----------------------------------------------------------------------
    "the Town Hall notice places the hall in the issuing settlement"_test = [] {
        NoticeWorld world;
        expect(world.town != nullptr);
        if (!world.town) return;

        for (int k = 0; k < 3; ++k)
            world.add_quest(Quest::LOCAL_BUILD_TOWN_HALL, O_TOWN_HALL, world.town, 9500 + k);

        const map<int, string> desc = world.descriptions();
        for (int k = 0; k < 3; ++k) {
            if (!desc.count(9500 + k)) {
                expect(false) << "the report must carry the Town Hall quests";
                continue;
            }
            const string& text = desc.at(9500 + k);
            expect(text.find("Town Hall") != string::npos);
            expect(text.find(string("Build it in ") + world.town_name + " itself.")
                   != string::npos);
            expect(text.find(world.town_name) != string::npos);
        }
        for (const auto& q : quests) {
            if (q->subtype != Quest::LOCAL_BUILD_TOWN_HALL) continue;
            expect(q->regionnum == q->issuer_region)
                << "a Town Hall quest is sited in the issuer's own region";
        }
    };

    // -----------------------------------------------------------------------
    // Road notices name the exact road object and the direction in full.
    // -----------------------------------------------------------------------
    "road notices name the exact segment and direction"_test = [] {
        NoticeWorld world;
        expect(world.two_hexes != nullptr);
        if (!world.two_hexes) return;

        const struct { int type; const char *direction; } roads[] = {
            { O_ROADN,  "North"     }, { O_ROADNE, "Northeast" },
            { O_ROADSE, "Southeast" }, { O_ROADS,  "South"     },
            { O_ROADSW, "Southwest" }, { O_ROADNW, "Northwest" },
        };

        int num = 9600;
        for (const auto& road : roads)
            world.add_quest(Quest::LOCAL_BUILD_ROAD, road.type, world.two_hexes, num++);

        const map<int, string> desc = world.descriptions();
        num = 9600;
        for (const auto& road : roads) {
            if (!desc.count(num)) {
                expect(false) << "the report must carry the road quests";
                ++num;
                continue;
            }
            const string& text = desc.at(num++);
            expect(text.find(string("Build ") + ObjectDefs[road.type].name + " (" +
                             road.direction + ") in " + world.two_hexes->name + " toward " +
                             world.road_destination + ".") != string::npos)
                << ObjectDefs[road.type].name << ": exact name, full direction and destination";
        }
    };
};

ut::suite<"QuestConstructionGazette"> quest_construction_gazette_suite = [] {
    using namespace ut;

    // -----------------------------------------------------------------------
    // Every objective has its own Gazette line, naming the settlement and the
    // building. Construction rewards keep their score.
    // -----------------------------------------------------------------------
    "every construction type has its own Gazette line"_test = [] {
        set<string> lines;

        for (const GazetteType& type : kGazetteTypes) {
            QuestCompletedFact fact;
            fact.subtype    = type.subtype;
            fact.settlement = kNoticeTown;
            if (type.subtype == Quest::LOCAL_BUILD_STRUCTURE)
                fact.building_name = ObjectDefs[type.building].name;

            list<Event> events;
            fact.GetEvents(events);
            expect(events.size() == 1_ul)
                << ObjectDefs[type.building].name << " must publish one Gazette event";
            if (events.empty()) continue;

            const Event& event = events.front();
            expect(event.category == EVENT_QUEST_COMPLETED);
            expect(event.score == 30) << "construction rewards keep their score";
            expect(event.text.find(kNoticeTown) != string::npos)
                << "the Gazette line names the settlement";
            expect(event.text.find(type.fragment) != string::npos)
                << ObjectDefs[type.building].name
                << " must use the approved Gazette line, not a generic one";
            lines.insert(event.text);
        }
        expect(lines.size() == 14_ul)
            << "the fourteen objectives must not share one generic line";
    };

    // -----------------------------------------------------------------------
    // The Town Hall has five Gazette lines chosen by the completed quest's
    // number modulo five, zero-based. A freshly built fact defaults to number
    // zero, so an unnumbered completion still announces line one.
    // -----------------------------------------------------------------------
    "the Town Hall Gazette rotates five lines by quest number"_test = [] {
        const auto line_for = [](int quest_num) -> string {
            QuestCompletedFact fact;
            fact.subtype    = Quest::LOCAL_BUILD_TOWN_HALL;
            fact.settlement = kNoticeTown;
            fact.quest_num  = quest_num;
            list<Event> events;
            fact.GetEvents(events);
            if (events.empty()) return string{};
            expect(events.front().category == EVENT_QUEST_COMPLETED);
            expect(events.front().score == 30) << "construction rewards keep their score";
            return events.front().text;
        };

        set<string> lines;
        for (int n = 0; n < 5; ++n) {
            const string text = line_for(n);
            expect(!text.empty()) << "every Town Hall quest number must publish once";
            if (text.empty()) continue;
            expect(text.find(kNoticeTown) != string::npos)
                << "the Gazette line names the settlement";
            expect(text.find("Town Hall") != string::npos)
                << "the Gazette line names the hall";
            expect(text.find(kTownHallGazetteFragments[n]) != string::npos)
                << "quest number " << n << " must select Gazette line " << (n + 1);
            lines.insert(text);
        }
        expect(lines.size() == 5u) << "the five Town Hall Gazette lines must differ";

        // Zero-based modulo: the same residue repeats a whole cycle later.
        expect(line_for(0) == line_for(5)) << "quest number modulo five selects the line";
        expect(line_for(3) == line_for(8));

        QuestCompletedFact fresh;
        expect(fresh.quest_num == 0) << "quest_num defaults to zero";
        list<Event> fresh_events;
        fresh.subtype    = Quest::LOCAL_BUILD_TOWN_HALL;
        fresh.settlement = kNoticeTown;
        fresh.GetEvents(fresh_events);
        expect(fresh_events.size() == 1u) << "a default fact still publishes one line";
        if (!fresh_events.empty())
            expect(fresh_events.front().text == line_for(0))
                << "a default fact announces line one";
    };

    // -----------------------------------------------------------------------
    // The two mount structures are called out explicitly: both have their own
    // Gazette line and settlement, and neither falls through to a generic one.
    // -----------------------------------------------------------------------
    "the Gazette announces Stables and Oasis separately"_test = [] {
        const auto line_for = [](int building) -> string {
            QuestCompletedFact fact;
            fact.subtype       = Quest::LOCAL_BUILD_STRUCTURE;
            fact.settlement    = kNoticeTown;
            fact.building_name = ObjectDefs[building].name;
            list<Event> events;
            fact.GetEvents(events);
            return events.empty() ? string{} : events.front().text;
        };

        const string stables = line_for(O_STABLE);
        const string oasis   = line_for(O_OASIS);

        expect(stables.find("Stables") != string::npos);
        expect(stables.find(kNoticeTown) != string::npos);
        expect(oasis.find("Oasis") != string::npos);
        expect(oasis.find(kNoticeTown) != string::npos);
        expect(stables != oasis) << "Stables and Oasis need distinct Gazette lines";
    };
};

namespace {

// Isolate each delivery pool. Trade-only fixtures must not pick up enabled tools.
struct ScopedOfferItems {
    vector<pair<int, int>> old;

    explicit ScopedOfferItems(std::initializer_list<int> offerable) {
        for (int item = 0; item < NITEMS; ++item) {
            auto& def = ItemDefs[item];
            if (!IsDeliveryItem(item)) continue;
            old.emplace_back(item, def.flags);
            if (std::find(offerable.begin(), offerable.end(), item) == offerable.end()) {
                def.flags |= ItemType::DISABLED;
            } else {
                def.flags &= ~(ItemType::DISABLED | ItemType::NOMARKET |
                               ItemType::CANTGIVE | ItemType::NOTRANSPORT);
            }
        }
    }

    ~ScopedOfferItems() {
        for (const auto& [item, flags] : old) ItemDefs[item].flags = flags;
    }
};

struct DeliveryWorld {
    UnitTestHelper helper;
    ARegion *city = nullptr;
    ARegion *other = nullptr;
    Unit *mayor = nullptr;

    DeliveryWorld() {
        helper.initialize_game();
        helper.setup_turn();
        helper.game_object().worldId = std::string(quest_gen().delivery.world);
        city = helper.get_region(0, 0, 0);
        other = helper.get_region(1, 1, 0);
        mayor = add_issuer(city);
    }

    Unit *add_issuer(ARegion *region) {
        Unit *issuer = make_mayor_site(helper, region, TIER_VILLAGE).second;
        helper.clear_domain_monsters(region);
        for (int id : helper.compute_mayor_domain(region)) {
            ARegion *r = helper.get_regions().GetRegion(id);
            if (!r) continue;
            block_infrastructure(helper, r);
            block_roads(helper, r);
        }
        for (const auto market : region->markets) delete market;
        region->markets.clear();
        return issuer;
    }

    void generate() { helper.run_generate_quests_for_all_mayors(); }

    vector<shared_ptr<Quest>> offers(ARegion *issuer) const {
        vector<shared_ptr<Quest>> out;
        for (const auto& q : quests)
            if (q->scope == Quest::SCOPE_LOCAL && q->subtype == Quest::LOCAL_DELIVER &&
                q->issuer_region == issuer->num) out.push_back(q);
        return out;
    }
};

} // namespace

ut::suite<"QuestGenerationDelivery"> quest_generation_delivery_suite = [] {
    using namespace ut;

    "Delivery opt-in and market filters use player BUY supply only"_test = [] {
        DeliveryWorld w;
        ScopedOfferItems only_wine{I_WINE};
        expect(w.mayor != nullptr);
        if (!w.mayor) return;
        auto& game = w.helper.game_object();
        auto *supply = new Market(Market::MarketType::M_BUY, I_WINE, 100000, 0, 0, 10000, 0, 20);
        w.city->markets.push_back(supply);
        w.city->markets.push_back(new Market(Market::MarketType::M_SELL, I_WINE, 5, 800, 0, 10000, 0, 800));

        for (const char* off : {"none", "arcanum", "delivery-test-other"}) {
            game.worldId = off;
            w.generate();
            expect(w.offers(w.city).empty());
            expect(game.delivery_offer_history.empty());
        }
        game.worldId = std::string(quest_gen().delivery.world);
        for (int amount : {-1, 1}) {
            supply->amount = amount;
            w.generate();
            expect(w.offers(w.city).empty());
        }
        supply->amount = 0;
        const int flags = ItemDefs[I_WINE].flags;
        for (const int blocked : {ItemType::DISABLED, ItemType::NOMARKET,
                                  ItemType::CANTGIVE, ItemType::NOTRANSPORT}) {
            ItemDefs[I_WINE].flags = flags | blocked;
            w.generate();
            expect(w.offers(w.city).empty());
            expect(game.delivery_offer_history.empty());
        }
        ItemDefs[I_WINE].flags = flags;
        const auto rng_before = rng::generator();
        w.generate();
        expect(rng::generator() == rng_before) << "one eligible item needs no draw";
        const auto offers = w.offers(w.city);
        expect(offers.size() == 1_ul);
        if (offers.size() != 1) return;
        const auto& q = offers.front();
        expect(q->delivery_item == I_WINE);
        expect(q->delivery_amount == 13_i) << "base BUY price 80, not a local market price";
        expect(q->created_turn == w.helper.turn_number());
        expect(q->expires_turn == q->created_turn + quest_gen().delivery.ttl);
        expect(q->tokens == quest_gen().delivery.tokens);

        w.generate();
        expect(w.offers(w.city).size() == 1_ul);
        expect(game.delivery_offer_history.at(w.city->num) == vector<int>{I_WINE});

        Unit *other_mayor = w.add_issuer(w.other);
        expect(other_mayor != nullptr);
        if (!other_mayor) return;
        w.generate();
        expect(w.offers(w.city).size() == 1_ul);
        expect(w.offers(w.other).size() == 1_ul) << "the same item is available to a different city";
    };

    "Each tool uses a fixed batch and a lone candidate needs no random draw"_test = [] {
        DeliveryWorld w;
        expect(w.mayor != nullptr);
        if (!w.mayor) return;
        for (const int item : {I_PICK, I_HAMMER, I_AXE, I_SPEAR, I_SPINNING, I_NET, I_LASSO, I_BAG}) {
            ScopedOfferItems one_tool{item};
            quests = QuestList{};
            const auto before = rng::generator();
            w.generate();
            const auto offers = w.offers(w.city);
            expect(offers.size() == 1_ul) << item;
            if (offers.size() != 1) return;
            expect(offers.front()->delivery_item == item);
            expect(offers.front()->delivery_amount == 20_i);
            expect(offers.front()->tokens == 1_i);
            expect(rng::generator() == before) << item;
        }
    };

    "A local BUY supply blocks a tool only at posting; SELL demand does not"_test = [] {
        DeliveryWorld w;
        ScopedOfferItems only_nets{I_NET};
        expect(w.mayor != nullptr);
        if (!w.mayor) return;
        auto *supply = new Market(Market::MarketType::M_BUY, I_NET, 120, 1, 0, 10000, 0, 30);
        w.city->markets.push_back(supply);
        w.city->markets.push_back(new Market(Market::MarketType::M_SELL, I_NET, 50, 20, 0, 10000, 0, 30));
        for (const int amount : {1, -1}) {
            supply->amount = amount;
            w.generate();
            expect(w.offers(w.city).empty());
        }
        supply->amount = 0;
        w.generate();
        expect(w.offers(w.city).size() == 1_ul);
        supply->amount = 30;
        w.helper.setup_turn();
        Faction *f = w.helper.create_faction("Net makers");
        Unit *u = w.helper.create_unit(f, w.city);
        w.mayor->faction->set_attitude(f->num, AttitudeType::NEUTRAL);
        u->items.SetNum(I_NET, 25);
        const int silver = u->GetMoney();
        stringstream in;
        in << "#atlantis " << f->num << "\nunit " << u->num << "\nDELIVER 25 NET\n#end\n";
        w.helper.parse_orders(f->num, in);
        w.helper.game_object().RunDeliverOrders();
        expect(u->items.GetNum(I_NET) == 5_i);
        expect(u->items.GetNum(I_BOUNTY) == 1_i);
        expect(u->GetMoney() == silver);
        expect(w.offers(w.city).empty());
    };

    "Two mayors share a single active tool offer per city, not per item"_test = [] {
        DeliveryWorld w;
        expect(w.mayor != nullptr);
        if (!w.mayor) return;
        w.helper.create_building(w.city, nullptr, O_TOWN_HALL);
        Object *second_hall = w.city->objects.back();
        second_hall->incomplete = 0;
        w.helper.spawn_mayor(w.city, second_hall);
        Unit *second = second_hall->GetOwner();
        expect(second != nullptr && second != w.mayor);
        if (!second || second == w.mayor) return;
        second->items.SetNum(I_CORNUCOPIA, 1);
        Unit *other = w.add_issuer(w.other);
        expect(other != nullptr);
        if (!other) return;
        {
            ScopedOfferItems only_tools{I_PICK, I_AXE, I_NET};
            w.generate();
            w.generate();
            expect(w.offers(w.city).size() == 1_ul);
            expect(w.offers(w.other).size() == 1_ul);
        }
        ScopedOfferItems with_trade{I_PICK, I_AXE, I_NET, I_WINE};
        w.generate();
        const auto offers = w.offers(w.city);
        expect(offers.size() == 2_ul);
        expect(std::count_if(offers.begin(), offers.end(), [](const auto& q) {
            return q->delivery_item == I_WINE;
        }) == 1);
    };

    "Delivery chooses the family before applying the city's 3 to 1 weights"_test = [] {
        DeliveryWorld w;
        ScopedOfferItems mixed{I_WINE, I_PICK, I_HAMMER};
        expect(w.mayor != nullptr);
        if (!w.mayor) return;
        bool saw_trade = false;
        bool saw_tool = false;
        for (int seed = 1; seed <= 64; ++seed) {
            quests = QuestList{};
            for (int i = 1; i < tier_rules(TIER_VILLAGE).active_cap; ++i)
                make_issued_road_quest(9000 + i, w.mayor->num, w.city, O_ROADN);
            w.helper.game_object().delivery_offer_history[w.city->num] = {I_PICK};
            rng::seed_random(seed);
            const bool tool = rng::get_random(100) < 25;
            const int expected = tool ? (rng::get_random(4) == 0 ? I_PICK : I_HAMMER) : I_WINE;
            saw_tool |= tool;
            saw_trade |= !tool;
            rng::seed_random(seed);
            w.generate();
            const auto offers = w.offers(w.city);
            expect(offers.size() == 1_ul);
            if (offers.size() != 1) return;
            expect(offers.front()->delivery_item == expected) << seed;
        }
        expect(saw_tool && saw_trade);
    };

    "Two mayors cannot double-post one good and orphan removal is not expiry"_test = [] {
        DeliveryWorld w;
        ScopedOfferItems only_wine{I_WINE};
        expect(w.mayor != nullptr);
        if (!w.mayor) return;
        w.helper.create_building(w.city, nullptr, O_TOWN_HALL);
        Object *second_hall = w.city->objects.back();
        second_hall->incomplete = 0;
        w.helper.spawn_mayor(w.city, second_hall);
        Unit *second = second_hall->GetOwner();
        expect(second != nullptr && second != w.mayor);
        if (!second || second == w.mayor) return;
        second->items.SetNum(I_CORNUCOPIA, 1);

        w.generate();
        const auto first = w.offers(w.city);
        expect(first.size() == 1_ul);
        if (first.size() != 1) return;
        Unit *issuer = first.front()->issuer_unit == w.mayor->num ? w.mayor : second;
        issuer->SetMen(I_LEADERS, 0);
        w.helper.run_expire_local_quests();
        expect(w.offers(w.city).empty());
        w.generate();
        const auto replacement = w.offers(w.city);
        expect(replacement.size() == 1_ul);
        if (replacement.size() != 1) return;
        expect(replacement.front()->issuer_unit != issuer->num);
    };

    "Expiry blocks this good in the closing city only through this turn"_test = [] {
        DeliveryWorld w;
        ScopedOfferItems only_wine{I_WINE};
        expect(w.mayor != nullptr);
        if (!w.mayor) return;
        w.generate();
        const auto original = w.offers(w.city);
        expect(original.size() == 1_ul);
        if (original.size() != 1) return;
        for (int i = 0; i < quest_gen().delivery.ttl; ++i) w.helper.setup_turn();
        const int closing = w.helper.turn_number();
        expect(original.front()->expires_turn == closing);
        Unit *other_mayor = w.add_issuer(w.other);
        expect(other_mayor != nullptr);
        if (!other_mayor) return;
        w.helper.run_expire_local_quests();
        w.generate();
        expect(w.offers(w.city).empty());
        expect(w.offers(w.other).size() == 1_ul);
        expect(w.helper.game_object().delivery_offer_history.at(w.city->num) == vector<int>{I_WINE});

        w.helper.setup_turn();
        w.generate();
        const auto repost = w.offers(w.city);
        expect(repost.size() == 1_ul);
        if (repost.size() != 1) return;
        expect(repost.front()->num != original.front()->num);
        expect(repost.front()->created_turn == closing + 1);
    };

    "Successful delivery on the expiry turn suppresses reposting that turn"_test = [] {
        DeliveryWorld w;
        ScopedOfferItems only_wine{I_WINE};
        expect(w.mayor != nullptr);
        if (!w.mayor) return;
        w.generate();
        const auto original = w.offers(w.city);
        expect(original.size() == 1_ul);
        if (original.size() != 1) return;
        for (int i = 0; i < quest_gen().delivery.ttl; ++i) w.helper.setup_turn();

        Faction *f = w.helper.create_faction("Supplier");
        Unit *u = w.helper.create_unit(f, w.city);
        w.mayor->faction->set_attitude(f->num, AttitudeType::NEUTRAL);
        u->items.SetNum(I_WINE, 13);
        stringstream in;
        in << "#atlantis " << f->num << "\nunit " << u->num << "\nDELIVER 13 WINE\n#end\n";
        w.helper.parse_orders(f->num, in);
        w.helper.game_object().RunDeliverOrders();
        expect(u->items.GetNum(I_BOUNTY) == 1_i);
        expect(u->items.GetNum(I_WINE) == 0_i);

        w.helper.run_expire_local_quests();
        w.generate();
        expect(w.offers(w.city).empty()) << "completion, not expiry, made this product unavailable";
        w.helper.setup_turn();
        w.generate();
        expect(w.offers(w.city).size() == 1_ul);
    };

    "Delivery keeps a city-local 3 to 1 draw and remembers six distinct issues"_test = [] {
        DeliveryWorld w;
        expect(w.mayor != nullptr);
        if (!w.mayor) return;
        auto& history = w.helper.game_object().delivery_offer_history;
        const int id = w.city->num;
        {
            ScopedOfferItems two_goods{I_WINE, I_SILK};
            // Leave exactly one slot. With all existing bounties in Infrastructure,
            // Economy draws first; its RNG call can be checked against the exact roll.
            for (int seed = 1; seed <= 32; ++seed) {
                quests = QuestList{};
                for (int i = 1; i < tier_rules(TIER_VILLAGE).active_cap; ++i)
                    make_issued_road_quest(9000 + i, w.mayor->num, w.city, O_ROADN);
                history[id] = {I_WINE};
                rng::seed_random(seed);
                const int roll = rng::get_random(4);
                rng::seed_random(seed);
                w.generate();
                const auto picked = w.offers(w.city);
                expect(picked.size() == 1_ul);
                if (picked.size() != 1) return;
                expect(picked.front()->delivery_item == (roll == 0 ? I_WINE : I_SILK)) << seed;
                expect(count_mayor_quests(w.mayor->num) == tier_rules(TIER_VILLAGE).active_cap);
            }
        }
        quests = QuestList{};
        history[id] = {I_IVORY, I_WINE, I_PEARL, I_JEWELRY, I_FIGURINES, I_CAVIAR};
        history[w.other->num] = {I_SILK};
        {
            ScopedOfferItems only_wine{I_WINE};
            w.generate();
            expect(history[id] == (vector<int>{I_IVORY, I_PEARL, I_JEWELRY, I_FIGURINES, I_CAVIAR, I_WINE}));
        }
        {
            ScopedOfferItems only_spices{I_SPICES};
            w.generate();
            expect(history[id] == (vector<int>{I_PEARL, I_JEWELRY, I_FIGURINES, I_CAVIAR, I_WINE, I_SPICES}));
        }
        expect(history[w.other->num] == vector<int>{I_SILK});
    };

    "Only factions that discover the delivery notice see its JSON terms and text"_test = [] {
        DeliveryWorld w;
        ScopedOfferItems only_wine{I_WINE};
        expect(w.mayor != nullptr);
        if (!w.mayor) return;
        w.generate();
        const auto offers = w.offers(w.city);
        expect(offers.size() == 1_ul);
        if (offers.size() != 1) return;
        const int id = offers.front()->num;

        Faction *reader = w.helper.create_faction("Reader");
        Faction *outsider = w.helper.create_faction("Outsider");
        w.helper.get_first_unit(outsider)->MoveUnit(w.other->GetDummy());
        w.helper.run_update_quest_awareness();
        expect(reader->known_local_quests.contains(id));
        expect(!outsider->known_local_quests.contains(id));
        w.helper.setup_reports();
        const auto report_for = [&](Faction *f) {
            json report;
            f->build_json_report(report, &w.helper.game_object(), nullptr);
            return report;
        };
        const auto text_for = [](const json& report) {
            stringstream out;
            TextReportGenerator{}.output(out, report, false);
            return out.str();
        };

        const auto visible = report_for(reader);
        const auto hidden = report_for(outsider);
        const auto& local = visible.at("bounty_quests").at("local");
        const auto it = std::find_if(local.begin(), local.end(),
            [id](const json& q) { return q.value("num", -1) == id; });
        expect(it != local.end());
        if (it == local.end()) return;
        expect((*it)["item"] == "WINE");
        expect((*it)["amount"] == 13);
        expect((*it)["tokens"] == 1);
        expect((*it)["expires"]["turn"] == offers.front()->expires_turn);
        expect((*it)["description"].get<string>().find("before movement") != string::npos);
        expect(text_for(visible).find("Order: DELIVER 13 WINE\n") != string::npos);

        const auto& hidden_local = hidden.at("bounty_quests").at("local");
        expect(std::none_of(hidden_local.begin(), hidden_local.end(),
            [id](const json& q) { return q.value("num", -1) == id || q.contains("item") || q.contains("amount"); }));
        expect(text_for(hidden).find("Order: DELIVER") == string::npos);
    };

    "Delivery notices rotate item copy and fallback without reparsing the town"_test = [] {
        DeliveryWorld w;
        expect(w.city != nullptr && w.city->town != nullptr);
        if (!w.city || !w.city->town) return;
        w.city->town->name = "Testburg {town}";
        Faction *reader = w.helper.create_faction("Notice reader");
        w.helper.setup_reports();

        struct Sample {
            int item;
            const char *code;
            vector<string> prefixes;
        };
        const Sample samples[] = {
            {I_WINE, "WINE", {
                "The guildmaster of Testburg {town} is to be married. The wedding list runs to three pages;",
                "The vintners of Testburg {town} tested the last cask",
                "The innkeepers of Testburg {town} counted their casks twice"
            }},
            {I_FIGURINES, "FIGU", {
                "The children of Testburg {town} have been playing",
                "The tabletop in the common room at Testburg {town} has a game board"
            }},
            {I_GEMS, "GEM", {
                "The guild of jewellers in Testburg {town} has set an exam",
                "The goldsmith of Testburg {town} has laid out a dozen empty settings"
            }},
            {I_TAROTCARDS, "TARO", {
                "A merchant laid an empty sample box on the council table in Testburg {town}.",
                "The market clerk of Testburg {town} has left a line open",
                "There is room on the shelves in Testburg {town}"
            }}
        };

        // These report-only fixtures test existing or future trade goods;
        // the synthetic TARO entry does not change item eligibility.
        map<int, std::pair<const char *, string>> expected;
        int first = 120;
        for (const auto& sample : samples) {
            for (std::size_t i = 0; i <= sample.prefixes.size(); ++i) {
                auto q = make_shared<Quest>();
                q->num = first + static_cast<int>(i);
                q->scope = Quest::SCOPE_LOCAL;
                q->subtype = Quest::LOCAL_DELIVER;
                q->issuer_region = w.city->num;
                q->delivery_item = sample.item;
                q->delivery_amount = 13;
                q->created_turn = 4;
                q->expires_turn = 10; // Ordinary month: exercise the base notice bank.
                q->tokens = 1;
                quests.push_back(q);
                reader->known_local_quests.insert(q->num);
                expected.emplace(q->num, std::make_pair(sample.code, sample.prefixes[i % sample.prefixes.size()]));
            }
            first += 12; // Start at residue zero for both two- and three-variant sets.
        }

        json report;
        reader->build_json_report(report, &w.helper.game_object(), nullptr);
        const auto& local = report.at("bounty_quests").at("local");
        expect(local.size() == expected.size());
        for (const auto& entry : local) {
            const auto num = entry.at("num").get<int>();
            const auto it = expected.find(num);
            expect(it != expected.end()) << num;
            if (it == expected.end()) continue;
            const auto description = entry.at("description").get<string>();
            expect(description.starts_with(it->second.second)) << num;
            expect(description.find(" to Testburg {town}. Submit a complete batch before movement;") != string::npos);
            expect(entry.at("item") == it->second.first);
            expect(entry.at("amount") == 13);
        }
    };

    "All eight tools have five distinct notices, stable terms and a copyable order"_test = [] {
        DeliveryWorld w;
        expect(w.city != nullptr && w.city->town != nullptr);
        if (!w.city || !w.city->town) return;
        w.city->town->name = "Toolford";
        Faction *reader = w.helper.create_faction("Tool supplier");
        w.helper.setup_reports();
        const pair<int, string> tools[] = {
            {I_PICK, "PICK"}, {I_HAMMER, "HAMM"}, {I_AXE, "AXE"}, {I_SPEAR, "SPEA"},
            {I_SPINNING, "SPIN"}, {I_NET, "NET"}, {I_LASSO, "LASS"}, {I_BAG, "BAG"}
        };
        map<int, string> expected;
        int first = 500;
        for (const auto& [item, code] : tools) {
            // Include the first repeat. Each group starts at residue zero modulo five.
            for (int i = 0; i <= 5; ++i) {
                auto q = make_shared<Quest>();
                q->num = first + i;
                q->scope = Quest::SCOPE_LOCAL;
                q->subtype = Quest::LOCAL_DELIVER;
                q->issuer_region = w.city->num;
                q->delivery_item = item;
                q->delivery_amount = 20;
                q->created_turn = 4;
                q->expires_turn = 10;
                q->tokens = 1;
                quests.push_back(q);
                reader->known_local_quests.insert(q->num);
                expected.emplace(q->num, code);
            }
            first += 10;
        }
        json report;
        reader->build_json_report(report, &w.helper.game_object(), nullptr);
        const auto& local = report.at("bounty_quests").at("local");
        expect(local.size() == expected.size());
        map<int, string> stories;
        std::set<string> unique;
        for (const auto& entry : local) {
            const int id = entry.at("num").get<int>();
            const auto it = expected.find(id);
            expect(it != expected.end()) << id;
            if (it == expected.end()) continue;
            expect(entry.at("item") == it->second);
            expect(entry.at("amount") == 20);
            expect(entry.at("tokens") == 1);
            const string text = entry.at("description").get<string>();
            const auto split = text.find("Bring ");
            expect(split != string::npos) << id;
            if (split == string::npos) continue;
            const string story = text.substr(0, split);
            expect(story.find("Toolford") != string::npos) << id;
            expect(story.find("{town}") == string::npos) << id;
            stories.emplace(id, story);
            unique.insert(story);
        }
        expect(unique.size() == 40_ul);
        for (int id = 500; id < first; id += 10)
            expect(stories.at(id) == stories.at(id + 5)) << id;
        stringstream out;
        TextReportGenerator{}.output(out, report, false);
        const string text = out.str();
        for (const auto& tool : tools)
            expect(text.find("Order: DELIVER 20 " + tool.second + "\n") != string::npos) << tool.second;
    };

    "Delivery season uses the deadline month and keeps the base copy available"_test = [] {
        DeliveryWorld w;
        expect(w.city != nullptr && w.city->town != nullptr);
        if (!w.city || !w.city->town) return;
        w.city->town->name = "Seasonburg";
        Faction *reader = w.helper.create_faction("Seasonal notice reader");
        w.helper.setup_reports();
        auto &game = w.helper.game_object();

        constexpr int jan = 13;  // January, year 2.
        constexpr int jul = 19;  // July, year 2.
        constexpr int aug = 20;
        const char *fallback = "A merchant laid an empty sample box on the council table in Seasonburg.";
        struct Sample {
            int num, item, expires;
            const char *prefix;
        };
        const Sample samples[] = {
            {123, I_WINE, jan, "The steward of Seasonburg is laying in wine for the winter feast."},
            {124, I_WINE, jan, "The guildmaster of Seasonburg is to be married."},
            {127, I_WINE, jul, "The innkeepers of Seasonburg have written a toast for the summer fair."},
            {131, I_WINE, aug, "The innkeepers of Seasonburg counted their casks twice"},
            {135, I_WINE,   0, "The guildmaster of Seasonburg is to be married."},
            {139, I_WINE,  -1, "The vintners of Seasonburg tested the last cask"},
            {140, I_CHOCOLATE, jan, "The confectioners of Seasonburg mean to make chocolate stars"},
            {143, I_CHOCOLATE, jul, "The cooks of Seasonburg have offered a prize for the best chocolate cake"},
            {146, I_ROSES, jul, "The guilds of Seasonburg have promised a wreath of roses"},
            {149, I_ROSES, jan, "The candlemakers of Seasonburg have begun a run of rose-scented wax"},
            {150, I_TAROTCARDS, jan, fallback},
            {153, I_TAROTCARDS, jul, fallback},
            {156, I_TAROTCARDS, aug, fallback}
        };
        for (const auto &sample : samples) {
            auto q = make_shared<Quest>();
            q->num = sample.num;
            q->scope = Quest::SCOPE_LOCAL;
            q->subtype = Quest::LOCAL_DELIVER;
            q->issuer_region = w.city->num;
            q->delivery_item = sample.item;
            q->delivery_amount = 13;
            q->created_turn = sample.expires > 0 ? sample.expires - 6 : 1;
            q->expires_turn = sample.expires;
            q->tokens = 1;
            quests.push_back(q);
            reader->known_local_quests.insert(q->num);
        }
        const auto local_report = [&](int year, int month) {
            game.year = year;
            game.month = month;
            json report;
            reader->build_json_report(report, &game, nullptr);
            return report.at("bounty_quests").at("local").get<json::array_t>();
        };
        const auto december_report = local_report(1, 11);
        expect(december_report == local_report(2, 0));
        expect(december_report == local_report(2, 6));
        for (const auto &sample : samples) {
            const auto it = std::find_if(december_report.begin(), december_report.end(),
                [&](const json &entry) { return entry.at("num").get<int>() == sample.num; });
            expect(it != december_report.end()) << sample.num;
            if (it == december_report.end()) continue;
            expect(it->at("description").get<string>().starts_with(sample.prefix)) << sample.num;
            expect(it->contains("expires") == (sample.expires > 0));
            if (sample.expires > 0) expect(it->at("expires").at("turn") == sample.expires);
        }
    };
};
