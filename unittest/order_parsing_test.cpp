#include "external/boost/ut.hpp"
#include "external/nlohmann/json.hpp"

using json = nlohmann::json;

#include "game.h"
#include "gamedata.h"
#include "testhelper.hpp"
#include "items.h"
#include <iostream>
#include "orders.h"

// Because boost::ut has it's own concept of events, as does Game, we cannot just use
// using namespace boost::ut; here. Instead, we alias it, and then use the alias inside the
// closure to make the user defined literals and all the other niceness available.
namespace ut = boost::ut;

// This suite will test various aspects of order parsing in Atlantis
ut::suite<"order_parsing"> order_parsing_suite = []
{
  using namespace ut;

  "WEAPON order accepts multiple items"_test = [] {
    UnitTestHelper helper;

    // Enable the items needed for the test
    helper.enable(UnitTestHelper::Type::ITEM, I_SWORD, true);
    helper.enable(UnitTestHelper::Type::ITEM, I_LONGBOW, true);

    helper.initialize_game();
    helper.setup_turn();

    // Create test faction with a unit
    Faction *faction = helper.create_faction("Test Faction");
    Unit *unit = helper.get_first_unit(faction);

    // Add weapons to the unit and make the faction discover them
    unit->items.SetNum(I_SWORD, 1);
    unit->items.SetNum(I_LONGBOW, 1);
    faction->DiscoverItem(I_SWORD, 1, 1);
    faction->DiscoverItem(I_LONGBOW, 1, 1);

    // Parse the WEAPON order with multiple weapons
    std::stringstream ss;
    ss << "#atlantis " << faction->num << "\n";
    ss << "unit " << unit->num << "\n";
    ss << "WEAPON sword longbow\n";
    helper.parse_orders(faction->num, ss, nullptr);

    // Verify the weapons are set correctly
    expect(unit->readyWeapon[0] == I_SWORD);
    expect(unit->readyWeapon[1] == I_LONGBOW);
  };

  "ARMOR order accepts multiple items"_test = [] {
    UnitTestHelper helper;

    // Enable the items needed for the test
    helper.enable(UnitTestHelper::Type::ITEM, I_CHAINARMOR, true);
    helper.enable(UnitTestHelper::Type::ITEM, I_PLATEARMOR, true);

    helper.initialize_game();
    helper.setup_turn();

    // Create test faction with a unit
    Faction *faction = helper.create_faction("Test Faction");
    Unit *unit = helper.get_first_unit(faction);

    // Add armor to the unit and make the faction discover them
    unit->items.SetNum(I_CHAINARMOR, 1);
    unit->items.SetNum(I_PLATEARMOR, 1);
    faction->DiscoverItem(I_CHAINARMOR, 1, 1);
    faction->DiscoverItem(I_PLATEARMOR, 1, 1);

    // Parse the ARMOR order with multiple armor pieces using different name formats
    std::stringstream ss;
    ss << "#atlantis " << faction->num << "\n";
    ss << "unit " << unit->num << "\n";
    ss << "ARMOR \"chain armor\" plate_armor\n";
    helper.parse_orders(faction->num, ss, nullptr);

    // Verify the armor is set correctly
    expect(unit->readyArmor[0] == I_CHAINARMOR);
    expect(unit->readyArmor[1] == I_PLATEARMOR);
  };

  "DESCRIBE order handles different target types"_test = [] {
    UnitTestHelper helper;
    helper.initialize_game();
    helper.setup_turn();

    // Create test faction with a unit
    Faction *faction = helper.create_faction("Test Faction");
    Unit *unit = helper.get_first_unit(faction);
    ARegion *region = unit->object->region;

    // Create a building in the same region
    helper.create_building(region, unit, O_TOWER);
    Object *building = unit->object;

    // Parse DESCRIBE orders for both unit and building
    std::stringstream ss;
    ss << "#atlantis " << faction->num << "\n";
    ss << "unit " << unit->num << "\n";
    ss << "DESCRIBE UNIT \"Unit Description\"\n";
    ss << "DESCRIBE BUILDING \"Building Description\"\n";
    helper.parse_orders(faction->num, ss, nullptr);

    // Verify descriptions
    expect(!unit->describe.empty());
    expect(!building->describe.empty());

    std::string unit_desc = unit->describe;
    std::string building_desc = building->describe;

    expect(unit_desc == "Unit Description");
    expect(building_desc == "Building Description");
  };

  // Regression: a bare "teach" (no student units) on a unit with no prior month
  // order used to dereference u->monthorders (nullptr) -> segfault during ParseOrders.
  "TEACH with no students does not crash"_test = [] {
    UnitTestHelper helper;
    helper.initialize_game();
    helper.setup_turn();

    Faction *faction = helper.create_faction("Test Faction");
    Unit *unit = helper.get_first_unit(faction);

    // The crash case requires no existing month order on the unit.
    expect(unit->monthorders == nullptr)
      << "precondition: fresh unit has no month order";

    std::stringstream ss;
    ss << "#atlantis " << faction->num << "\n";
    ss << "unit " << unit->num << "\n";
    ss << "teach\n";
    helper.parse_orders(faction->num, ss, nullptr);

    // Must not crash; a bare TEACH yields no month order.
    expect(unit->monthorders == nullptr)
      << "bare TEACH (no students) must not create a month order";
  };

  // Regression: a repeating FORM child keeps a pointer back to its parent. If that
  // child is later selected again by its numeric id, a second FORM is rejected as
  // nested, but the following END is still written to the parent's oldorders with
  // no matching opener. Reporting that parent must not fall off the block stack.
  "write_json_orders survives an orphan END from a stale FORM child"_test = [] {
    UnitTestHelper helper;
    helper.initialize_game();
    helper.setup_turn();

    Faction *faction = helper.create_faction("Test Faction");
    Unit *parent = helper.get_first_unit(faction);
    expect(parent != nullptr) << "precondition: faction has a starting unit";
    if (!parent) return;

    // First submission: a repeating form block that is closed correctly.
    // The parent records @FORM 1, TURN, ENDTURN and END in its oldorders.
    std::stringstream first;
    first << "#atlantis " << faction->num << "\n";
    first << "unit " << parent->num << "\n";
    first << "@FORM 1\n";
    first << "TURN\n";
    first << "ENDTURN\n";
    first << "END\n";
    helper.parse_orders(faction->num, first, nullptr);

    // The @FORM child is a freshly allocated unit; find it through the parent link.
    Unit *child = parent->object->GetUnitAlias(1, faction->num);
    expect(child != nullptr) << "precondition: @FORM allocated a child unit";
    if (!child) return;
    expect(!parent->oldorders.empty())
      << "precondition: parent recorded the @FORM block";

    // Second submission: select the still-attached child by its numeric id.
    // FORM 2 is rejected as nested, but END is still appended to the parent's
    // oldorders, leaving an END with no opener. A later ordinary order follows.
    std::stringstream second;
    second << "#atlantis " << faction->num << "\n";
    second << "unit " << child->num << "\n";
    second << "FORM 2\n";
    second << "END\n";
    second << "@MOVE N\n";
    helper.parse_orders(faction->num, second, nullptr);

    int end_orders = 0;
    for (const auto &order : parent->oldorders) {
      if (order == "END") ++end_orders;
    }
    expect(end_orders == 2)
      << "precondition: the stray END reaches the parent oldorders";

    // Reporting the parent must survive the malformed order stream.
    json orders = parent->write_json_orders();
    expect(orders.is_array()) << "write_json_orders must return an order array";

    // The original @FORM block must still be a valid nested TURN/ENDTURN block.
    bool has_form_block = false;
    for (const auto &entry : orders) {
      if (!entry.is_object() || !entry.contains("order")
          || !entry["order"].is_string()) {
        continue;
      }
      if (entry["order"].get<std::string>() != "@FORM 1") continue;
      if (!entry.contains("nested") || !entry["nested"].is_array()) continue;

      bool has_turn = false;
      bool has_endturn = false;
      for (const auto &inner : entry["nested"]) {
        if (!inner.is_object() || !inner.contains("order")
            || !inner["order"].is_string()) {
          continue;
        }
        const std::string inner_order = inner["order"].get<std::string>();
        if (inner_order == "TURN") has_turn = true;
        if (inner_order == "ENDTURN") has_endturn = true;
      }
      if (has_turn && has_endturn) has_form_block = true;
    }
    expect(has_form_block)
      << "the valid nested @FORM/TURN/ENDTURN block must survive";

    // The ordinary order issued after the stray END must still be reported at
    // the top level (its stored form may keep the leading '@').
    bool has_move_order = false;
    for (const auto &entry : orders) {
      if (!entry.is_object() || !entry.contains("order")
          || !entry["order"].is_string()) {
        continue;
      }
      if (entry["order"].get<std::string>().find("MOVE N") != std::string::npos) {
        has_move_order = true;
      }
    }
    expect(has_move_order)
      << "the ordinary order after the stray END must survive";
  };
};
