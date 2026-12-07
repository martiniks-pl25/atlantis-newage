#include "external/boost/ut.hpp"

#include "game.h"
#include "gamedata.h"
#include "aregion.h"
#include "testhelper.hpp"

#include <sstream>

namespace ut = boost::ut;

// Deep-ocean movement under SWIMMERS_COASTAL_ONLY:
//   - wandering monsters that swim roam the open ocean (krakens, merfolk, ...);
//   - player swimmers stay on the coastal shelf and in lakes;
//   - a player swimmer carried by a sea creature may cross deep water.
//
// Deep ocean here is an ocean hex whose every neighbour is water
// (ARegion::IsDeepOcean).
ut::suite<"DeepOceanSwimmers"> deep_ocean_swimmers_suite = [] {
    using namespace ut;

    // Wire src (coastal ocean: has a land neighbour) south to dest (deep ocean:
    // only water neighbours). Both directions of the passage are wired.
    auto wire_coastal_to_deep = [](UnitTestHelper &helper, ARegion *&src, ARegion *&dest) {
        src  = helper.get_region(1, 1, 0);
        dest = helper.get_region(0, 2, 0);
        // Odd x+y is not a hex on the grid: GetRegion returns null there.
        ARegion *land = helper.get_region(0, 0, 0);

        for (int d = 0; d < NDIRS; d++) {
            src->neighbors[d]  = nullptr;
            dest->neighbors[d] = nullptr;
        }
        src->type  = R_OCEAN;
        dest->type = R_OCEAN;
        land->type = R_PLAIN;
        src->neighbors[D_NORTH]  = land;   // keeps src on the coastal side
        src->neighbors[D_SOUTH]  = dest;
        dest->neighbors[D_NORTH] = src;    // dest's only neighbour is water
    };

    // Give a unit a single-step MOVE order in a direction, bypassing the order
    // parser (which does not accept orders for the monster faction).
    auto order_move = [](Unit *u, int dir) {
        auto *mo = new MoveOrder;
        mo->advancing = 0;
        auto *md = new MoveDir;
        md->dir = dir;
        mo->dirs.push_back(md);
        u->monthorders = mo;
    };

    "A swimming monster can enter deep ocean"_test = [&] {
        UnitTestHelper helper;
        helper.initialize_game();
        helper.setup_turn();

        ARegion *src = nullptr;
        ARegion *dest = nullptr;
        wire_coastal_to_deep(helper, src, dest);
        helper.clear_npc_units_in_region(src);
        helper.clear_npc_units_in_region(dest);

        int saved_coastal = Globals->SWIMMERS_COASTAL_ONLY;
        int saved_weather = Globals->WEATHER_EXISTS;
        Globals->SWIMMERS_COASTAL_ONLY = 1;
        Globals->WEATHER_EXISTS = 0;

        expect(dest->IsDeepOcean() == 1) << "the target hex must be deep ocean";
        expect(src->IsDeepOcean() == 0) << "the start hex must be coastal ocean";

        Unit *kraken = helper.create_monster(src, I_KRAKEN, 1);
        kraken->guard = GUARD_NONE;
        order_move(kraken, D_SOUTH);

        expect(kraken->CalcMovePoints(src) > 0) << "the kraken must have movement points";

        helper.move_units();

        expect(kraken->object != nullptr && kraken->object->region == dest)
            << "a kraken (swimming monster) must be able to enter deep ocean";

        Globals->SWIMMERS_COASTAL_ONLY = saved_coastal;
        Globals->WEATHER_EXISTS = saved_weather;
    };

    "Lizardmen cannot enter deep ocean"_test = [&] {
        UnitTestHelper helper;
        helper.initialize_game();
        helper.setup_turn();

        ARegion *src = nullptr;
        ARegion *dest = nullptr;
        wire_coastal_to_deep(helper, src, dest);
        helper.clear_npc_units_in_region(src);
        helper.clear_npc_units_in_region(dest);

        int saved_coastal = Globals->SWIMMERS_COASTAL_ONLY;
        int saved_weather = Globals->WEATHER_EXISTS;
        Globals->SWIMMERS_COASTAL_ONLY = 1;
        Globals->WEATHER_EXISTS = 0;

        Faction *faction = helper.create_faction("Lizards");
        Unit *unit = helper.create_unit(faction, src);
        unit->items.SetNum(I_LEADERS, 0);
        unit->items.SetNum(I_LIZARDMAN, 5);  // weight 50, swim 75
        // Player units start with NOCROSS_WATER; clear it so the deep-ocean
        // rule, not the "won't cross water at all" default, is what is tested.
        unit->SetFlag(FLAG_NOCROSS_WATER, 0);

        std::stringstream ss;
        ss << "#atlantis " << faction->num << "\n";
        ss << "unit " << unit->num << "\n";
        ss << "move S\n";
        helper.parse_orders(faction->num, ss);

        expect(unit->CalcMovePoints(src) > 0) << "the lizardmen must have movement points";
        expect(unit->CanSwimTo(dest) == 0)
            << "the deep-ocean rule must be what stops the lizardmen";

        helper.move_units();

        expect(unit->object != nullptr && unit->object->region == src)
            << "lizardmen swimming on their own stay out of deep ocean";

        Globals->SWIMMERS_COASTAL_ONLY = saved_coastal;
        Globals->WEATHER_EXISTS = saved_weather;
    };

    "Lizardmen carried by a turtle enter deep ocean"_test = [&] {
        UnitTestHelper helper;
        helper.initialize_game();
        helper.setup_turn();

        ARegion *src = nullptr;
        ARegion *dest = nullptr;
        wire_coastal_to_deep(helper, src, dest);
        helper.clear_npc_units_in_region(src);
        helper.clear_npc_units_in_region(dest);

        int saved_coastal = Globals->SWIMMERS_COASTAL_ONLY;
        int saved_weather = Globals->WEATHER_EXISTS;
        Globals->SWIMMERS_COASTAL_ONLY = 1;
        Globals->WEATHER_EXISTS = 0;

        Faction *faction = helper.create_faction("Riders");
        Unit *unit = helper.create_unit(faction, src);
        unit->items.SetNum(I_LEADERS, 0);
        unit->items.SetNum(I_LIZARDMAN, 1);  // weight 10, swim 15
        unit->items.SetNum(I_TURT, 1);       // weight 50, swim 70, ride 70
        // total: weight 60, swim 85, ride 70 -> the turtle carries the unit
        unit->SetFlag(FLAG_NOCROSS_WATER, 0);

        std::stringstream ss;
        ss << "#atlantis " << faction->num << "\n";
        ss << "unit " << unit->num << "\n";
        ss << "move S\n";
        helper.parse_orders(faction->num, ss);

        expect(unit->CalcMovePoints(src) > 0) << "the riders must have movement points";
        expect(unit->CanSwimTo(dest) == 1)
            << "a unit carried by a sea creature may cross deep water";

        helper.move_units();

        expect(unit->object != nullptr && unit->object->region == dest)
            << "lizardmen carried by a turtle must enter deep ocean";

        Globals->SWIMMERS_COASTAL_ONLY = saved_coastal;
        Globals->WEATHER_EXISTS = saved_weather;
    };
};
