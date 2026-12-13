// unittest/quest_completion_test.cpp
// Tests for quest completion hooks: check_kill_target, check_road_quest,
// check_tower_quest, check_inn_quest.
// Verifies that completing a quest gives I_BOUNTY, fills quest_rewards string,
// updates faction quest_debts, and removes the quest from the active list.

#include "external/boost/ut.hpp"
#include "game.h"
#include "gamedata.h"
#include "quests.h"
#include "quest_data.h"
#include "items.h"
#include "testhelper.hpp"

namespace ut = boost::ut;
using namespace std;

namespace {

// Build a minimal LOCAL_HUNT quest targeting `target_unit` with given tokens.
// Returns the created quest (already pushed to global `quests`).
shared_ptr<Quest> make_hunt_quest(int target_num, int issuer_region, int tokens,
                                   const string& settlement_name = "Testburg")
{
    auto q = make_shared<Quest>();
    q->num           = 999;
    q->type          = -1;
    q->scope         = Quest::SCOPE_LOCAL;
    q->subtype       = Quest::LOCAL_HUNT;
    q->tokens        = tokens;
    q->issuer_unit   = 0;
    q->issuer_region = issuer_region;
    q->created_turn  = 1;
    q->expires_turn  = 13;
    q->target        = target_num;
    q->regionname    = settlement_name;
    quests.push_back(q);
    return q;
}

// Build a LOCAL_BUILD_ROAD quest for region `regionnum`, road `road_type`.
shared_ptr<Quest> make_road_quest(int regionnum, int road_type, int issuer_region,
                                   int tokens, const string& settlement_name = "Testburg")
{
    auto q = make_shared<Quest>();
    q->num           = 998;
    q->type          = -1;
    q->scope         = Quest::SCOPE_LOCAL;
    q->subtype       = Quest::LOCAL_BUILD_ROAD;
    q->tokens        = tokens;
    q->issuer_unit   = 0;
    q->issuer_region = issuer_region;
    q->created_turn  = 1;
    q->expires_turn  = 13;
    q->target        = -1;
    q->regionnum     = regionnum;
    q->building      = road_type;
    q->regionname    = settlement_name;
    quests.push_back(q);
    return q;
}

// Build a LOCAL_BUILD_TOWER quest for region `regionnum`.
shared_ptr<Quest> make_tower_quest(int regionnum, int issuer_region, int tokens,
                                    const string& settlement_name = "Testburg")
{
    auto q = make_shared<Quest>();
    q->num           = 997;
    q->type          = -1;
    q->scope         = Quest::SCOPE_LOCAL;
    q->subtype       = Quest::LOCAL_BUILD_TOWER;
    q->tokens        = tokens;
    q->issuer_unit   = 0;
    q->issuer_region = issuer_region;
    q->created_turn  = 1;
    q->expires_turn  = 13;
    q->target        = -1;
    q->regionnum     = regionnum;
    q->building      = O_TOWER;
    q->regionname    = settlement_name;
    quests.push_back(q);
    return q;
}

// Build a LOCAL_BUILD_INN quest for region `regionnum`.
shared_ptr<Quest> make_inn_quest(int regionnum, int issuer_region, int tokens,
                                  const string& settlement_name = "Testburg")
{
    auto q = make_shared<Quest>();
    q->num           = 996;
    q->type          = -1;
    q->scope         = Quest::SCOPE_LOCAL;
    q->subtype       = Quest::LOCAL_BUILD_INN;
    q->tokens        = tokens;
    q->issuer_unit   = 0;
    q->issuer_region = issuer_region;
    q->created_turn  = 1;
    q->expires_turn  = 13;
    q->target        = -1;
    q->regionnum     = regionnum;
    q->building      = O_INN;
    q->regionname    = settlement_name;
    quests.push_back(q);
    return q;
}

} // namespace

// ---------------------------------------------------------------------------

ut::suite<"QuestCompletion"> quest_completion_suite = [] {
    using namespace ut;

    // -----------------------------------------------------------------------
    // Test 1: check_kill_target — injects I_BOUNTY into spoils and erases quest
    // -----------------------------------------------------------------------
    "check_kill_target injects bounty into spoils and removes quest"_test = [] {
        UnitTestHelper helper;
        helper.initialize_game();
        helper.setup_turn();

        ARegion *r = helper.get_region(0, 0, 0);

        // "Dead" monster unit — the one targeted by the quest.
        Faction *mf = helper.get_faction(helper.get_monfaction());
        Unit *monster = helper.create_unit(mf, r);
        monster->type = U_WMON;
        monster->items.SetNum(I_WOLF, 3);

        // Player unit as the "killer" (not used by check_kill_target directly).
        Faction *fac = helper.create_faction("Hunters");
        Unit *killer = helper.create_unit(fac, r);
        (void)killer;

        // Inject quest targeting the monster.
        make_hunt_quest(monster->num, r->num, 2, "Testburg");
        expect(quests.size() == 1_ul) << "quest must exist before completion";

        ItemList spoils;
        string quest_rewards;
        int issuer_region = -1;

        int result = quests.check_kill_target(monster, spoils, &quest_rewards, &issuer_region);

        expect(result == 1) << "check_kill_target must return 1 on match";
        expect(spoils.GetNum(I_BOUNTY) == 2) << "spoils must contain 2 I_BOUNTY tokens";
        expect(!quest_rewards.empty()) << "quest_rewards must be non-empty";
        expect(quest_rewards.find("Bounty Token") != string::npos)
            << "quest_rewards must mention Bounty Token";
        expect(issuer_region == r->num) << "issuer_region must be filled";
        expect(quests.size() == 0_ul) << "quest must be removed after completion";
    };

    // -----------------------------------------------------------------------
    // Test 2: check_kill_target — no match returns 0 and leaves quest intact
    // -----------------------------------------------------------------------
    "check_kill_target returns 0 on unit num mismatch"_test = [] {
        UnitTestHelper helper;
        helper.initialize_game();
        helper.setup_turn();

        ARegion *r = helper.get_region(0, 0, 0);
        Faction *mf = helper.get_faction(helper.get_monfaction());
        Unit *monster = helper.create_unit(mf, r);
        Unit *other   = helper.create_unit(mf, r);

        // Quest targets `monster`, but we call with `other`.
        make_hunt_quest(monster->num, r->num, 1);
        expect(quests.size() == 1_ul);

        ItemList spoils;
        string quest_rewards;
        int result = quests.check_kill_target(other, spoils, &quest_rewards, nullptr);

        expect(result == 0) << "must not match a different unit";
        expect(spoils.GetNum(I_BOUNTY) == 0) << "no bounty for wrong unit";
        expect(quest_rewards.empty()) << "no rewards message for wrong unit";
        expect(quests.size() == 1_ul) << "quest must remain when no match";
    };

    // -----------------------------------------------------------------------
    // Test 3: check_road_quest — builder receives I_BOUNTY and quest is erased
    // -----------------------------------------------------------------------
    "check_road_quest gives bounty to builder and removes quest"_test = [] {
        UnitTestHelper helper;
        helper.initialize_game();
        helper.setup_turn();

        ARegion *r = helper.get_region(0, 0, 0);
        Faction *fac = helper.create_faction("Builders");
        Unit *builder = helper.create_unit(fac, r);

        make_road_quest(r->num, O_ROADSE, r->num, 1, "Testburg");
        expect(quests.size() == 1_ul) << "road quest must exist";

        string quest_rewards;
        int result = quests.check_road_quest(r, O_ROADSE, builder, &quest_rewards,
                                              helper.get_regions());

        expect(result == 1) << "check_road_quest must return 1 on match";
        expect(builder->items.GetNum(I_BOUNTY) == 1) << "builder must receive 1 I_BOUNTY";
        expect(fac->quest_debts.count(r->num) > 0) << "quest_debts must be updated";
        expect(fac->quest_debts.at(r->num) == 1) << "quest_debts must owe 1 token";
        expect(!quest_rewards.empty()) << "quest_rewards must be non-empty";
        expect(quest_rewards.find("Road quest") != string::npos)
            << "quest_rewards must mention Road quest";
        expect(quests.size() == 0_ul) << "quest must be removed after completion";
    };

    // -----------------------------------------------------------------------
    // Test 4: check_road_quest — wrong road type returns 0
    // -----------------------------------------------------------------------
    "check_road_quest returns 0 on road type mismatch"_test = [] {
        UnitTestHelper helper;
        helper.initialize_game();
        helper.setup_turn();

        ARegion *r = helper.get_region(0, 0, 0);
        Faction *fac = helper.create_faction("Builders");
        Unit *builder = helper.create_unit(fac, r);

        make_road_quest(r->num, O_ROADSE, r->num, 1);

        string quest_rewards;
        // Complete a DIFFERENT road type (O_ROADN ≠ O_ROADSE).
        int result = quests.check_road_quest(r, O_ROADN, builder, &quest_rewards,
                                              helper.get_regions());

        expect(result == 0) << "wrong road type must not complete quest";
        expect(builder->items.GetNum(I_BOUNTY) == 0) << "no bounty for wrong road";
        expect(quests.size() == 1_ul) << "quest must remain";
    };

    // -----------------------------------------------------------------------
    // Test 5: check_tower_quest — builder receives I_BOUNTY and quest is erased
    // -----------------------------------------------------------------------
    "check_tower_quest gives bounty to builder and removes quest"_test = [] {
        UnitTestHelper helper;
        helper.initialize_game();
        helper.setup_turn();

        ARegion *r = helper.get_region(0, 0, 0);
        Faction *fac = helper.create_faction("Builders");
        Unit *builder = helper.create_unit(fac, r);

        make_tower_quest(r->num, r->num, 1, "Testburg");
        expect(quests.size() == 1_ul) << "tower quest must exist";

        string quest_rewards;
        int result = quests.check_tower_quest(r, builder, &quest_rewards,
                                               helper.get_regions());

        expect(result == 1) << "check_tower_quest must return 1 on match";
        expect(builder->items.GetNum(I_BOUNTY) == 1) << "builder must receive 1 I_BOUNTY";
        expect(fac->quest_debts.count(r->num) > 0) << "quest_debts must be updated";
        expect(fac->quest_debts.at(r->num) == 1) << "quest_debts must owe 1 token";
        expect(!quest_rewards.empty()) << "quest_rewards must be non-empty";
        expect(quest_rewards.find("Tower quest") != string::npos)
            << "quest_rewards must mention Tower quest";
        expect(quests.size() == 0_ul) << "quest must be removed after completion";
    };

    // -----------------------------------------------------------------------
    // Test 6: check_tower_quest — wrong region returns 0
    // -----------------------------------------------------------------------
    "check_tower_quest returns 0 on region mismatch"_test = [] {
        UnitTestHelper helper;
        helper.initialize_game();
        helper.setup_turn();

        ARegion *r0 = helper.get_region(0, 0, 0);
        ARegion *r1 = helper.get_region(1, 1, 0);
        Faction *fac = helper.create_faction("Builders");
        Unit *builder = helper.create_unit(fac, r0);

        // Quest is for r1, but builder completes tower in r0.
        if (r1) make_tower_quest(r1->num, r0->num, 1);

        string quest_rewards;
        int result = quests.check_tower_quest(r0, builder, &quest_rewards,
                                               helper.get_regions());

        expect(result == 0) << "different region must not complete quest";
        expect(builder->items.GetNum(I_BOUNTY) == 0) << "no bounty for wrong region";
        if (r1) expect(quests.size() == 1_ul) << "quest must remain";
    };

    // -----------------------------------------------------------------------
    // Test 6.5a: check_inn_quest — builder receives I_BOUNTY and quest is erased
    // -----------------------------------------------------------------------
    "check_inn_quest gives bounty to builder and removes quest"_test = [] {
        UnitTestHelper helper;
        helper.initialize_game();
        helper.setup_turn();

        ARegion *r = helper.get_region(0, 0, 0);
        Faction *fac = helper.create_faction("Builders");
        Unit *builder = helper.create_unit(fac, r);

        make_inn_quest(r->num, r->num, 1, "Testburg");
        expect(quests.size() == 1_ul) << "inn quest must exist";

        string quest_rewards;
        int result = quests.check_inn_quest(r, builder, &quest_rewards,
                                             helper.get_regions());

        expect(result == 1) << "check_inn_quest must return 1 on match";
        expect(builder->items.GetNum(I_BOUNTY) == 1) << "builder must receive 1 I_BOUNTY";
        expect(fac->quest_debts.count(r->num) > 0) << "quest_debts must be updated";
        expect(fac->quest_debts.at(r->num) == 1) << "quest_debts must owe 1 token";
        expect(!quest_rewards.empty()) << "quest_rewards must be non-empty";
        expect(quest_rewards.find("Inn quest") != string::npos)
            << "quest_rewards must mention Inn quest";
        expect(quests.size() == 0_ul) << "quest must be removed after completion";
    };

    // -----------------------------------------------------------------------
    // Test 6.5b: check_inn_quest — wrong region returns 0
    // -----------------------------------------------------------------------
    "check_inn_quest returns 0 on region mismatch"_test = [] {
        UnitTestHelper helper;
        helper.initialize_game();
        helper.setup_turn();

        ARegion *r0 = helper.get_region(0, 0, 0);
        ARegion *r1 = helper.get_region(1, 1, 0);
        Faction *fac = helper.create_faction("Builders");
        Unit *builder = helper.create_unit(fac, r0);

        // Quest is for r1, but builder completes inn in r0.
        if (r1) make_inn_quest(r1->num, r0->num, 1);

        string quest_rewards;
        int result = quests.check_inn_quest(r0, builder, &quest_rewards,
                                             helper.get_regions());

        expect(result == 0) << "different region must not complete quest";
        expect(builder->items.GetNum(I_BOUNTY) == 0) << "no bounty for wrong region";
        if (r1) expect(quests.size() == 1_ul) << "quest must remain";
    };

    // -----------------------------------------------------------------------
    // Test 7: multiple tokens — reward scales correctly
    // -----------------------------------------------------------------------
    "quest reward scales with token count"_test = [] {
        UnitTestHelper helper;
        helper.initialize_game();
        helper.setup_turn();

        ARegion *r = helper.get_region(0, 0, 0);
        Faction *fac = helper.create_faction("Builders");
        Unit *builder = helper.create_unit(fac, r);

        make_tower_quest(r->num, r->num, 5);

        string quest_rewards;
        quests.check_tower_quest(r, builder, &quest_rewards, helper.get_regions());

        expect(builder->items.GetNum(I_BOUNTY) == 5) << "builder must receive 5 I_BOUNTY";
        expect(fac->quest_debts.at(r->num) == 5) << "quest_debts must owe 5 tokens";
        expect(quest_rewards.find("Tokens") != string::npos ||
               quest_rewards.find("tokens") != string::npos)
            << "rewards string must use plural for >1 token";
    };

    // -----------------------------------------------------------------------
    "neither another region nor maintenance earns the Town Hall bounty"_test = [] {
        UnitTestHelper helper;
        helper.initialize_game();
        helper.setup_turn();

        Faction *fac = helper.create_faction("Builders");
        Unit *builder = helper.get_first_unit(fac);
        ARegion *r = builder->object->region;
        expect(r->town != nullptr) << "starting region must have a settlement";

        helper.create_building(r, builder, O_TOWN_HALL);
        Object *hall = builder->object;
        expect(hall != nullptr) << "hall must be created";
        if (!hall) return;
        hall->incomplete = -1;  // one structure point left inside the reserve
        int before = hall->incomplete;
        builder->items.SetNum(I_WOOD, 30);
        helper.set_skill_level(builder, S_BUILDING, 3);

        auto q = make_shared<Quest>();
        q->scope = Quest::SCOPE_LOCAL;
        q->subtype = Quest::LOCAL_BUILD_TOWN_HALL;
        q->regionnum = q->issuer_region = r->num;
        q->building = O_TOWN_HALL;
        q->tokens = 1;
        quests.push_back(q);

        ARegion *other = helper.get_region(0, 0, 0);
        if (other == r) other = helper.get_region(1, 1, 0);
        expect(other && other != r);
        if (!other || other == r) return;
        Unit *visitor = helper.create_unit(fac, other);
        string rewards;
        expect(quests.check_town_hall_quest(other, visitor, &rewards, helper.get_regions()) == 0);
        expect(visitor->items.GetNum(I_BOUNTY) == 0_i);
        expect(quests.size() == 1_ul);

        int saved_decay = Globals->DECAY;
        Globals->DECAY = 1;     // allow maintenance on an already finished hall
        stringstream ss;
        ss << "#atlantis " << fac->num << " \"mypassword\"\n";
        ss << "unit " << builder->num << "\n";
        ss << "build\n";
        helper.parse_orders(fac->num, ss, nullptr);
        helper.run_month_orders();
        Globals->DECAY = saved_decay;

        expect(fac->errors.empty()) << "the BUILD must repair, not hit 'is finished'";
        expect(hall->incomplete < before) << "the hall must actually be repaired";
        expect(builder->items.GetNum(I_BOUNTY) == 0) << "repair must not pay a bounty";
        expect(quests.size() == 1_ul) << "quest must remain while the hall is not rebuilt";
    };

    // -----------------------------------------------------------------------
    // Completing the starter bounty publishes the Gazette line selected by the
    // completed quest's number. The fact built directly for the same number
    // must produce the same text, and the default (zero) must not.
    // -----------------------------------------------------------------------
    "check_town_hall_quest publishes the Gazette line of the completed quest"_test = [] {
        UnitTestHelper helper;
        helper.initialize_game();
        helper.setup_turn();

        ARegion *r = helper.get_region(0, 0, 0);
        Faction *fac = helper.create_faction("Builders");
        Unit *builder = helper.create_unit(fac, r);

        auto q = make_shared<Quest>();
        q->num           = 7604;  // 7604 % 5 == 4: the fifth Gazette line
        q->type          = -1;
        q->scope         = Quest::SCOPE_LOCAL;
        q->subtype       = Quest::LOCAL_BUILD_TOWN_HALL;
        q->tokens        = 1;
        q->issuer_region = r->num;
        q->created_turn  = 1;
        q->expires_turn  = 0;
        q->target        = -1;
        q->regionnum     = r->num;
        q->building      = O_TOWN_HALL;
        q->regionname    = "Testburg";
        quests.push_back(q);

        Events events;
        string rewards;
        int done = quests.check_town_hall_quest(r, builder, &rewards, helper.get_regions(), &events);
        expect(done == 1) << "the builder must complete the starter bounty";
        expect(builder->items.GetNum(I_BOUNTY) == 1) << "the builder is paid";

        const json gazette = json::parse(events.WriteJSON("Testworld", "January", 1, {}));
        string published;
        for (const auto& event : gazette["events"]) {
            if (event.value("category", string{}) != "quest_completed") continue;
            published = event.value("text", string{});
        }
        expect(!published.empty()) << "the Gazette must carry the completion";

        const auto line_for = [](int quest_num) -> string {
            QuestCompletedFact fact;
            fact.subtype    = Quest::LOCAL_BUILD_TOWN_HALL;
            fact.settlement = "Testburg";
            fact.quest_num  = quest_num;
            list<Event> out;
            fact.GetEvents(out);
            return out.empty() ? string{} : out.front().text;
        };
        expect(published == line_for(7604))
            << "completion must pass the quest number to the Gazette fact";
        expect(published != line_for(0))
            << "the default quest number must not decide the fifth line";
    };
};

// ===========================================================================
// Step 7 — LOCAL_BUILD_STRUCTURE completion (approved 2026-12-13, section 9.9)
//
// A structure bounty names one object type at one site. These tests pin the
// completion contract: the exact type and site are required, payout follows the
// other build quests, and repairing a finished structure never pays.
// ===========================================================================
namespace {

// Build a LOCAL_BUILD_STRUCTURE quest for `building` at region `regionnum`.
shared_ptr<Quest> make_structure_quest(int num, int regionnum, int building,
                                       int issuer_region, int tokens,
                                       const string& settlement_name = "Testburg")
{
    auto q = make_shared<Quest>();
    q->num           = num;
    q->type          = -1;
    q->scope         = Quest::SCOPE_LOCAL;
    q->subtype       = Quest::LOCAL_BUILD_STRUCTURE;
    q->tokens        = tokens;
    q->issuer_unit   = 0;
    q->issuer_region = issuer_region;
    q->created_turn  = 1;
    q->expires_turn  = 7;
    q->target        = -1;
    q->regionnum     = regionnum;
    q->building      = building;
    q->regionname    = settlement_name;
    quests.push_back(q);
    return q;
}

} // namespace

ut::suite<"QuestCompletionStructures"> quest_completion_structures_suite = [] {
    using namespace ut;

    // -----------------------------------------------------------------------
    // The completing builder is paid, the settlement owes the token, the
    // reward text is filled, and the quest leaves the list.
    // -----------------------------------------------------------------------
    "check_structure_quest pays the builder and removes the quest"_test = [] {
        UnitTestHelper helper;
        helper.initialize_game();
        helper.setup_turn();

        ARegion *r = helper.get_region(0, 0, 0);
        Faction *fac = helper.create_faction("Builders");
        Unit *builder = helper.create_unit(fac, r);

        make_structure_quest(1001, r->num, O_FARM, r->num, 1, "Testburg");

        string rewards;
        int done = quests.check_structure_quest(r, O_FARM, builder, &rewards,
                                                helper.get_regions(), nullptr);

        expect(done == 1) << "check_structure_quest must match site and type";
        expect(builder->items.GetNum(I_BOUNTY) == 1) << "builder must receive 1 I_BOUNTY";
        expect(fac->quest_debts.count(r->num) > 0) << "quest_debts must be updated";
        expect(fac->quest_debts.at(r->num) == 1) << "quest_debts must owe 1 token";
        expect(!rewards.empty()) << "quest_rewards must be non-empty";
        expect(rewards.find("Construction quest") != string::npos)
            << "rewards must name the construction quest";
        expect(rewards.find("Testburg") != string::npos)
            << "rewards must name the issuing settlement";
        expect(rewards.find("Bounty Token") != string::npos);
        expect(quests.size() == 0_ul) << "quest must be removed after completion";
    };

    // -----------------------------------------------------------------------
    // A different object type in the same hex is not the target.
    // -----------------------------------------------------------------------
    "check_structure_quest requires the exact building type"_test = [] {
        UnitTestHelper helper;
        helper.initialize_game();
        helper.setup_turn();

        ARegion *r = helper.get_region(0, 0, 0);
        Faction *fac = helper.create_faction("Builders");
        Unit *builder = helper.create_unit(fac, r);

        make_structure_quest(1002, r->num, O_FARM, r->num, 1);

        string rewards;
        int done = quests.check_structure_quest(r, O_MINE, builder, &rewards,
                                                helper.get_regions(), nullptr);

        expect(done == 0) << "a Mine must not complete a Farm bounty";
        expect(builder->items.GetNum(I_BOUNTY) == 0);
        expect(quests.size() == 1_ul) << "the Farm bounty must remain";
    };

    // -----------------------------------------------------------------------
    // The same object type in another hex is not the target.
    // -----------------------------------------------------------------------
    "check_structure_quest requires the exact region"_test = [] {
        UnitTestHelper helper;
        helper.initialize_game();
        helper.setup_turn();

        ARegion *r0 = helper.get_region(0, 0, 0);
        ARegion *r1 = helper.get_region(1, 1, 0);
        expect(r1 != nullptr && r1 != r0);
        if (!r1 || r1 == r0) return;

        Faction *fac = helper.create_faction("Builders");
        Unit *builder = helper.create_unit(fac, r0);

        make_structure_quest(1003, r1->num, O_FARM, r0->num, 1);

        string rewards;
        int done = quests.check_structure_quest(r0, O_FARM, builder, &rewards,
                                                helper.get_regions(), nullptr);

        expect(done == 0) << "a Farm built in another hex must not claim the bounty";
        expect(builder->items.GetNum(I_BOUNTY) == 0);
        expect(quests.size() == 1_ul) << "the quest must remain";
    };

    // -----------------------------------------------------------------------
    // Payout scales with the stored token count.
    // -----------------------------------------------------------------------
    "a structure bounty scales with its token count"_test = [] {
        UnitTestHelper helper;
        helper.initialize_game();
        helper.setup_turn();

        ARegion *r = helper.get_region(0, 0, 0);
        Faction *fac = helper.create_faction("Builders");
        Unit *builder = helper.create_unit(fac, r);

        make_structure_quest(1004, r->num, O_FARM, r->num, 3);

        string rewards;
        quests.check_structure_quest(r, O_FARM, builder, &rewards,
                                     helper.get_regions(), nullptr);

        expect(builder->items.GetNum(I_BOUNTY) == 3);
        expect(fac->quest_debts.at(r->num) == 3);
        expect(rewards.find("Tokens") != string::npos)
            << "rewards must use the plural for more than one token";
    };

    // -----------------------------------------------------------------------
    // The second completer of the same structure finds no quest.
    // -----------------------------------------------------------------------
    "a structure bounty pays only once"_test = [] {
        UnitTestHelper helper;
        helper.initialize_game();
        helper.setup_turn();

        ARegion *r = helper.get_region(0, 0, 0);
        Faction *fac = helper.create_faction("Builders");
        Unit *builder = helper.create_unit(fac, r);

        make_structure_quest(1005, r->num, O_FARM, r->num, 2);

        string rewards;
        expect(quests.check_structure_quest(r, O_FARM, builder, &rewards,
                                            helper.get_regions(), nullptr) == 1);
        expect(builder->items.GetNum(I_BOUNTY) == 2);
        expect(quests.check_structure_quest(r, O_FARM, builder, &rewards,
                                            helper.get_regions(), nullptr) == 0)
            << "a completed bounty must not pay twice";
        expect(builder->items.GetNum(I_BOUNTY) == 2);
    };

    // -----------------------------------------------------------------------
    // Maintenance of a finished structure never reaches the completion hook.
    // -----------------------------------------------------------------------
    "maintenance of an existing structure earns no bounty"_test = [] {
        UnitTestHelper helper;
        helper.initialize_game();
        helper.setup_turn();

        Faction *fac = helper.create_faction("Builders");
        Unit *builder = helper.get_first_unit(fac);
        ARegion *r = builder->object->region;
        expect(r->town != nullptr) << "starting region must have a settlement";

        helper.create_building(r, builder, O_FARM);
        Object *farm = builder->object;
        expect(farm != nullptr && farm->type == O_FARM);
        if (!farm) return;
        farm->incomplete = -1;  // one structure point left inside the reserve
        const int before = farm->incomplete;

        make_structure_quest(1006, r->num, O_FARM, r->num, 1, r->town->name);
        builder->items.SetNum(I_WOOD, 30);
        helper.set_skill_level(builder, S_FARMING, 3);

        int saved_decay = Globals->DECAY;
        Globals->DECAY = 1;     // allow maintenance on an already finished farm
        stringstream ss;
        ss << "#atlantis " << fac->num << " \"mypassword\"\n";
        ss << "unit " << builder->num << "\n";
        ss << "build\n";
        helper.parse_orders(fac->num, ss, nullptr);
        helper.run_month_orders();
        Globals->DECAY = saved_decay;

        expect(fac->errors.empty()) << "the BUILD must repair, not hit 'is finished'";
        expect(farm->incomplete < before) << "the farm must actually be repaired";
        expect(builder->items.GetNum(I_BOUNTY) == 0) << "repair must not pay a bounty";
        expect(quests.size() == 1_ul) << "the bounty stays while the structure is not rebuilt";
    };
};
