#include "external/boost/ut.hpp"

#include "game.h"
#include "gamedata.h"
#include "testhelper.hpp"

#include <sstream>

// Because boost::ut has it's own concept of events, as does Game, we cannot just use do
// using namespace boost::ut; here. Instead, we alias it, and then use the alias inside the
// closure to make the user defined literals and all the other niceness available.
namespace ut = boost::ut;

// This suite will test various aspects of the Unit class in isolation.
ut::suite<"Unit"> unit_suite = []
{
  using namespace ut;

  "Death inherits the better unfinished hull and its name"_test = []
  {
    UnitTestHelper helper;
    helper.initialize_game();
    helper.setup_turn();
    Faction *faction = helper.create_faction("Shipwrights");
    Unit *recipient = helper.get_first_unit(faction);
    ARegion *region = recipient->object->region;

    const auto inherit = [&](int remaining, const std::string& ship_name) {
      Unit *builder = helper.create_unit(faction, region);
      builder->items.SetNum(I_LONGSHIP, remaining);
      if (!ship_name.empty()) builder->unfinished_ship_names[I_LONGSHIP] = ship_name;
      region->Kill(builder);
      expect(builder->unfinished_ship_names.empty());
    };

    inherit(6, "Silver Wake");
    expect(recipient->items.GetNum(I_LONGSHIP) == 6_i);
    if (expect(recipient->unfinished_ship_names.contains(I_LONGSHIP))) {
      expect(eq(recipient->unfinished_ship_names.at(I_LONGSHIP), std::string("Silver Wake")));
    }

    inherit(6, "Tie");
    inherit(7, "Less Complete");
    expect(recipient->items.GetNum(I_LONGSHIP) == 6_i);
    if (expect(recipient->unfinished_ship_names.contains(I_LONGSHIP))) {
      expect(eq(recipient->unfinished_ship_names.at(I_LONGSHIP), std::string("Silver Wake")));
    }

    inherit(3, "");
    expect(recipient->items.GetNum(I_LONGSHIP) == 3_i);
    expect(!recipient->unfinished_ship_names.contains(I_LONGSHIP));

    inherit(2, "North Star");
    expect(recipient->items.GetNum(I_LONGSHIP) == 2_i);
    if (expect(recipient->unfinished_ship_names.contains(I_LONGSHIP))) {
      expect(eq(recipient->unfinished_ship_names.at(I_LONGSHIP), std::string("North Star")));
    }
  };

  "A unit that cannot swim inherits neither an ocean hull nor its name"_test = []
  {
    UnitTestHelper helper;
    helper.initialize_game();
    helper.setup_turn();
    Faction *faction = helper.create_faction("Shipwrights");
    Unit *recipient = helper.get_first_unit(faction);
    ARegion *region = recipient->object->region;
    const int original_terrain = region->type;
    region->type = R_OCEAN;
    expect(recipient->object->type == O_DUMMY);
    expect(!recipient->CanReallySwim());

    Unit *builder = helper.create_unit(faction, region);
    builder->items.SetNum(I_LONGSHIP, 6);
    builder->unfinished_ship_names[I_LONGSHIP] = "Silver Wake";
    region->Kill(builder);
    region->type = original_terrain;

    expect(recipient->items.GetNum(I_LONGSHIP) == 0_i);
    expect(!recipient->unfinished_ship_names.contains(I_LONGSHIP));
  };

  "Unfinished ship names survive consecutive unit records"_test = []
  {
    Faction faction(1);
    std::list<Faction *> factions{&faction};
    Unit first(501, &faction, 0);
    Unit second(502, &faction, 0);
    first.items.SetNum(I_LONGSHIP, 5);
    first.unfinished_ship_names[I_LONGSHIP] = "Silver Wake";
    first.visited.insert("Test Location");
    second.visited.insert("Other Location");

    std::stringstream save;
    first.Writeout(save);
    second.Writeout(save);

    Unit loaded_first;
    Unit loaded_second;
    loaded_first.Readin(save, factions);
    loaded_second.Readin(save, factions);

    expect(loaded_first.num == 501_i);
    expect(loaded_first.items.GetNum(I_LONGSHIP) == 5_i);
    expect(loaded_first.unfinished_ship_names.size() == 1_ul);
    if (expect(loaded_first.unfinished_ship_names.contains(I_LONGSHIP))) {
      expect(eq(loaded_first.unfinished_ship_names.at(I_LONGSHIP), std::string("Silver Wake")));
    }
    expect(loaded_first.visited.size() == 1_ul);
    expect(loaded_first.visited.contains("Test Location"));
    expect(loaded_second.num == 502_i);
    expect(loaded_second.unfinished_ship_names.empty());
    expect(loaded_second.visited.size() == 1_ul);
    expect(loaded_second.visited.contains("Other Location"));

    loaded_first.DiscardUnfinishedShips();
    expect(loaded_first.items.GetNum(I_LONGSHIP) == 0_i);
    expect(loaded_first.unfinished_ship_names.empty());
  };

  "A stale unfinished ship name leaves the legacy save record unchanged"_test = []
  {
    Faction faction(1);
    Unit unit(503, &faction, 0);
    unit.visited.insert("Test Location");

    std::ostringstream legacy_save;
    unit.Writeout(legacy_save);

    unit.unfinished_ship_names[I_LONGSHIP] = "Silver Wake";
    std::ostringstream save_with_stale_name;
    unit.Writeout(save_with_stale_name);

    expect(eq(save_with_stale_name.str(), legacy_save.str()));
  };

  "Unit id is set correctly"_test = []
  {
    // Create a faction and unit for this test
    Faction *faction = new Faction(1);
    Unit *unit = new Unit(500, faction, 12345);

    // the _i suffix is a user defined literal that allows the framework to output a nicer error text.
    // (ie, if the faction number is not 1 the error will be something like
    // "file:line - test condition [1 == 2]"
    // rather than just
    // "file:line - test condition [false]"
    expect(unit->num == 500_i);

    // Clean up
    delete unit;
    delete faction;
  };

  "set_name appends unit id"_test = []
  {
    // Create a faction and unit for this test
    Faction *faction = new Faction(1);
    Unit *unit = new Unit(500, faction, 12345);

    unit->set_name("Test Unit");
    // In order to have nice output, we need to give the test framework something it knows how to compare.
    // It groks strings, so we'll just compare the string values.  We could compare char * but then we would
    // get just a 'true' or 'false' in the compare, rather than the nice verbose output we get in this case
    // if the strings don't match.
    std::string current = unit->name;
    std::string expected = "Test Unit (500)";
    expect(eq(current, expected));

    // Clean up
    delete unit;
    delete faction;
  };

  "set_name filters illegal characters"_test = []
  {
    // Create a faction and unit for this test
    Faction *faction = new Faction(1);
    Unit *unit = new Unit(500, faction, 12345);

    unit->set_name("Test Unit || bar");
    std::string current = unit->name;
    std::string expected = "Test Unit  bar (500)";
    expect(eq(current, expected));

    // Clean up
    delete unit;
    delete faction;
  };

  "Units with no men have no attribute values"_test = []
  {
    // Create a faction and unit for this test
    Faction *faction = new Faction(1);
    Unit *unit = new Unit(500, faction, 12345);

    // This bug was actually found by the test below, so I am fixing it and adding a test for it as part of this
    // change.  The bug was in the evaluation of GetAttribute for objects usable by non-mages (such as rings) when
    // the unit had no men AND no objects.  In that case, it tested men (0) <= item count (0) and 0 <= 0 is true,
    // so it gave the unit a stealth level of 3.
    int stealth = unit->GetAttribute("stealth");
    expect(stealth == 0_i);
    int observation = unit->GetAttribute("observation");
    expect(observation == 0_i);

    // Clean up
    delete unit;
    delete faction;
  };

  "Units stealth obscures name correctly"_test = []
  {
    // Create a new faction and a new unit for this test
    Faction *faction = new Faction(1);
    Unit *unit = new Unit(500, faction, 12345);
    UnitTestHelper helper;

    unit->set_name("Test Unit");
    unit->SetMen(I_LEADERS, 1);

    helper.set_skill_level(unit, S_STEALTH, 2);

    // We have rank 2 of stealth.
    int stealth = unit->GetAttribute("stealth");
    expect(stealth == 2_i);

    // Someone with no observation should not see the unit's faction, since it's not revealing.
    // Technically they shouldn't even see the unit, but that's handled in the region code, NOT in the unit code.
    // This function is only called if something asserts the unit is visible before calling this.
    std::string current = unit->get_name(0);
    std::string expected = "Test Unit (500)";
    expect(eq(current, expected));

    // Someone with observation 2 should not see the unit's faction.
    current = unit->get_name(2);
    expected = "Test Unit (500)";
    expect(eq(current, expected));

    // Someone with observation 3 should see the unit's faction.
    current = unit->get_name(3);
    expected = "Test Unit (500), Faction (1)";
    expect(eq(current, expected));

    // Clean up
    delete unit;
    delete faction;
  };
};
