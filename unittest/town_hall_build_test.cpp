#include "external/boost/ut.hpp"
#include "external/nlohmann/json.hpp"

using json = nlohmann::json;

#include "game.h"
#include "gamedata.h"
#include "namegen.h"
#include "object.h"
#include "rng.hpp"
#include "testhelper.hpp"

namespace ut = boost::ut;

using namespace std;

namespace {
    // Find any region without a settlement (wilderness or underworld).
    ARegion *find_wilderness(UnitTestHelper& helper) {
        for (const auto r : helper.get_regions()) {
            if (r->town == nullptr) return r;
        }
        return nullptr;
    }

    // Count Town Hall objects in a region (any state, including incomplete).
    size_t count_town_halls(ARegion *r) {
        size_t n = 0;
        for (const auto o : r->objects) if (o->type == O_TOWN_HALL) n++;
        return n;
    }

    bool any_error_contains(Faction *f, const string& fragment) {
        for (const auto& e : f->errors) {
            if (e.message.find(fragment) != string::npos) return true;
        }
        return false;
    }
}

ut::suite<"Town Hall Build"> town_hall_build_suite = [] {
    using namespace ut;

    "Town Hall builds successfully in a settlement"_test = [] {
        UnitTestHelper helper;
        helper.initialize_game();
        helper.setup_turn();

        Faction *faction = helper.create_faction("Test Faction");
        Unit *leader = helper.get_first_unit(faction);
        ARegion *r = leader->object->region;
        expect(r->town != nullptr) << "starting region must have a settlement";
        if (!r->town) return;
        r->town->name = "old NorthGate";

        leader->items.SetNum(I_WOOD, 30);
        helper.set_skill_level(leader, S_BUILDING, 3);

        size_t before = r->objects.size();

        stringstream ss;
        ss << "#atlantis " << faction->num << " \"mypassword\"\n";
        ss << "unit " << leader->num << "\n";
        ss << "build \"Town Hall\"\n";
        helper.parse_orders(faction->num, ss, nullptr);
        helper.run_month_orders();

        expect(faction->errors.size() == 0_ul) << "no errors expected when building first Town Hall";
        expect(r->objects.size() == before + 1) << "a new building object must be created";
        expect(count_town_halls(r) == 1_ul) << "exactly one Town Hall must exist";
        const auto suffix = " [" + to_string(leader->object->num) + "]";
        expect(leader->object->name == "old NorthGate Council House" + suffix);

        r->town->name = "New Northgate";
        helper.run_auto_name_buildings();
        expect(leader->object->name == "old NorthGate Council House" + suffix);
    };

    "An explicit Town Hall name takes precedence over the settlement default"_test = [] {
        UnitTestHelper helper;
        helper.initialize_game();
        helper.setup_turn();
        Faction *faction = helper.create_faction("Test Faction");
        Unit *leader = helper.get_first_unit(faction);
        leader->items.SetNum(I_WOOD, 30);
        helper.set_skill_level(leader, S_BUILDING, 3);

        stringstream ss;
        ss << "#atlantis " << faction->num << " \"mypassword\"\n"
           << "unit " << leader->num << "\nbuild \"Town Hall\" name \"The Commons\"\n";
        helper.parse_orders(faction->num, ss, nullptr);
        helper.run_month_orders();
        helper.run_auto_name_buildings();

        expect(leader->object->type == O_TOWN_HALL);
        expect(leader->object->name == "The Commons [" + to_string(leader->object->num) + "]");
        expect(faction->errors.empty());
    };

    "Town Hall placeholder names use the settlement or the Council House fallback"_test = [] {
        UnitTestHelper helper;
        helper.initialize_game();
        helper.setup_turn();
        Faction *faction = helper.create_faction("Test Faction");
        ARegion *r = helper.get_first_unit(faction)->object->region;
        ARegion *wild = find_wilderness(helper);
        expect(r->town != nullptr && wild != nullptr);
        if (!r->town || !wild) return;

        helper.create_building(r, nullptr, O_TOWN_HALL);
        helper.create_building(wild, nullptr, O_TOWN_HALL);
        Object *hall = r->objects.back();
        Object *wild_hall = wild->objects.back();
        const auto suffix = " [" + to_string(hall->num) + "]";
        r->town->name = "old NorthGate";
        helper.run_auto_name_buildings();
        expect(hall->name == "old NorthGate Council House" + suffix);
        expect(wild_hall->name == "Council House [" + to_string(wild_hall->num) + "]");

        r->town->name.clear();
        hall->set_name("Building");
        helper.run_auto_name_buildings();
        expect(hall->name == "Council House" + suffix);

        hall->set_name("Khuz Thrum Zal");
        helper.run_auto_name_buildings();
        expect(hall->name == "Khuz Thrum Zal" + suffix);
    };

    "Cannot build a second Town Hall in the same region"_test = [] {
        UnitTestHelper helper;
        helper.initialize_game();
        helper.setup_turn();

        Faction *faction = helper.create_faction("Test Faction");
        Unit *leader = helper.get_first_unit(faction);
        ARegion *r = leader->object->region;
        Unit *builder = helper.create_unit(faction, r);

        // Pre-existing completed Town Hall.
        helper.create_building(r, nullptr, O_TOWN_HALL);
        expect(count_town_halls(r) == 1_ul);

        builder->items.SetNum(I_WOOD, 30);
        helper.set_skill_level(builder, S_BUILDING, 3);

        stringstream ss;
        ss << "#atlantis " << faction->num << " \"mypassword\"\n";
        ss << "unit " << builder->num << "\n";
        ss << "build \"Town Hall\"\n";
        helper.parse_orders(faction->num, ss, nullptr);
        helper.run_month_orders();

        expect(count_town_halls(r) == 1_ul) << "the second Town Hall must not be created";
        expect(faction->errors.size() >= 1_ul) << "an error must be reported";
        expect(any_error_contains(faction, "can only exist once")) << "error must mention the one-per-region rule";
    };

    "Cannot build a second Town Hall while another is incomplete"_test = [] {
        UnitTestHelper helper;
        helper.initialize_game();
        helper.setup_turn();

        Faction *faction = helper.create_faction("Test Faction");
        Unit *leader = helper.get_first_unit(faction);
        ARegion *r = leader->object->region;
        Unit *builder = helper.create_unit(faction, r);

        helper.create_building(r, nullptr, O_TOWN_HALL);
        // Mark the existing hall as still under construction.
        for (const auto o : r->objects) {
            if (o->type == O_TOWN_HALL) { o->incomplete = ObjectDefs[O_TOWN_HALL].cost; break; }
        }
        expect(count_town_halls(r) == 1_ul);

        builder->items.SetNum(I_WOOD, 30);
        helper.set_skill_level(builder, S_BUILDING, 3);

        stringstream ss;
        ss << "#atlantis " << faction->num << " \"mypassword\"\n";
        ss << "unit " << builder->num << "\n";
        ss << "build \"Town Hall\"\n";
        helper.parse_orders(faction->num, ss, nullptr);
        helper.run_month_orders();

        expect(count_town_halls(r) == 1_ul) << "incomplete hall still counts as the unique one";
        expect(faction->errors.size() >= 1_ul);
        expect(any_error_contains(faction, "can only exist once"));
    };

    "Town Hall cannot be built in a region without a settlement"_test = [] {
        UnitTestHelper helper;
        helper.initialize_game();
        helper.setup_turn();

        Faction *faction = helper.create_faction("Test Faction");
        ARegion *wild = find_wilderness(helper);
        expect(wild != nullptr) << "test world must contain at least one wilderness region";
        if (!wild) return;

        Unit *builder = helper.create_unit(faction, wild);
        builder->items.SetNum(I_WOOD, 30);
        helper.set_skill_level(builder, S_BUILDING, 3);

        size_t before = wild->objects.size();

        stringstream ss;
        ss << "#atlantis " << faction->num << " \"mypassword\"\n";
        ss << "unit " << builder->num << "\n";
        ss << "build \"Town Hall\"\n";
        helper.parse_orders(faction->num, ss, nullptr);

        expect(wild->objects.size() == before) << "no new object must be created in wilderness";
        expect(count_town_halls(wild) == 0_ul);
        expect(faction->errors.size() >= 1_ul);
        expect(any_error_contains(faction, "can only be built in settlements"));
    };

    "Towers use their own default names"_test = [] {
        UnitTestHelper helper;
        helper.initialize_game();
        helper.setup_turn();

        Faction *faction = helper.create_faction("Test Faction");
        Unit *leader = helper.get_first_unit(faction);
        ARegion *r = leader->object->region;
        leader->items.SetNum(I_STONE, 10);
        helper.set_skill_level(leader, S_BUILDING, 1);

        stringstream ss;
        ss << "#atlantis " << faction->num << " \"mypassword\"\n";
        ss << "unit " << leader->num << "\n";
        ss << "build tower\n";
        helper.parse_orders(faction->num, ss, nullptr);
        const auto rng_before_build = rng::generator();
        const string default_name = getFortressName(ObjectDefs[O_TOWER]);
        rng::generator() = rng_before_build;
        helper.game_object().AddNewBuildings(r);

        // Find the freshly-created tower.
        Object *tower = nullptr;
        for (const auto o : r->objects) if (o->type == O_TOWER) { tower = o; break; }
        expect(tower != nullptr) << "tower must be created";
        if (!tower) return;

        helper.run_auto_name_buildings();
        expect(tower->name == default_name + " [" + to_string(tower->num) + "]");
    };

    "Continuing build of an incomplete Town Hall does not violate one-per-region"_test = [] {
        UnitTestHelper helper;
        helper.initialize_game();
        helper.setup_turn();

        Faction *faction = helper.create_faction("Test Faction");
        Unit *leader = helper.get_first_unit(faction);
        ARegion *r = leader->object->region;

        helper.create_building(r, leader, O_TOWN_HALL);
        Object *hall = nullptr;
        for (const auto o : r->objects) if (o->type == O_TOWN_HALL) { hall = o; break; }
        expect(hall != nullptr);
        if (!hall) return;
        hall->incomplete = ObjectDefs[O_TOWN_HALL].cost; // 30, fresh start

        leader->items.SetNum(I_WOOD, 30);
        helper.set_skill_level(leader, S_BUILDING, 3);

        // BUILD without an object name = continue current building (the hall the unit sits in).
        stringstream ss;
        ss << "#atlantis " << faction->num << " \"mypassword\"\n";
        ss << "unit " << leader->num << "\n";
        ss << "build\n";
        helper.parse_orders(faction->num, ss, nullptr);

        expect(faction->errors.size() == 0_ul) << "continuing build must not be blocked by ONE_PER_REGION";
        expect(count_town_halls(r) == 1_ul);
    };

    "Two units in the same region cannot both build a Town Hall in one turn"_test = [] {
        // Guards the race where two builders issue BUILD in the same turn when no
        // Town Hall exists yet. ONE_PER_REGION is enforced in AddNewBuildings so
        // exactly one hall is created and the other unit receives an error.
        UnitTestHelper helper;
        helper.initialize_game();
        helper.setup_turn();

        Faction *faction = helper.create_faction("Test Faction");
        Unit *u1 = helper.get_first_unit(faction);
        ARegion *r = u1->object->region;
        expect(r->town != nullptr) << "starting region must have a settlement";
        expect(count_town_halls(r) == 0_ul) << "starting region must have no Town Hall";

        Unit *u2 = helper.create_unit(faction, r);

        u1->items.SetNum(I_WOOD, 30);
        u2->items.SetNum(I_WOOD, 30);
        helper.set_skill_level(u1, S_BUILDING, 3);
        helper.set_skill_level(u2, S_BUILDING, 3);

        stringstream ss;
        ss << "#atlantis " << faction->num << " \"mypassword\"\n";
        ss << "unit " << u1->num << "\n";
        ss << "build \"Town Hall\"\n";
        ss << "unit " << u2->num << "\n";
        ss << "build \"Town Hall\"\n";
        helper.parse_orders(faction->num, ss, nullptr);
        helper.run_month_orders();

        expect(count_town_halls(r) == 1_ul) << "at most one Town Hall must be created in a single turn";
        expect(faction->errors.size() >= 1_ul) << "the loser of the race must receive an error";
        expect(any_error_contains(faction, "can only exist once")) << "error must mention the one-per-region rule";
    };

    "BUILD Town Hall in region with existing Town Hall produces no parse-time error"_test = [] {
        // Regression: Unit (4862) was inside a Town Hall, boarded a ship, and sailed to a
        // region without a Town Hall. The parse-time ONE_PER_REGION check fired against the
        // source region (where a Town Hall existed) and incorrectly blocked the BUILD order.
        // Fix: ONE_PER_REGION is enforced only at execution time in AddNewBuildings, not at
        // parse time, because at parse time we cannot know where the unit will be after movement.
        UnitTestHelper helper;
        helper.initialize_game();
        helper.setup_turn();

        Faction *faction = helper.create_faction("Test Faction");
        Unit *leader = helper.get_first_unit(faction);
        ARegion *r = leader->object->region;
        expect(r->town != nullptr) << "starting region must have a settlement";

        helper.create_building(r, nullptr, O_TOWN_HALL);
        expect(count_town_halls(r) == 1_ul);

        Unit *builder = helper.create_unit(faction, r);
        builder->items.SetNum(I_WOOD, 30);
        helper.set_skill_level(builder, S_BUILDING, 3);

        stringstream ss;
        ss << "#atlantis " << faction->num << " \"mypassword\"\n";
        ss << "unit " << builder->num << "\n";
        ss << "build \"Town Hall\"\n";
        helper.parse_orders(faction->num, ss, nullptr);

        expect(faction->errors.size() == 0_ul)
            << "parse-time must not block BUILD when current region has a Town Hall "
               "(unit may sail to a different region before the order executes)";
    };
};
