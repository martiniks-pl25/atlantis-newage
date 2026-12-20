#include "external/boost/ut.hpp"
#include "external/nlohmann/json.hpp"

using json = nlohmann::json;

#include "game.h"
#include "gamedata.h"
#include "testhelper.hpp"

namespace ut = boost::ut;

using namespace std;

// This suite will test various aspects of the Build Order functionality.
ut::suite<"Build Order"> build_order_suite = [] {
    using namespace ut;

    "Typed BUILD COMPLETE and HELP retain materials, and a bare BUILD can switch them"_test = [] {
        UnitTestHelper helper;
        helper.initialize_game();
        helper.setup_turn();
        Faction *faction = helper.create_faction("Test Faction");
        Unit *builder = helper.get_first_unit(faction);
        ARegion *region = builder->object->region;
        Unit *worker = helper.create_unit(faction, region);
        Unit *repairer = helper.create_unit(faction, region);
        helper.create_building(region, builder, O_FARM);
        helper.create_building(region, repairer, O_TOWER);
        builder->object->incomplete = 10;
        repairer->object->incomplete = 10;
        for (auto *unit : {builder, worker}) {
            unit->items.SetNum(I_LEADERS, 1);
            unit->items.SetNum(I_WOOD, 10);
            unit->items.SetNum(I_STONE, 10);
            helper.set_skill_level(unit, S_FARMING, 3);
        }
        repairer->items.SetNum(I_LEADERS, 1);
        repairer->items.SetNum(I_STONE, 10);
        helper.set_skill_level(repairer, S_BUILDING, 1);

        stringstream start;
        start << "#atlantis " << faction->num << " \"mypassword\"\n"
              << "unit " << builder->num << "\nbuild farm wood complete\n"
              << "unit " << worker->num << "\nbuild help " << builder->num << " stone complete\n"
              << "unit " << repairer->num << "\nbuild complete\n";
        helper.parse_orders(faction->num, start, nullptr);
        helper.run_month_orders();

        expect(builder->object->incomplete == 4_i);
        expect(builder->items.GetNum(I_WOOD) == 7_i);
        expect(builder->items.GetNum(I_STONE) == 10_i);
        expect(worker->items.GetNum(I_WOOD) == 10_i);
        expect(worker->items.GetNum(I_STONE) == 7_i);
        expect(repairer->object->incomplete == 9_i);
        if (builder->oldorders.empty() || worker->oldorders.empty() || repairer->oldorders.empty()) {
            expect(false) << "All incomplete BUILD orders should repeat";
            return;
        }
        const auto build_repeat = builder->oldorders.front();
        const auto help_repeat = worker->oldorders.front();
        expect(build_repeat == "BUILD Farm WOOD COMPLETE");
        expect(help_repeat == "BUILD HELP " + to_string(builder->num) + " STONE COMPLETE");
        expect(repairer->oldorders.front() == "BUILD COMPLETE");

        builder->oldorders.clear();
        worker->oldorders.clear();
        stringstream finish;
        finish << "#atlantis " << faction->num << " \"mypassword\"\n"
               << "unit " << builder->num << "\nBUILD STONE COMPLETE\n"
               << "unit " << worker->num << "\n" << help_repeat << "\n";
        helper.parse_orders(faction->num, finish, nullptr);
        helper.run_month_orders();

        expect(builder->object->incomplete <= 0_i);
        expect(builder->items.GetNum(I_WOOD) == 7_i);
        expect(builder->items.GetNum(I_STONE) == 7_i);
        expect(worker->items.GetNum(I_WOOD) == 10_i);
        expect(worker->items.GetNum(I_STONE) == 6_i);
        expect(builder->oldorders.empty());
        expect(worker->oldorders.empty());
        expect(faction->errors.empty());
    };

    "Build order processes valid input correctly"_test = [] {
        // validate that all variants of the build order parse correctly.
        UnitTestHelper helper;
        helper.initialize_game();
        helper.setup_turn();
        string name("Test Faction");
        Faction *faction = helper.create_faction(name);
        Unit *leader = helper.get_first_unit(faction);
        Unit *unit = helper.create_unit(faction, leader->object->region);
        Unit *unit2 = helper.create_unit(faction, leader->object->region);
        Unit *unit3 = helper.create_unit(faction, leader->object->region);
        Unit *unit4 = helper.create_unit(faction, leader->object->region);
        leader->items.SetNum(I_STONE, 5);
        unit->items.SetNum(I_STONE, 5);
        unit2->items.SetNum(I_STONE, 5);
        unit3->items.SetNum(I_STONE, 5);
        unit4->items.SetNum(I_STONE, 5);

        helper.set_skill_level(leader, S_BUILDING, 1);
        helper.set_skill_level(unit, S_BUILDING, 1);
        helper.set_skill_level(unit2, S_BUILDING, 1);
        helper.set_skill_level(unit3, S_BUILDING, 1);
        helper.set_skill_level(unit4, S_BUILDING, 1);

        helper.create_building(leader->object->region, unit4, O_TOWER);
        unit4->object->incomplete = 10; // Set the tower to be incomplete for testin

        // Test a simple build order
        stringstream ss;
        ss << "#atlantis " << faction->num << " \"mypassword\"\n";
        ss << "unit " << leader->num << "\n";
        ss << "build tower\n"; // this should start a new tower and not carry over to the next month orders
        ss << "unit " << unit->num << "\n";
        ss << "build help " << leader->num << "\n"; // build help with 1 unit and not carry over.
        ss << "unit " << unit2->num << "\n";
        ss << "build tower complete\n"; // build a different tower until completion and carry over to next month.
        ss << "unit " << unit3->num << "\n";
        ss << "build help " << unit2->num << " complete\n"; // this should carry over.
        ss << "unit " << unit4->num << "\n";
        ss << "build tower complete\n"; // this should continue to build the tower they are in and carry over.

        helper.parse_orders(faction->num, ss, nullptr);

        expect(static_cast<BuildOrder *>(leader->monthorders)->new_building == O_TOWER);
        expect(static_cast<BuildOrder *>(unit2->monthorders)->until_complete);
        expect(static_cast<BuildOrder *>(unit3->monthorders)->target->unitnum == unit2->num);
        expect(leader->object->region->objects.size() == 3_ul); // dummy + shaft + tower

        helper.run_month_orders();

        expect(leader->oldorders.empty() == "true"_b);
        expect(unit->oldorders.empty() == "true"_b);
        expect(leader->object->incomplete == 8_i);
        expect(unit2->oldorders.front() == "BUILD Tower COMPLETE");
        expect(unit3->oldorders.front() == "BUILD HELP " + to_string(unit2->num) + " COMPLETE");
        expect(unit2->object->incomplete == 8_i);
        expect(unit4->oldorders.front() == "BUILD Tower COMPLETE");
        expect(unit4->object->incomplete == 9_i);

        expect(leader->object->region->objects.size() == 5_ul); // dummy + shaft + 3 towers.

        // Check the messages too
        expect(faction->errors.size() == 0_ul); // No errors should be reported
        expect(faction->events.size() == 7_ul); // 7 messages: 5 build work events + 2 "Construction started" events for new towers
    };

    "BUILD accepts modifiers in any order and preserves the legacy ship target"_test = [] {
        UnitTestHelper helper;
        helper.initialize_game();
        helper.setup_turn();
        string faction_name("Test Faction");
        Faction *faction = helper.create_faction(faction_name);
        Unit *leader = helper.get_first_unit(faction);
        ARegion *region = leader->object->region;
        Unit *current = helper.create_unit(faction, region);
        Unit *legacy = helper.create_unit(faction, region);
        Unit *assistant = helper.create_unit(faction, region);
        current->items.SetNum(I_LONGSHIP, 5);
        legacy->items.SetNum(I_LONGSHIP, 5);
        helper.create_building(region, current, O_FARM);

        stringstream orders;
        orders << "#atlantis " << faction->num << " \"mypassword\"\n";
        orders << "unit " << leader->num << "\nbuild farm complete name \"East Farm\" wood\n";
        orders << "unit " << current->num << "\nbuild complete stone\n";
        orders << "unit " << legacy->num << "\nbuild complete\n";
        orders << "unit " << assistant->num << "\nbuild help " << leader->num << " complete stone\n";
        helper.parse_orders(faction->num, orders, nullptr);

        expect(faction->errors.empty());
        auto *typed_order = static_cast<BuildOrder *>(leader->monthorders);
        auto *current_order = static_cast<BuildOrder *>(current->monthorders);
        auto *legacy_order = static_cast<BuildOrder *>(legacy->monthorders);
        auto *help_order = static_cast<BuildOrder *>(assistant->monthorders);
        if (!expect(typed_order && current_order && legacy_order && help_order)) return;
        expect(typed_order->initial_name == "East Farm");
        expect(typed_order->new_building == O_FARM);
        expect(typed_order->preferred_material == I_WOOD);
        expect(typed_order->until_complete);
        expect(current->build == 0_i);
        expect(current_order->preferred_material == I_STONE);
        expect(current_order->until_complete);
        expect(legacy->build == -I_LONGSHIP);
        expect(legacy_order->until_complete);
        expect(help_order->preferred_material == I_STONE);
        expect(help_order->until_complete);
    };

    "BUILD checker validates modifier syntax"_test = [] {
        UnitTestHelper helper;
        helper.initialize_game();
        helper.setup_turn();
        string faction_name("Test Faction");
        Faction *faction = helper.create_faction(faction_name);
        Unit *leader = helper.get_first_unit(faction);
        faction->password = "mypassword";

        stringstream orders;
        orders << "#atlantis " << faction->num << " \"mypassword\"\n";
        orders << "unit " << leader->num << "\n";
        orders << "build farm complete name \"East Farm\" wood\n";
        orders << "build farm name\n";
        orders << "build help " << leader->num << " name \"East Farm\"\n";
        orders << "build farm complete extra\n";
        orders << "build farm wood stone\n";
        orders << "build complete name \"River Wind\"\n";
        orders << "steal 25 raft\n";
        orders << "unit 25\nbuild raft stone complete\n";
        stringstream report;
        orders_check checker(report);
        helper.parse_orders(faction->num, orders, &checker);

        expect(checker.numerrors == 6_i);
        expect(report.str().find("BUILD: NAME requires a building or ship type.") != string::npos);
        expect(report.str().find("STEAL: Cannot steal unfinished ships.") != string::npos);
        expect(report.str().find("*** Warning: BUILD: Raft uses its own recipe.") != string::npos);
    };

    "BUILD rejects a bare name and a typed ship keeps its own recipe"_test = [] {
        UnitTestHelper helper;
        helper.initialize_game();
        helper.setup_turn();
        Faction *faction = helper.create_faction("Test Faction");
        Unit *builder = helper.get_first_unit(faction);
        ARegion *region = builder->object->region;
        Unit *target = helper.create_unit(faction, region);
        region->neighbors[2]->type = R_OCEAN;
        builder->items.SetNum(I_LEADERS, 1);
        builder->items.SetNum(I_RAFT, ItemDefs[I_RAFT].pMonths);
        builder->items.SetNum(I_WOOD, 1);
        builder->items.SetNum(I_STONE, 1);
        target->items.SetNum(I_RAFT, 1);
        helper.set_skill_level(builder, S_SHIPBUILDING, 1);
        const string prefix = "#atlantis " + to_string(faction->num) + " \"mypassword\"\nunit " +
                              to_string(builder->num) + "\n";

        istringstream invalid(prefix + "BUILD NAME \"Dry Dock\"\nSTEAL " + to_string(target->num) + " RAFT\n");
        helper.parse_orders(faction->num, invalid, nullptr);
        expect(builder->monthorders == nullptr);
        expect(builder->stealthorders == nullptr);
        expect(faction->errors.size() == 2_ul);

        istringstream build(prefix + "BUILD RAFT STONE NAME \"River Wind\" COMPLETE\n");
        helper.parse_orders(faction->num, build, nullptr);
        auto *order = static_cast<BuildOrder *>(builder->monthorders);
        if (!expect(order != nullptr)) return;
        expect(order->preferred_material == -1_i);
        expect(faction->errors.size() == 3_ul);
        helper.run_month_orders();
        expect(builder->items.GetNum(I_RAFT) == ItemDefs[I_RAFT].pMonths - 1);
        expect(builder->items.GetNum(I_WOOD) == 0_i);
        expect(builder->items.GetNum(I_STONE) == 1_i);
        expect(builder->unfinished_ship_names.contains(I_RAFT));
    };

    "BUILD names new construction and preserves the name of a continued building"_test = [] {
        UnitTestHelper helper;
        helper.initialize_game();
        helper.setup_turn();
        Faction *faction = helper.create_faction("Test Faction");
        Unit *leader = helper.get_first_unit(faction);
        leader->items.SetNum(I_STONE, 2);
        helper.set_skill_level(leader, S_BUILDING, 1);

        stringstream start_orders;
        start_orders << "#atlantis " << faction->num << " \"mypassword\"\n";
        start_orders << "unit " << leader->num << "\nbuild tower name \"East Watch\" complete\n";
        helper.parse_orders(faction->num, start_orders, nullptr);
        helper.run_month_orders();

        Object *tower = leader->object;
        expect(tower->type == O_TOWER);
        expect(tower->incomplete > 0);
        const string expected_name = "East Watch [" + to_string(tower->num) + "]";
        expect(tower->name == expected_name);

        stringstream continue_orders;
        continue_orders << "#atlantis " << faction->num << " \"mypassword\"\n";
        continue_orders << "unit " << leader->num << "\nbuild tower complete name \"West Watch\"\n";
        helper.parse_orders(faction->num, continue_orders, nullptr);
        helper.run_month_orders();

        expect(leader->object == tower);
        expect(tower->name == expected_name);
        expect(faction->errors.empty());
    };
};
