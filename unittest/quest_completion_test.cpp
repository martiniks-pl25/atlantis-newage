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
#include "market.h"
#include "rng.hpp"
#include "testhelper.hpp"
#include <algorithm>
#include <iterator>
#include <sstream>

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

// Inject a delivery quest without enabling generation, parsing or turn processing.
shared_ptr<Quest> make_delivery_quest(int quest_num, Unit* mayor, ARegion* region,
                                      int item, int amount)
{
    auto quest = make_shared<Quest>();
    quest->num = quest_num;
    quest->scope = Quest::SCOPE_LOCAL;
    quest->subtype = Quest::LOCAL_DELIVER;
    quest->tokens = 1;
    quest->issuer_unit = mayor->num;
    quest->issuer_region = region->num;
    quest->created_turn = 10;
    quest->expires_turn = 16;
    quest->delivery_item = item;
    quest->delivery_amount = amount;
    quests.push_back(quest);
    return quest;
}

Unit* make_delivery_mayor(UnitTestHelper& helper, ARegion* region)
{
    Faction* issuer = helper.create_faction("Delivery issuer");
    issuer->defaultattitude = AttitudeType::NEUTRAL;
    Unit* mayor = helper.create_unit(issuer, region);
    mayor->type = U_MAYOR;
    return mayor;
}

} // namespace

// ---------------------------------------------------------------------------

ut::suite<"QuestCompletion"> quest_completion_suite = [] {
    using namespace ut;

    "DELIVER pays each eligible faction once, including on the expiry turn"_test = [] {
        UnitTestHelper helper;
        helper.initialize_game();
        helper.setup_turn();
        ARegion* region = helper.get_region(0, 0, 0);
        Unit* mayor = make_delivery_mayor(helper, region);
        Faction* first = helper.create_faction("First suppliers");
        Faction* second = helper.create_faction("Second suppliers");
        Unit* understocked = helper.create_unit(first, region);
        Unit* winner = helper.create_unit(first, region);
        Unit* other = helper.create_unit(second, region);

        understocked->items.SetNum(I_WINE, 12);
        winner->items.SetNum(I_WINE, 26);
        other->items.SetNum(I_WINE, 13);
        const auto quest = make_delivery_quest(2001, mayor, region, I_WINE, 13);
        first->known_local_quests.insert(quest->num);

        const auto completed = quests.resolve_delivery_attempts(*region, 16, {
            {winner, {30, I_WINE}}, {other, {20, I_WINE}},
            {understocked, {13, I_WINE}}, {winner, {30, I_WINE}}
        }, helper.game_object().factions);

        expect(completed.size() == 1_ul);
        if (completed.size() == 1) {
            expect(completed.front().quest_num == quest->num);
            expect(completed.front().issuer_region == region->num);
            expect(completed.front().item == I_WINE);
            expect(completed.front().amount == 13_i);
        }
        expect(quests.size() == 0_ul);
        expect(!first->known_local_quests.contains(quest->num));
        expect(understocked->items.GetNum(I_WINE) == 12_i);
        expect(understocked->items.GetNum(I_BOUNTY) == 0_i);
        expect(winner->items.GetNum(I_WINE) == 13_i);
        expect(winner->items.GetNum(I_BOUNTY) == 1_i);
        expect(other->items.GetNum(I_WINE) == 0_i);
        expect(other->items.GetNum(I_BOUNTY) == 1_i);
        expect(first->quest_debts[region->num] == 1_i);
        expect(second->quest_debts[region->num] == 1_i);
    };

    "DELIVER picks the lowest eligible unit and resolves distinct goods independently"_test = [] {
        UnitTestHelper helper;
        helper.initialize_game();
        helper.setup_turn();
        ARegion* region = helper.get_region(0, 0, 0);
        Unit* mayor = make_delivery_mayor(helper, region);
        Faction* faction = helper.create_faction("Suppliers");
        Unit* lower = helper.create_unit(faction, region);
        Unit* higher = helper.create_unit(faction, region);

        lower->items.SetNum(I_WINE, 26);
        lower->items.SetNum(I_SILK, 8);
        higher->items.SetNum(I_WINE, 13);
        make_delivery_quest(2002, mayor, region, I_WINE, 13);
        make_delivery_quest(2003, mayor, region, I_SILK, 8);

        const auto completed = quests.resolve_delivery_attempts(*region, 11, {
            {higher, {13, I_WINE}}, {lower, {12, I_WINE}},
            {lower, {13, I_WINE}}, {lower, {8, I_SILK}}
        }, helper.game_object().factions);

        expect(completed.size() == 2_ul);
        expect(quests.size() == 0_ul);
        expect(lower->items.GetNum(I_WINE) == 13_i);
        expect(lower->items.GetNum(I_SILK) == 0_i);
        expect(lower->items.GetNum(I_BOUNTY) == 2_i);
        expect(higher->items.GetNum(I_WINE) == 13_i);
        expect(higher->items.GetNum(I_BOUNTY) == 0_i);
        expect(faction->quest_debts[region->num] == 2_i);
    };

    "DELIVER does not debit outsiders, hostile factions or unavailable quests"_test = [] {
        UnitTestHelper helper;
        helper.initialize_game();
        helper.setup_turn();
        ARegion* region = helper.get_region(0, 0, 0);
        ARegion* elsewhere = helper.get_region(1, 1, 0);
        Unit* mayor = make_delivery_mayor(helper, region);
        Faction* faction = helper.create_faction("Suppliers");
        Unit* local = helper.create_unit(faction, region);
        Unit* nonlocal = helper.create_unit(faction, elsewhere);
        local->items.SetNum(I_WINE, 13);
        nonlocal->items.SetNum(I_WINE, 13);
        make_delivery_quest(2004, mayor, region, I_WINE, 13);
        auto& factions = helper.game_object().factions;

        expect(quests.resolve_delivery_attempts(*region, 11, {{nonlocal, {13, I_WINE}}}, factions).empty());
        expect(quests.resolve_delivery_attempts(*region, 10, {{local, {13, I_WINE}}}, factions).empty());
        expect(quests.resolve_delivery_attempts(*region, 17, {{local, {13, I_WINE}}}, factions).empty());

        mayor->faction->set_attitude(faction->num, AttitudeType::HOSTILE);
        expect(quests.resolve_delivery_attempts(*region, 16, {{local, {13, I_WINE}}}, factions).empty());

        mayor->faction->set_attitude(faction->num, AttitudeType::NEUTRAL);
        mayor->SetMen(I_LEADERS, 0);
        make_delivery_mayor(helper, region);
        expect(quests.resolve_delivery_attempts(*region, 16, {{local, {13, I_WINE}}}, factions).empty());

        expect(local->items.GetNum(I_WINE) == 13_i);
        expect(local->items.GetNum(I_BOUNTY) == 0_i);
        expect(nonlocal->items.GetNum(I_WINE) == 13_i);
        expect(nonlocal->items.GetNum(I_BOUNTY) == 0_i);
        expect(!faction->quest_debts.contains(region->num));
        expect(quests.size() == 1_ul);
    };

    "DELIVER adds one anonymous Gazette story for a closed quest, not for each supplier"_test = [] {
        UnitTestHelper helper;
        helper.initialize_game();
        helper.setup_turn();
        auto& game = helper.game_object();
        ARegion *city = helper.get_region(0, 0, 0);
        Unit *mayor = make_delivery_mayor(helper, city);
        Faction *first = helper.create_faction("First suppliers");
        Faction *second = helper.create_faction("Second suppliers");
        Unit *a = helper.create_unit(first, city);
        Unit *b = helper.create_unit(second, city);
        a->items.SetNum(I_WINE, 26);
        b->items.SetNum(I_WINE, 13);
        a->items.SetNum(I_SILK, 8);
        a->delivery_orders = {{20, I_WINE}, {20, I_WINE}, {7, I_SILK}};
        b->delivery_orders = {{13, I_WINE}};

        const int turn = helper.turn_number();
        const auto wine = make_delivery_quest(2012, mayor, city, I_WINE, 13);
        const auto silk = make_delivery_quest(2013, mayor, city, I_SILK, 8);
        const auto spices = make_delivery_quest(2014, mayor, city, I_SPICES, 17);
        for (const auto& quest : {wine, silk, spices}) {
            quest->created_turn = turn - 1;
            quest->expires_turn = turn + 1;
        }
        spices->expires_turn = turn;

        game.RunDeliverOrders();
        helper.run_expire_local_quests();
        expect(a->items.GetNum(I_BOUNTY) == 1_i);
        expect(b->items.GetNum(I_BOUNTY) == 1_i);
        expect(a->items.GetNum(I_SILK) == 8_i);
        expect(std::find(quests.begin(), quests.end(), wine) == quests.end());
        expect(std::find(quests.begin(), quests.end(), spices) == quests.end());
        expect(quests.size() == 1_ul && std::find(quests.begin(), quests.end(), silk) != quests.end());

        const auto newspaper = json::parse(game.events->WriteJSON("Testworld", "January", 1, {}));
        const auto& stories = newspaper.at("events");
        expect(stories.size() == 1_ul) << "one completion, no story from rejection or expiry";
        if (stories.size() != 1) return;
        expect(stories.front().at("category") == "quest_completed");
        const auto text = stories.front().at("text").get<std::string>();
        const std::string settlement = city->town ? city->town->name : city->name;
        expect(text.find(settlement) != std::string::npos);
        expect(text.find("13 wine") != std::string::npos);
        expect(text.find("26 wine") == std::string::npos);
        expect(text.find("First suppliers") == std::string::npos);
        expect(text.find("Second suppliers") == std::string::npos);
    };

    "Delivery Gazette rotates three variants without RNG or recursive expansion"_test = [] {
        const auto before_rng = rng::generator();
        std::vector<std::string> lines;
        for (int id : {21, 22, 23, 24}) {
            QuestCompletedFact fact;
            fact.subtype = Quest::LOCAL_DELIVER;
            fact.quest_num = id;
            fact.settlement = "Test {batch}";
            fact.target_name = "13 wine";
            std::list<Event> stories;
            fact.GetEvents(stories);
            expect(stories.size() == 1_ul);
            if (stories.size() != 1) return;
            expect(stories.front().category == EVENT_QUEST_COMPLETED);
            expect(stories.front().text.find("Test {batch}") != std::string::npos);
            expect(stories.front().text.find("13 wine") != std::string::npos);
            lines.push_back(stories.front().text);
        }
        expect(lines[0] != lines[1] && lines[0] != lines[2] && lines[1] != lines[2]);
        expect(lines[0] == lines[3]);
        expect(rng::generator() == before_rng);
    };

    "BUY supplies DELIVER and QUEST spends exactly one reward in the same turn"_test = [] {
        UnitTestHelper helper;
        helper.initialize_game();
        helper.setup_turn();
        ARegion *city = helper.get_region(0, 0, 0);
        Unit *mayor = make_delivery_mayor(helper, city);
        helper.create_building(city, mayor, O_TOWN_HALL);
        mayor->object->incomplete = 0;
        mayor->SetMoney(500);

        Faction *faction = helper.create_faction("Suppliers");
        Unit *buyer = helper.get_first_unit(faction);
        buyer->MoveUnit(city->GetDummy());
        buyer->SetMoney(8000);
        city->markets.insert(city->markets.begin(),
            new Market(Market::MarketType::M_BUY, I_WINE, 80, 26, 0, 10000, 13, 26));

        // The notices are fixture data until the generator is implemented.
        const auto quest = make_delivery_quest(2010, mayor, city, I_WINE, 13);
        quest->created_turn = helper.turn_number() - 1;
        quest->expires_turn = helper.turn_number() + 5;
        std::stringstream input;
        input << "#atlantis " << faction->num << "\nunit " << buyer->num << "\n"
            "QUEST 1 RESOURCE\nDELIVER 26 WINE\nBUY 26 WINE\nDELIVER 26 WINE\n#end\n";
        helper.parse_orders(faction->num, input);
        expect(buyer->items.GetNum(I_WINE) == 0_i);
        expect(buyer->items.GetNum(I_BOUNTY) == 0_i);
        helper.run_orders_in_memory();

        expect(buyer->items.GetNum(I_WINE) == 13_i);
        expect(buyer->items.GetNum(I_BOUNTY) == 0_i);
        expect(buyer->items.GetNum(I_MITHRIL) > 0);
        expect(!faction->quest_debts.contains(city->num));
        expect(std::find(quests.begin(), quests.end(), quest) == quests.end());
        expect(buyer->delivery_orders.empty());
        expect(buyer->write_json_orders().dump().find("DELIVER") == std::string::npos);

        const auto event_index = [&](const std::string& prefix) {
            const auto found = std::find_if(faction->events.begin(), faction->events.end(),
                [&](const auto& event) { return event.unit == buyer && event.message.starts_with(prefix); });
            return std::distance(faction->events.begin(), found);
        };
        const auto buy = event_index("Buys ");
        const auto deliver = event_index("Delivers ");
        const auto redeem = event_index("Turns in 1 Bounty Token");
        expect(buy < deliver && deliver < redeem);
        expect(redeem < std::distance(faction->events.begin(), faction->events.end()));
    };

    "Arrival by MOVE is too late and DELIVER never carries to the next turn"_test = [] {
        UnitTestHelper helper;
        helper.initialize_game();
        helper.setup_turn();
        ARegion *city = helper.get_region(0, 0, 0);
        ARegion *origin = city->neighbors[D_SOUTH];
        expect(origin && origin != city && origin->neighbors[D_NORTH] == city);
        if (!origin || origin == city || origin->neighbors[D_NORTH] != city) return;

        Unit *mayor = make_delivery_mayor(helper, city);
        mayor->SetMoney(500);
        Faction *faction = helper.create_faction("Suppliers");
        Unit *courier = helper.get_first_unit(faction);
        courier->MoveUnit(origin->GetDummy());
        courier->SetMen(I_LEADERS, 5);
        courier->SetMoney(5000);
        courier->items.SetNum(I_WINE, 13);
        const auto quest = make_delivery_quest(2011, mayor, city, I_WINE, 13);
        quest->created_turn = helper.turn_number() - 1;
        quest->expires_turn = helper.turn_number() + 5;

        std::stringstream input;
        input << "#atlantis " << faction->num << "\nunit " << courier->num << "\n"
            "MOVE N\nDELIVER 13 WINE\n#end\n";
        helper.parse_orders(faction->num, input);
        helper.run_orders_in_memory();

        expect(courier->object->region == city);
        expect(courier->items.GetNum(I_WINE) == 13_i);
        expect(courier->items.GetNum(I_BOUNTY) == 0_i);
        expect(!faction->quest_debts.contains(city->num));
        expect(std::find(quests.begin(), quests.end(), quest) != quests.end());
        expect(courier->delivery_orders.empty());
        expect(courier->write_json_orders().dump().find("DELIVER") == std::string::npos);

        helper.setup_turn();
        helper.run_orders_in_memory();
        expect(courier->items.GetNum(I_WINE) == 13_i);
        expect(courier->items.GetNum(I_BOUNTY) == 0_i);
        expect(std::find(quests.begin(), quests.end(), quest) != quests.end());
    };

    "Delivery history round-trips stable codes and published objectives"_test = [] {
        UnitTestHelper helper;
        helper.initialize_game();
        helper.setup_turn();
        auto& game = helper.game_object();
        ARegion* region = helper.get_region(0, 0, 0);
        const int other_region = helper.get_region(1, 1, 0)->num;
        Unit* mayor = make_delivery_mayor(helper, region);
        make_delivery_quest(2001, mayor, region, I_WINE, 13);
        const std::vector<int> offers{
            I_WINE, I_SILK, I_SPICES, I_JEWELRY, I_PERFUME, I_IVORY
        };
        game.delivery_offer_history[region->num] = offers;
        game.delivery_offer_history[other_region] = {};

        std::stringstream save;
        quests.write_quests(save);
        expect(game.write_region_history(save));
        expect(save.str().find("DELIVERY_OBJECTIVES 1\n2001 WINE 13\n") != std::string::npos);

        game.delivery_offer_history.clear();
        expect(quests.read_quests(save, CURRENT_ATL_VER) == 1_i);
        expect(quests.size() == 1_ul);
        if (quests.size() != 1) return;
        const auto restored = *quests.begin();
        expect(restored->delivery_item == -1_i);

        struct RestoreWineFlags {
            int flags = ItemDefs[I_WINE].flags;
            ~RestoreWineFlags() { ItemDefs[I_WINE].flags = flags; }
        } restore;
        ItemDefs[I_WINE].flags |= ItemType::DISABLED;
        expect(game.read_region_history(save, CURRENT_ATL_VER));
        expect(restored->delivery_item == I_WINE);
        expect(restored->delivery_amount == 13_i);
        expect(restored->tokens == 1_i);
        expect(restored->expires_turn == 16_i);
        expect((game.delivery_offer_history[region->num] == offers));
        expect(!game.delivery_offer_history.contains(other_region));
    };

    "A tool delivery needs the full personal stock and the full declared amount"_test = [] {
        UnitTestHelper helper;
        helper.initialize_game();
        helper.setup_turn();
        ARegion* region = helper.get_region(0, 0, 0);
        Unit* mayor = make_delivery_mayor(helper, region);
        Faction* f = helper.create_faction("Suppliers");
        Unit* courier = helper.create_unit(f, region);
        Unit* partner = helper.create_unit(f, region);
        make_delivery_quest(2015, mayor, region, I_PICK, 20);
        courier->items.SetNum(I_PICK, 19);
        partner->items.SetNum(I_PICK, 1);
        auto& factions = helper.game_object().factions;
        expect(quests.resolve_delivery_attempts(*region, 11, {
            {courier, {25, I_PICK}}, {partner, {1, I_PICK}}
        }, factions).empty());
        expect(courier->items.GetNum(I_PICK) == 19_i);
        expect(partner->items.GetNum(I_PICK) == 1_i);
        courier->items.SetNum(I_PICK, 25);
        expect(quests.resolve_delivery_attempts(*region, 12, {{courier, {19, I_PICK}}}, factions).empty());
        expect(courier->items.GetNum(I_PICK) == 25_i);
        expect(courier->items.GetNum(I_BOUNTY) == 0_i);
        expect(!f->quest_debts.contains(region->num));
        const auto done = quests.resolve_delivery_attempts(*region, 13, {
            {courier, {25, I_PICK}}, {courier, {25, I_PICK}}
        }, factions);
        expect(done.size() == 1_ul);
        expect(courier->items.GetNum(I_PICK) == 5_i);
        expect(courier->items.GetNum(I_BOUNTY) == 1_i);
        expect(f->quest_debts[region->num] == 1_i);
    };

    "Version 5.2.13 reads trade history and round-trips tool objectives in the same format"_test = [] {
        UnitTestHelper helper;
        helper.initialize_game();
        helper.setup_turn();
        auto& game = helper.game_object();
        ARegion* region = helper.get_region(0, 0, 0);
        Unit* mayor = make_delivery_mayor(helper, region);
        const auto trade = make_delivery_quest(2016, mayor, region, I_WINE, 13);
        const std::string id = std::to_string(region->num);
        std::istringstream old("REGION_HISTORY 1\nDELIVERY_OFFERS 1\n" + id +
            " 1 WINE\nEND_DELIVERY_OFFERS\nDELIVERY_OBJECTIVES 1\n2016 WINE 13\n"
            "END_DELIVERY_OBJECTIVES\nEND_REGION_HISTORY\n");
        expect(game.read_region_history(old, MAKE_ATL_VER(5, 2, 13)));
        expect(trade->delivery_item == I_WINE);
        expect(trade->delivery_amount == 13_i);
        const auto tool = make_delivery_quest(2017, mayor, region, I_NET, 20);
        game.delivery_offer_history[region->num].push_back(I_NET);
        std::stringstream save;
        expect(game.write_region_history(save));
        expect(save.str().find(id + " 2 WINE NET\n") != string::npos);
        expect(save.str().find("2017 NET 20\n") != string::npos);
        game.delivery_offer_history.clear();
        tool->delivery_item = -1;
        tool->delivery_amount = 0;
        expect(game.read_region_history(save, MAKE_ATL_VER(5, 2, 13)));
        expect(tool->delivery_item == I_NET);
        expect(tool->delivery_amount == 20_i);
        expect((game.delivery_offer_history[region->num] == vector<int>{I_WINE, I_NET}));
    };

    "Legacy saves do not require a region history section"_test = [] {
        UnitTestHelper helper;
        helper.initialize_game();
        auto& game = helper.game_object();
        game.delivery_offer_history[0] = {I_WINE};
        std::istringstream legacy;
        expect(game.read_region_history(legacy, MAKE_ATL_VER(5, 2, 12)));
        expect(game.delivery_offer_history.empty());
        std::istringstream missing;
        expect(!game.read_region_history(missing, CURRENT_ATL_VER));
    };

    "A malformed region history cannot publish partial delivery data"_test = [] {
        UnitTestHelper helper;
        helper.initialize_game();
        helper.setup_turn();
        auto& game = helper.game_object();
        ARegion* region = helper.get_region(0, 0, 0);
        const auto quest = make_delivery_quest(2001, make_delivery_mayor(helper, region),
                                               region, I_WINE, 13);
        game.delivery_offer_history[region->num] = {I_SILK};
        const auto before = game.delivery_offer_history;
        const std::string id = std::to_string(region->num);
        const std::string head = "REGION_HISTORY 1\nDELIVERY_OFFERS 1\n";
        const std::string objectives = "END_DELIVERY_OFFERS\nDELIVERY_OBJECTIVES ";

        for (const auto& malformed : {
            std::string("REGION_HISTORY 2\n"),
            head + id + " 7 WINE\n",
            head + std::to_string(game.regions.size()) + " 1 WINE\n",
            head + id + " 2 WINE WINE\n",
            head + id + " 1 UNKNOWN\n",
            head + id + " 1 HARP\n" + objectives + "1\n2001 WINE 13\nEND_DELIVERY_OBJECTIVES\nEND_REGION_HISTORY\n",
            head + id + " 1 WINE\n" + objectives + "1\n2001 HERB 20\nEND_DELIVERY_OBJECTIVES\nEND_REGION_HISTORY\n",
            "REGION_HISTORY 1\nDELIVERY_OFFERS 2\n" + id + " 1 WINE\n" + id + " 1 SILK\n",
            head + id + " 1 WINE\n" + objectives + "0\nEND_DELIVERY_OBJECTIVES\nEND_REGION_HISTORY\n",
            head + id + " 1 WINE\n" + objectives + "1\n9999 WINE 13\nEND_DELIVERY_OBJECTIVES\nEND_REGION_HISTORY\n",
            head + id + " 1 WINE\n" + objectives + "1\n2001 WINE 0\nEND_DELIVERY_OBJECTIVES\nEND_REGION_HISTORY\n",
            head + id + " 1 WINE\n" + objectives + "1\n2001 WINE -1\nEND_DELIVERY_OBJECTIVES\nEND_REGION_HISTORY\n",
            head + id + " 1 WINE\n" + objectives + "1\n2001 WINE 22\nEND_DELIVERY_OBJECTIVES\n",
            head + id + " 1 WINE\n" + objectives + "1\n2001 WINE 22\nEND_DELIVERY_OBJECTIVES\nEND_REGION_HISTORY\nEXTRA\n"
        }) {
            std::istringstream input(malformed);
            expect(!game.read_region_history(input, CURRENT_ATL_VER));
            expect((game.delivery_offer_history == before));
            expect(quest->delivery_item == I_WINE);
            expect(quest->delivery_amount == 13_i);
        }
    };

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
