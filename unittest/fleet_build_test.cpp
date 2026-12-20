#include "external/boost/ut.hpp"
#include "external/nlohmann/json.hpp"

using json = nlohmann::json;

#include "game.h"
#include "gamedata.h"
#include "testhelper.hpp"

#include <algorithm>

namespace ut = boost::ut;

using namespace std;

namespace {
    bool saw_event(const Faction *faction, const std::string& fragment)
    {
        return std::any_of(faction->events.begin(), faction->events.end(), [&](const auto& event) {
            return event.message.find(fragment) != std::string::npos;
        });
    }

    void submit_order(UnitTestHelper& helper, Unit *unit, const std::string& order)
    {
        std::istringstream input(
            "#atlantis " + std::to_string(unit->faction->num) + " \"mypassword\"\nunit " +
            std::to_string(unit->num) + "\n" + order + "\n"
        );
        helper.parse_orders(unit->faction->num, input);
    }
}

// This suite will test various aspects of the Build Order functionality.
ut::suite<"Fleet Builds"> fleet_build_suite = [] {
    using namespace ut;

    "Named raft repeats after partial work and launches when help finishes it"_test = [] {
        UnitTestHelper helper;
        helper.initialize_game();
        helper.setup_turn();
        Faction *faction = helper.create_faction("Test Faction");
        Unit *builder = helper.get_first_unit(faction);
        ARegion *region = builder->object->region;
        Faction *helper_faction = helper.create_faction("Friendly Shipbuilders");
        faction->set_attitude(helper_faction->num, AttitudeType::FRIENDLY);
        Unit *assistant = helper.create_unit(helper_faction, region);
        region->neighbors[2]->type = R_OCEAN;
        builder->items.SetNum(I_LEADERS, 1);
        assistant->items.SetNum(I_LEADERS, 1);
        builder->items.SetNum(I_WOOD, 1);
        assistant->items.SetNum(I_WOOD, 1);
        builder->unfinished_ship_names.emplace(I_RAFT, "Stale Hull");
        helper.set_skill_level(builder, S_SHIPBUILDING, 1);
        helper.set_skill_level(assistant, S_SHIPBUILDING, 1);

        submit_order(helper, builder, "build raft name \"River Wind\" complete");
        submit_order(helper, assistant, "build help " + to_string(builder->num) + " complete");
        helper.run_month_orders();

        expect(builder->items.GetNum(I_RAFT) == ItemDefs[I_RAFT].pMonths - 2);
        expect(builder->unfinished_ship_names.contains(I_RAFT));
        expect(saw_event(faction, "Performs construction work on a Raft \"River Wind\" in "));
        expect(saw_event(helper_faction, "with construction of a Raft in "));
        expect(!saw_event(helper_faction, "River Wind"));
        if (builder->oldorders.empty() || assistant->oldorders.empty()) {
            expect(false) << "Both BUILD COMPLETE orders should repeat";
            return;
        }
        const auto build_repeat = builder->oldorders.front();
        const auto help_repeat = assistant->oldorders.front();
        expect(build_repeat == "BUILD RAFT COMPLETE");
        expect(help_repeat == "BUILD HELP " + to_string(builder->num) + " COMPLETE");

        faction->events.clear();
        helper_faction->events.clear();
        builder->oldorders.clear();
        assistant->oldorders.clear();
        assistant->items.SetNum(I_LEADERS, ItemDefs[I_RAFT].pMonths);
        assistant->items.SetNum(I_WOOD, ItemDefs[I_RAFT].pMonths);
        helper.set_skill_level(assistant, S_SHIPBUILDING, 1);
        submit_order(helper, builder, build_repeat);
        submit_order(helper, assistant, help_repeat);
        helper.run_month_orders();

        expect(builder->object->GetNumShips(I_RAFT) == 1_i);
        expect(builder->object->name == "River Wind [" + to_string(builder->object->num) + "]");
        expect(builder->items.GetNum(I_RAFT) == 0_i);
        expect(!builder->unfinished_ship_names.contains(I_RAFT));
        expect(builder->oldorders.empty());
        expect(assistant->oldorders.empty());
        expect(faction->errors.empty());
        expect(helper_faction->errors.empty());
        expect(saw_event(faction, "Finishes building a Raft \"River Wind\" in "));
        expect(saw_event(helper_faction, "with construction of a Raft in "));
        expect(!saw_event(helper_faction, "River Wind"));
    };

    "An interrupted unnamed raft accepts a typed BUILD name and keeps its first successful name"_test = [] {
        UnitTestHelper helper;
        helper.initialize_game();
        helper.setup_turn();
        Faction *faction = helper.create_faction("Shipwrights");
        Unit *builder = helper.get_first_unit(faction);
        builder->object->region->neighbors[2]->type = R_OCEAN;
        builder->items.SetNum(I_LEADERS, 1);
        helper.set_skill_level(builder, S_SHIPBUILDING, 1);
        const int cost = ItemDefs[I_RAFT].pMonths;

        builder->items.SetNum(I_WOOD, 1);
        builder->unfinished_ship_names.emplace(I_RAFT, "Stale Hull");
        submit_order(helper, builder, "BUILD RAFT");
        helper.run_month_orders();
        expect(builder->items.GetNum(I_RAFT) == cost - 1);
        expect(builder->oldorders.empty());
        expect(builder->unfinished_ship_names.empty());

        submit_order(helper, builder, "BUILD NAME \"No Type\"");
        expect(!faction->errors.empty());
        expect(builder->monthorders == nullptr);
        faction->errors.clear();
        submit_order(helper, builder, "BUILD RAFT NAME \"Dry Dock\"");
        helper.run_month_orders();
        expect(!faction->errors.empty());
        expect(builder->items.GetNum(I_RAFT) == cost - 1);
        expect(builder->unfinished_ship_names.empty());

        builder->items.SetNum(I_WOOD, 1);
        submit_order(helper, builder, "BUILD RAFT NAME \"River Wind\"");
        helper.run_month_orders();
        expect(builder->items.GetNum(I_RAFT) == cost - 2);
        expect(saw_event(faction, "Performs construction work on a Raft \"River Wind\" in "));

        faction->events.clear();
        builder->items.SetNum(I_LONGSHIP, 5);
        builder->unfinished_ship_names.emplace(I_LONGSHIP, "Sea Arrow");
        builder->items.SetNum(I_WOOD, 1);
        submit_order(helper, builder, "BUILD RAFT NAME \"Second Wind\"");
        helper.run_month_orders();
        expect(builder->items.GetNum(I_RAFT) == cost - 3);
        expect(builder->items.GetNum(I_LONGSHIP) == 5_i);
        expect(saw_event(faction, "Performs construction work on a Raft \"River Wind\" in "));
        expect(!saw_event(faction, "Second Wind"));
        const auto& names = builder->unfinished_ship_names;
        const bool kept_longship_name = names.contains(I_LONGSHIP) && names.at(I_LONGSHIP) == "Sea Arrow";
        expect(kept_longship_name);
    };

    "A ship helper repeats only while the owner is still building, regardless of unit order"_test = [] {
        for (const bool helper_first : {false, true}) {
            for (const bool owner_can_work : {false, true}) {
                UnitTestHelper helper;
                helper.initialize_game();
                helper.setup_turn();
                Faction *faction = helper.create_faction("Shipwrights");
                ARegion *region = helper.get_first_unit(faction)->object->region;
                region->neighbors[2]->type = R_OCEAN;
                Unit *first = helper.create_unit(faction, region);
                Unit *second = helper.create_unit(faction, region);
                Unit *builder = helper_first ? second : first;
                Unit *assistant = helper_first ? first : second;
                helper.set_skill_level(builder, S_SHIPBUILDING, 1);
                helper.set_skill_level(assistant, S_SHIPBUILDING, 1);
                builder->items.SetNum(I_WOOD, owner_can_work ? 1 : 0);
                assistant->items.SetNum(I_WOOD, 1);
                assistant->items.SetNum(I_STONE, 1);

                submit_order(helper, builder, "BUILD RAFT");
                submit_order(helper, assistant, "BUILD HELP " + to_string(builder->num) + " STONE COMPLETE");
                helper.run_month_orders();

                expect(builder->items.GetNum(I_RAFT) == ItemDefs[I_RAFT].pMonths - (owner_can_work ? 2 : 1));
                expect(assistant->items.GetNum(I_WOOD) == 0_i);
                expect(assistant->items.GetNum(I_STONE) == 1_i);
                expect(builder->oldorders.empty());
                expect(assistant->oldorders.empty() == !owner_can_work);
                if (!assistant->oldorders.empty()) {
                    expect(assistant->oldorders.front() == "BUILD HELP " + to_string(builder->num) + " COMPLETE");
                }
                expect(std::any_of(faction->errors.begin(), faction->errors.end(), [](const auto& error) {
                    return error.message.find("Raft uses its own recipe. WOOD or STONE is ignored.") != string::npos;
                }));
                const bool missing_materials =
                    std::any_of(faction->errors.begin(), faction->errors.end(), [](const auto& error) {
                        return error.message.find("Don't have the required materials to build Raft.") != string::npos;
                    });
                expect(missing_materials == !owner_can_work);
            }
        }
    };

    "GIVE and TAKE transfer an unfinished ship and its name, and GIVE 0 drops both"_test = [] {
        UnitTestHelper helper;
        helper.initialize_game();
        helper.setup_turn();
        Faction *faction = helper.create_faction("Shipwrights");
        Unit *source = helper.get_first_unit(faction);
        Unit *recipient = helper.create_unit(faction, source->object->region);
        const int remaining = ItemDefs[I_RAFT].pMonths - 2;
        source->items.SetNum(I_RAFT, remaining);
        source->unfinished_ship_names.emplace(I_RAFT, "River Wind");

        submit_order(helper, source, "GIVE " + to_string(recipient->num) + " 1 UNFINISHED RAFT");
        helper.give_items();
        expect(source->items.GetNum(I_RAFT) == 0_i);
        expect(source->unfinished_ship_names.empty());
        expect(recipient->items.GetNum(I_RAFT) == remaining);
        const bool kept_transferred_name =
            recipient->unfinished_ship_names.contains(I_RAFT) &&
            recipient->unfinished_ship_names.at(I_RAFT) == "River Wind";
        expect(kept_transferred_name);
        expect(saw_event(faction, "Gives unfinished Raft needs 8 [RAFT]"));

        submit_order(helper, source, "TAKE FROM " + to_string(recipient->num) + " 1 UNFINISHED RAFT");
        helper.give_items();
        expect(recipient->items.GetNum(I_RAFT) == 0_i);
        expect(recipient->unfinished_ship_names.empty());
        expect(source->items.GetNum(I_RAFT) == remaining);
        const bool kept_retaken_name =
            source->unfinished_ship_names.contains(I_RAFT) &&
            source->unfinished_ship_names.at(I_RAFT) == "River Wind";
        expect(kept_retaken_name);
        expect(saw_event(faction, "Takes unfinished Raft needs 8 [RAFT]"));

        submit_order(helper, source, "GIVE 0 1 UNFINISHED RAFT");
        helper.give_items();
        expect(source->items.GetNum(I_RAFT) == 0_i);
        expect(source->unfinished_ship_names.empty());
        expect(saw_event(faction, "Abandons unfinished Raft needs 8 [RAFT]"));
        expect(faction->errors.empty());
    };

    "Moving to another region discards unfinished ships and their names"_test = [] {
        UnitTestHelper helper;
        helper.initialize_game();
        helper.setup_turn();
        ARegion *start = helper.get_region(0, 0, 0);
        ARegion *destination = helper.get_region(1, 1, 0);
        start->type = R_PLAIN;
        destination->type = R_PLAIN;
        Faction *faction = helper.create_faction("Shipwrights");
        Unit *mover = helper.create_unit(faction, start);
        mover->items.SetNum(I_RAFT, ItemDefs[I_RAFT].pMonths - 2);
        mover->unfinished_ship_names.emplace(I_RAFT, "River Wind");

        submit_order(helper, mover, "MOVE SE");
        helper.move_units();
        expect(mover->object->region == destination);
        expect(mover->items.GetNum(I_RAFT) == 0_i);
        expect(mover->unfinished_ship_names.empty());
    };

    "No Cross Join behavior"_test = [] {
        UnitTestHelper helper;
        helper.initialize_game();
        helper.setup_turn();
        string name("Test Faction");
        Faction *faction = helper.create_faction(name);
        Unit *leader = helper.get_first_unit(faction);
        Unit *unit = helper.create_unit(faction, leader->object->region);
        // Make an adjacent region into water for this test.
        leader->object->region->neighbors[2]->type = R_OCEAN;
        leader->items.SetNum(I_LEADERS, 10);
        leader->items.SetNum(I_WOOD, 20);
        unit->items.SetNum(I_LEADERS, 10);
        unit->items.SetNum(I_FLOATER, 20);

        helper.set_skill_level(leader, S_SHIPBUILDING, 5);
        helper.set_skill_level(unit, S_SHIPBUILDING, 5);

        // Put the leader in a flying ship.
        helper.create_fleet(leader->object->region, leader, I_BALLOON, 1);
        leader->object->flying = true;
        // Put the unit in a non-flying ship
        helper.create_fleet(unit->object->region, unit, I_LONGBOAT, 1);
        unit->object->flying = false;

        // Now set up some build orders
        stringstream ss;
        ss << "#atlantis " << faction->num << " \"mypassword\"\n";
        ss << "unit " << leader->num << "\n";
        ss << "build raft\n"; // this should create a new fleet with a raft and move the unit into it.
        ss << "unit " << unit->num << "\n";
        ss << "build balloon\n"; // this should create a new fleet with a balloon and move the unit into it.
        helper.parse_orders(faction->num, ss, nullptr);

        expect(leader->object->region->objects.size() == 4_ul); // dummy + shaft + 2 fleets

        helper.run_month_orders();

        expect(leader->object->region->objects.size() == 6_ul); // dummy + shaft + 4 fleets.

        // Check the messages too
        expect(faction->errors.size() == 0_ul); // No errors should be reported
        expect(faction->events.size() == 2_ul); // 2 messages for the builds
        expect(leader->object->num == 102_i); // leader should be in the new fleet
        expect(leader->object->ships.front()->type == I_RAFT); // leader should be in a raft
        expect(unit->object->num == 103_i); // unit should be in the new fleet
        expect(unit->object->ships.front()->type == I_BALLOON); // unit should be in a balloon
    };

    "Only Flying Cross Join behavior"_test = [] {
        UnitTestHelper helper;
        helper.initialize_game();
        helper.setup_turn();
        Globals->NEW_SHIP_JOINS_FLEET_BEHAVIOR  = GameDefs::NewShipJoinsFleetBehavior::ONLY_FLYING_CROSS_JOIN;
        string name("Test Faction");
        Faction *faction = helper.create_faction(name);
        Unit *leader = helper.get_first_unit(faction);
        Unit *unit = helper.create_unit(faction, leader->object->region);
        // Make an adjacent region into water for this test.
        leader->object->region->neighbors[2]->type = R_OCEAN;
        leader->items.SetNum(I_LEADERS, 10);
        leader->items.SetNum(I_WOOD, 20);
        unit->items.SetNum(I_LEADERS, 10);
        unit->items.SetNum(I_FLOATER, 20);

        helper.set_skill_level(leader, S_SHIPBUILDING, 5);
        helper.set_skill_level(unit, S_SHIPBUILDING, 5);

        // Put the leader in a flying ship.
        helper.create_fleet(leader->object->region, leader, I_BALLOON, 1);
        leader->object->flying = true;
        // Put the unit in a non-flying ship
        helper.create_fleet(unit->object->region, unit, I_LONGBOAT, 1);
        unit->object->flying = false;

        // Now set up some build orders
        stringstream ss;
        ss << "#atlantis " << faction->num << " \"mypassword\"\n";
        ss << "unit " << leader->num << "\n";
        ss << "build raft\n"; // this should create a new fleet with a raft and move the unit into it.
        ss << "unit " << unit->num << "\n";
        const auto fleet_name = unit->object->name;
        ss << "build balloon name \"Cloud Runner\"\n"; // The new balloon joins the existing fleet.
        helper.parse_orders(faction->num, ss, nullptr);

        expect(leader->object->region->objects.size() == 4_ul); // dummy + shaft + 2 fleets

        helper.run_month_orders();

        expect(leader->object->region->objects.size() == 5_ul); // dummy + shaft + 3 fleets.

        // Check the messages too
        expect(faction->errors.size() == 0_ul); // No errors should be reported
        expect(faction->events.size() == 3_ul); // Two builds and the notice that the fleet keeps its name.
        expect(leader->object->num == 102_i); // leader should be in the new fleet
        expect(leader->object->ships.front()->type == I_RAFT); // leader should be in a raft
        expect(unit->object->num == 101_i); // unit should be in the same fleet.
        expect(unit->object->name == fleet_name);
        expect(!unit->unfinished_ship_names.contains(I_BALLOON));
        expect(unit->object->ships.front()->type == I_LONGBOAT); // fleet should still have a longboat.
        expect(unit->object->ships.size() == 2_ul); // fleet should have 2 ships.
        expect(unit->object->ships.GetNum(I_BALLOON) == 1_i); // fleet should have a balloon.
    };

    "All Cross Join behavior"_test = [] {
        UnitTestHelper helper;
        helper.initialize_game();
        helper.setup_turn();
        Globals->NEW_SHIP_JOINS_FLEET_BEHAVIOR  = GameDefs::NewShipJoinsFleetBehavior::ALL_CROSS_JOIN;
        string name("Test Faction");
        Faction *faction = helper.create_faction(name);
        Unit *leader = helper.get_first_unit(faction);
        Unit *unit = helper.create_unit(faction, leader->object->region);
        // Make an adjacent region into water for this test.
        leader->object->region->neighbors[2]->type = R_OCEAN;
        leader->items.SetNum(I_LEADERS, 10);
        leader->items.SetNum(I_WOOD, 20);
        unit->items.SetNum(I_LEADERS, 10);
        unit->items.SetNum(I_FLOATER, 20);

        helper.set_skill_level(leader, S_SHIPBUILDING, 5);
        helper.set_skill_level(unit, S_SHIPBUILDING, 5);

        // Put the leader in a flying ship.
        helper.create_fleet(leader->object->region, leader, I_BALLOON, 1);
        leader->object->flying = true;
        // Put the unit in a non-flying ship
        helper.create_fleet(unit->object->region, unit, I_LONGBOAT, 1);
        unit->object->flying = false;

        // Now set up some build orders
        stringstream ss;
        ss << "#atlantis " << faction->num << " \"mypassword\"\n";
        ss << "unit " << leader->num << "\n";
        ss << "build raft\n"; // this should join the raft to the flying fleet and make it non-flying
        ss << "unit " << unit->num << "\n";
        ss << "build balloon\n"; // this should join a balloon to the non-flying fleet.
        helper.parse_orders(faction->num, ss, nullptr);

        expect(leader->object->region->objects.size() == 4_ul); // dummy + shaft + 2 fleets

        helper.run_month_orders();

        expect(leader->object->region->objects.size() == 4_ul); // dummy + shaft + 2 fleets.

        // Check the messages too
        expect(faction->errors.size() == 0_ul); // No errors should be reported
        expect(faction->events.size() == 2_ul); // 2 messages for the builds
        expect(leader->object->num == 100_i); // leader should be in the new fleet
        expect(leader->object->ships.front()->type == I_BALLOON); // leaders fleet should have a balloon.
        expect(leader->object->ships.size() == 2_ul); // leaders fleet should have 2 ships.
        expect(leader->object->ships.GetNum(I_RAFT) == 1_i); // leaders fleet should have a raft.
        expect(leader->object->flying == 0_i); // leaders fleet should be non-flying.

        expect(unit->object->num == 101_i); // unit should be in the same fleet.
        expect(unit->object->ships.front()->type == I_LONGBOAT); // fleet should still have a longboat.
        expect(unit->object->ships.size() == 2_ul); // fleet should have 2 ships.
        expect(unit->object->ships.GetNum(I_BALLOON) == 1_i); // fleet should also have a balloon.
    };
};
