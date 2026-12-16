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

  "DELIVER arguments accept one trade item and a comment"_test = [] {
    parser::string_parser args("13 wine ; deliver this turn");
    const auto request = ParseDeliverArgs(args);

    expect(request.has_value());
    if (!request) return;
    expect(request->amount == 13_i);
    expect(request->item == I_WINE);
  };

  "DELIVER arguments reject invalid amounts, items and extra arguments"_test = [] {
    for (const char* text : {
        "", "13", "WINE", "0 WINE", "-1 WINE", "ALL WINE", "13x WINE",
        "2147483648 WINE", "13 NOT_AN_ITEM", "13 HERB", "13 WINE 8 SILK"
    }) {
      parser::string_parser args(text);
      expect(!ParseDeliverArgs(args).has_value()) << text;
    }
  };

  "DELIVER arguments reject trade items that cannot be traded or transported"_test = [] {
    struct RestoreWineFlags {
      int flags = ItemDefs[I_WINE].flags;
      ~RestoreWineFlags() { ItemDefs[I_WINE].flags = flags; }
    } restore;

    for (const int flag : {
        ItemType::DISABLED, ItemType::NOMARKET, ItemType::CANTGIVE, ItemType::NOTRANSPORT
    }) {
      ItemDefs[I_WINE].flags = flag;
      parser::string_parser args("13 WINE");
      expect(!ParseDeliverArgs(args).has_value()) << flag;
    }
  };

  "DELIVER accepts exactly the eight supported tools, not the entire tool category"_test = [] {
    struct RestoreItemFlags {
      int item;
      int flags;
      ~RestoreItemFlags() { ItemDefs[item].flags = flags; }
    };
    for (const int item : {I_PICK, I_HAMMER, I_AXE, I_SPEAR, I_SPINNING, I_NET, I_LASSO, I_BAG,
                           I_DAGGER, I_HARP}) {
      auto& flags = ItemDefs[item].flags;
      RestoreItemFlags restore{item, flags};
      flags = 0; // Test the explicit list even for tools disabled in this ruleset.
      const std::string input = std::string("20 ") + ItemDefs[item].abr;
      parser::string_parser args(input);
      const auto request = ParseDeliverArgs(args);
      if (item == I_DAGGER || item == I_HARP) {
        expect(!request.has_value()) << input;
        continue;
      }
      expect(request.has_value()) << input;
      if (!request) continue;
      expect(request->item == item);
      expect(request->amount == 20_i);
      for (const int flag : {
          ItemType::DISABLED, ItemType::NOMARKET, ItemType::CANTGIVE, ItemType::NOTRANSPORT
      }) {
        flags = flag;
        parser::string_parser blocked(input);
        expect(!ParseDeliverArgs(blocked).has_value()) << input << flag;
      }
    }
    parser::string_parser mixed("10 NET 10 LASS");
    expect(!ParseDeliverArgs(mixed).has_value());
  };

  "DELIVER debit is the exact batch or nothing"_test = [] {
    expect(GetDeliveryDebit(13, 12, 20) == 0_i);
    expect(GetDeliveryDebit(13, 13, 13) == 13_i);
    expect(GetDeliveryDebit(13, 20, 13) == 13_i);
    expect(GetDeliveryDebit(13, 20, 20) == 13_i);
    expect(GetDeliveryDebit(13, 20, 12) == 0_i);
    expect(GetDeliveryDebit(0, 20, 20) == 0_i);
    expect(GetDeliveryDebit(-1, 20, 20) == 0_i);
  };

  "DELIVER queues separate one-shot orders and UNIT clears them"_test = [] {
    UnitTestHelper helper;
    helper.initialize_game();
    helper.setup_turn();
    Faction *faction = helper.create_faction("Supplier");
    Unit *unit = helper.get_first_unit(faction);

    const auto header = "#atlantis " + std::to_string(faction->num)
      + "\nunit " + std::to_string(unit->num) + "\n";
    std::stringstream input(header +
      " @DeLiVeR 13 WINE\nDELIVER 13 WINE 8 SILK\nDELIVER 20 WINE\nDELIVER 8 SILK\n@WORK\n#end\n");
    helper.parse_orders(faction->num, input);

    expect(faction->errors.size() == 2_ul);
    expect(unit->delivery_orders.size() == 2_ul);
    if (unit->delivery_orders.size() == 2) {
      expect(unit->delivery_orders[0].amount == 20_i);
      expect(unit->delivery_orders[0].item == I_WINE);
      expect(unit->delivery_orders[1].amount == 8_i);
      expect(unit->delivery_orders[1].item == I_SILK);
    }
    expect(unit->oldorders.size() == 1_ul);
    expect(unit->write_json_orders().dump().find("DELIVER") == std::string::npos);

    std::stringstream replacement(header + "WORK\n#end\n");
    helper.parse_orders(faction->num, replacement);
    expect(unit->delivery_orders.empty());
  };

  "DELIVER remains one-shot in a repeating FORM and in its ordinary TURN"_test = [] {
    UnitTestHelper helper;
    helper.initialize_game();
    helper.setup_turn();
    Faction *faction = helper.create_faction("Supplier");
    Unit *parent = helper.get_first_unit(faction);
    std::stringstream input;
    input << "#atlantis " << faction->num << "\nunit " << parent->num << "\n"
        "@FORM 1\n@DELIVER 13 WINE\nDELIVER 8 SILK\n"
        "TURN\n@DELIVER 17 SPIC\nDELIVER 13 WINE\nWORK\nENDTURN\nEND\n#end\n";
    helper.parse_orders(faction->num, input);

    Unit *child = parent->object->GetUnitAlias(1, faction->num);
    expect(child != nullptr);
    if (!child) return;
    expect(faction->errors.size() == 2_ul);
    expect(parent->delivery_orders.empty());
    expect(child->delivery_orders.size() == 1_ul);
    if (child->delivery_orders.size() == 1)
      expect(child->delivery_orders.front().item == I_SILK);

    const auto parent_template = parent->write_json_orders().dump();
    expect(parent_template.find("@FORM 1") != std::string::npos);
    expect(parent_template.find("WORK") != std::string::npos);
    expect(parent_template.find("DELIVER") == std::string::npos);

    const auto child_template = child->write_json_orders().dump();
    const auto delayed = child_template.find("DELIVER 13 WINE");
    expect(delayed != std::string::npos);
    if (delayed != std::string::npos)
      expect(child_template.find("DELIVER 13 WINE", delayed + 1) == std::string::npos);
    expect(child_template.find("@DELIVER") == std::string::npos);
    expect(child_template.find("DELIVER 8 SILK") == std::string::npos);

    const auto restored = child->write_json_orders();
    expect(!restored.empty());
    if (restored.empty()) return;
    expect(restored.front().at("order").get<std::string>() == "DELIVER 13 WINE");
    Unit *next = helper.create_unit(faction, parent->object->region);
    std::stringstream replay;
    replay << "#atlantis " << faction->num << "\nunit " << next->num << "\n"
           << restored.front().at("order").get<std::string>() << "\n#end\n";
    helper.parse_orders(faction->num, replay);
    expect(next->delivery_orders.size() == 1_ul);
    expect(next->write_json_orders().dump().find("DELIVER") == std::string::npos);
  };

  "Checker and execution reject DELIVER inherited from nested repeating TURNs"_test = [] {
    UnitTestHelper helper;
    helper.initialize_game();
    helper.setup_turn();
    Faction *faction = helper.create_faction("Supplier");
    Unit *unit = helper.get_first_unit(faction);
    std::stringstream orders;
    orders << "#atlantis " << faction->num << " none\nunit " << unit->num << "\n"
        "@DELIVER 20 WINE\n"
        "@TURN\nDELIVER 16 WINE\nFORM 2\nTURN\nDELIVER 14 WINE\nWORK\nENDTURN\nEND\nENDTURN\n"
        "TURN\nFORM 3\n@TURN\nDELIVER 21 WINE\nWORK\nENDTURN\n"
        "DELIVER 8 SILK\nEND\nDELIVER 13 WINE\nENDTURN\n"
        "DELIVER 12 WINE\n#end\n";

    std::stringstream check_file;
    orders_check checker(check_file);
    std::stringstream checked(orders.str());
    helper.parse_orders(0, checked, &checker);
    expect(checker.numerrors == 4_i);
    expect(check_file.str().find("DELIVER: This order cannot use @") != std::string::npos);
    expect(checker.dummyUnit.oldorders.empty());
    expect(checker.dummyUnit.delivery_orders.empty());

    helper.parse_orders(faction->num, orders);
    expect(faction->errors.size() == 4_ul);
    expect(unit->delivery_orders.size() == 1_ul);
    if (unit->delivery_orders.size() == 1)
      expect(unit->delivery_orders.front().amount == 12_i);
    const auto future = unit->write_json_orders().dump();
    expect(future.find("@TURN") != std::string::npos);
    expect(future.find("WORK") != std::string::npos);
    expect(future.find("DELIVER 8 SILK") != std::string::npos);
    expect(future.find("DELIVER 13 WINE") != std::string::npos);
    for (const char* rejected : {"DELIVER 20", "DELIVER 16", "DELIVER 14", "DELIVER 21", "DELIVER 12"})
      expect(future.find(rejected) == std::string::npos) << rejected;
  };

  "GM Order DELIVER is validated before any template recording"_test = [] {
    UnitTestHelper helper;
    helper.initialize_game();
    helper.setup_turn();
    Faction *faction = helper.create_faction("Supplier");
    Unit *unit = helper.get_first_unit(faction);
    const auto submit = [&](const std::string& command) {
      parser::string_parser line("Order: " + std::to_string(unit->num) + " " + command);
      auto keyword = line.get_token();
      return helper.game_object().ReadPlayersLine(keyword, line, faction, false);
    };

    expect(submit("@DELIVER 13 WINE"));
    expect(unit->oldorders.empty());
    expect(unit->delivery_orders.empty());
    expect(faction->errors.size() == 1_ul);
    expect(submit("DELIVER 13 WINE"));
    expect(unit->delivery_orders.size() == 1_ul);
    expect(unit->oldorders.empty());
  };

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
