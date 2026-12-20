#include "../external/boost/ut.hpp"
#include "../external/nlohmann/json.hpp"

using json = nlohmann::json;

#include "../game.h"
#include "../gamedata.h"
#include "testhelper.hpp"

#include <algorithm>

// Because boost::ut has it's own concept of events, as does Game, we cannot just use do
// using namespace boost::ut; here. Instead, we alias it, and then use the alias inside the
// closure to make the user defined literals and all the other niceness available.
namespace ut = boost::ut;

using namespace std;

// This suite will test various aspects of the Faction class in isolation.
ut::suite<"JSON Report"> json_report_suite = []
{
  using namespace ut;

  "Unfinished ship remaining work is visible while its construction name stays private"_test = []
  {
    UnitTestHelper helper;
    helper.initialize_game();
    helper.setup_turn();
    Faction *faction = helper.create_faction("Shipwrights");
    Unit *builder = helper.get_first_unit(faction);
    builder->items.SetNum(I_GALLEON, 45);
    builder->unfinished_ship_names[I_GALLEON] = "Black Pearl";

    const auto report_ship = [builder](int observation) {
      json report;
      builder->build_json_report(report, observation, 1, 1, 1, AttitudeType::ALLY, true);
      for (const auto& item : report["items"]) {
        if (item.value("tag", "") == ItemDefs[I_GALLEON].abr) return item;
      }
      return json::object();
    };

    const auto owner_ship = report_ship(-1);
    expect(owner_ship.value("construction_name", "") == std::string("Black Pearl"));
    expect(owner_ship.value("needs", -1) == 45_i);
    expect(owner_ship.value("unfinished", false));
    expect(!owner_ship.contains("progress_percent"));

    const auto foreign_ship = report_ship(10);
    expect(foreign_ship.value("needs", -1) == 45_i);
    expect(!foreign_ship.contains("construction_name"));

    builder->unfinished_ship_names.clear();
    expect(!report_ship(-1).contains("construction_name"));

    Item ship;
    ship.type = I_GALLEON;
    ship.num = 45;
    expect(ship.report(true) == std::string("unfinished Galleon needs 45 [GALL]"));
  };

  "Faction json contains basic faction information"_test = []
  {
    UnitTestHelper helper;
    helper.initialize_game();
    helper.setup_turn();

    string name("Test Faction");
    Faction *faction = helper.create_faction(name);

    helper.setup_reports();

    // Generate just this single factions json object.
    Game &game = helper.game_object();
    json json_report;
    faction->build_json_report(json_report, &game, nullptr);

    // pick some of the data out of the report for checking
    string data_name = json_report["name"];
    auto data_num = json_report["number"];
    auto new_items = json_report["item_reports"].size();
    auto regions = json_report["regions"].size();
    auto skill_reports = json_report["skill_reports"].size();

    expect(data_name == name); // faction name should match our name.
    expect(data_num == 3_i); // faction num should be 3 since we have guards and wandering monsters.
    expect(new_items == 1_ul); // should just be the new leader
    expect(skill_reports == 3_ul); // should have exactly 3 skill reports

    // Verify that the game date is correct.
    string expected_month("January");
    string data_month = json_report["date"]["month"];
    expect(data_month == expected_month);

    // Verify the basic region info is correct.
    expect(regions == 1_ul); // and we should only have 1 region we know about (our start region)
  };

  "world id validator accepts slugs, rejects junk"_test = []
  {
    expect(Game::is_valid_world_id("arcanum") == true);
    expect(Game::is_valid_world_id("new-age_2") == true);
    expect(Game::is_valid_world_id("") == false);
    expect(Game::is_valid_world_id("My World") == false);  // space + uppercase
    expect(Game::is_valid_world_id("Arc!") == false);      // bang + uppercase
    expect(Game::is_valid_world_id(std::string(40, 'a')) == false); // too long
  };

  "engine.world_id present when set, absent when unset"_test = []
  {
    UnitTestHelper helper;
    helper.initialize_game();
    helper.setup_turn();
    Faction *faction = helper.create_faction("Test Faction");
    helper.setup_reports();
    Game &game = helper.game_object();

    // Unset (default "none") -> field omitted
    json r_unset;
    faction->build_json_report(r_unset, &game, nullptr);
    expect(r_unset["engine"].contains("world_id") == false);

    // Set -> field present with the id
    game.worldId = "arcanum";
    json r_set;
    faction->build_json_report(r_set, &game, nullptr);
    expect(r_set["engine"]["world_id"] == std::string("arcanum"));
  };

  "levels give geometry of reached levels to players, all levels to the GM"_test = []
  {
    // Test world (unittest/world.cpp): z=0 surface 2x4 (no name). It also builds an
    // underworld at index 1 but declares only one level (create_levels(1)), so
    // numLevels is 1 and the GM sees one level.
    UnitTestHelper helper;
    helper.initialize_game();
    helper.setup_turn();
    Faction *faction = helper.create_faction("Test Faction");
    helper.setup_reports();
    Game &game = helper.game_object();

    // Player: the surface, where the faction stands.
    json player;
    faction->build_json_report(player, &game, nullptr);
    expect(player["levels"].is_array()) << "levels is an array";
    expect(player["levels"].size() == 1_ul) << "a player sees only levels with reported regions";
    if (player["levels"].size() == 1) {
      const json &surface = player["levels"][0];
      expect(surface["z"] == 0_i);
      expect(surface["label"] == "surface") << "an unnamed level reads as surface, like coordinates.label";
      expect(surface["width"] == 2_i);
      expect(surface["height"] == 4_i);
      expect(surface["wraps_x"] == true);
    }
    expect(player["engine"]["json_report_version"] == "1.6.0");

    // A level is not revealed without a reported region on it.
    Faction *other = helper.create_faction("Other Faction");
    helper.setup_reports();
    other->present_regions.clear();
    json hidden;
    other->build_json_report(hidden, &game, nullptr);
    expect(hidden["levels"].is_array() && hidden["levels"].empty())
      << "no reported regions, no levels";

    // GM: every declared level.
    Faction *gm = helper.get_faction(1);
    int saved = Globals->GM_REPORT;
    Globals->GM_REPORT = 1;
    json gm_report;
    gm->build_json_report(gm_report, &game, nullptr);
    Globals->GM_REPORT = saved;
    expect(gm_report["levels"].size() == static_cast<size_t>(game.regions.numLevels))
      << "the GM report lists every level";
  };

  "date carries the turn number in player and GM reports"_test = []
  {
    UnitTestHelper helper;
    helper.initialize_game();
    helper.setup_turn();
    Faction *faction = helper.create_faction("Test Faction");
    helper.setup_reports();
    Game &game = helper.game_object();

    // setup_turn() advances the calendar the way PreProcessTurn does, so the
    // month/year the report is built from already name the turn it belongs to
    // and TurnNumber() is that same turn. First test turn: Year 1, January.
    expect(game.TurnNumber() == 1_i) << "first turn of the test calendar";

    json player;
    faction->build_json_report(player, &game, nullptr);
    expect(player["date"]["turn"] == game.TurnNumber())
      << "player date.turn matches the engine's turn number";
    expect(player["date"]["month"] == "January");
    expect(player["date"]["year"] == 1_i);

    int saved = Globals->GM_REPORT;
    Globals->GM_REPORT = 1;
    json gm_report;
    helper.get_faction(1)->build_json_report(gm_report, &game, nullptr);
    Globals->GM_REPORT = saved;
    expect(gm_report["date"]["turn"] == game.TurnNumber())
      << "GM date.turn matches the engine's turn number";
  };

  "region observation says how the faction saw it: present, farsight or transit"_test = []
  {
    UnitTestHelper helper;
    helper.initialize_game();
    helper.setup_turn();
    helper.setup_reports();
    ARegionList& regions = helper.get_regions();
    ARegion *region = helper.get_region(0, 2, 0);

    // A unit in the region: present.
    Faction *stands = helper.create_faction("Standing Faction");
    helper.create_unit(stands, region);
    json present;
    region->build_json_report(present, stands, helper.get_month(), regions);
    expect(present["present"] == true);
    expect(present["observation"] == "present");

    // No unit, a farsight: farsight. A farsight wins over a pass in the same turn.
    Faction *watcher = helper.create_faction("Watching Faction");
    Farsight sight;
    sight.faction = watcher;
    Farsight pass;
    pass.faction = watcher;
    region->farsees.push_back(&sight);
    region->passers.push_back(&pass);
    json seen;
    region->build_json_report(seen, watcher, helper.get_month(), regions);
    expect(seen["present"] == false);
    expect(seen["observation"] == "farsight");

    // No unit, only a pass: transit.
    region->farsees.remove(&sight);
    json passed;
    region->build_json_report(passed, watcher, helper.get_month(), regions);
    expect(passed["present"] == false);
    expect(passed["observation"] == "transit");
    region->passers.remove(&pass);

    // The GM sees every region in full: present is false, observation is present.
    Faction *gm = helper.get_faction(1);
    json gm_region;
    region->build_json_report(gm_region, gm, helper.get_month(), regions);
    expect(gm_region["present"] == false);
    expect(gm_region["observation"] == "present");
  };

  "Errors are reported"_test = []
  {
    UnitTestHelper helper;
    helper.initialize_game();
    helper.setup_turn();

    Faction *faction = helper.create_faction("Test Faction");
    faction->error("This is an error");

    json json_report;
    faction->build_json_report(json_report, &helper.game_object(), nullptr);

    auto count = json_report["errors"].size();
    expect(count == 1_ul);
    string error = json_report["errors"][0]["message"];
    string expected = "This is an error";
    expect(error == expected);
  };

  "More than 1000 errors will log a too many errors and ignore the rest"_test = []
  {
    UnitTestHelper helper;
    helper.initialize_game();
    helper.setup_turn();

    Faction *faction = helper.create_faction("Test Faction");
    for (auto i = 0; i < 1003; i++) faction->error("This is error #" + to_string(i+1));

    json json_report;
    faction->build_json_report(json_report, &helper.game_object(), nullptr);

    auto count = json_report["errors"].size();
    expect(count == 1001_ul);
    string error = json_report["errors"][1000]["message"];
    string expected = "Too many errors!";
    expect(error == expected);

    error = json_report["errors"][999]["message"];
    expected = "This is error #1000";
    expect(error == expected);
  };

  "Events are reported"_test = []
  {
    UnitTestHelper helper;
    helper.initialize_game();
    helper.setup_turn();

    Faction *faction = helper.create_faction("Test Faction");
    faction->event("This is event 1", "type1");
    faction->event("This is event 2", "type2");

    json json_report;
    faction->build_json_report(json_report, &helper.game_object(), nullptr);

    auto count = json_report["events"].size();
    expect(count == 2_ul);

    // make sure they are in the right order
    string event = json_report["events"][0]["message"];
    string type = json_report["events"][0]["category"];
    string expected = "This is event 1";
    string expected_type = "type1";
    expect(event == expected);
    expect(type == expected_type);

    event = json_report["events"][1]["message"];
    type = json_report["events"][1]["category"];
    expected = "This is event 2";
    expected_type = "type2";
    expect(event == expected);
    expect(type == expected_type);
  };


  "Region json contains basic region information"_test = []
  {
    UnitTestHelper helper;
    helper.initialize_game();
    helper.setup_turn();

    helper.setup_reports();

    // Generate just this single regions json object.
    Faction *faction = helper.create_faction("Test Faction");
    ARegion *region = helper.get_region(0, 0, 0);
    ARegionList& regions = helper.get_regions();

    json json_report;
    region->build_json_report(json_report, faction, helper.get_month(), regions);

    string expected_provice("Testing Wilds"); // name given in the unit test setup
    string province = json_report["province"];
    expect(province == expected_provice);

    string expected_terrain("plain"); // should be the terrain set up in the unit test
    string terrain = json_report["terrain"];
    expect(terrain == expected_terrain);

    auto x = json_report["coordinates"]["x"];
    auto y = json_report["coordinates"]["y"];
    auto z = json_report["coordinates"]["z"];
    expect(x == 0_i);
    expect(y == 0_i);
    expect(z == 0_i);

    string expected_label("surface");
    string label = json_report["coordinates"]["label"];
    expect(label == expected_label);

    string settlement_name = json_report["settlement"]["name"];
    string expected_settlement_name("Basictown"); // name given in the unit test setup
    expect(settlement_name == expected_settlement_name);

    string settlement_size = json_report["settlement"]["size"];
    string expected_settlement_size("city");
    expect(settlement_size == expected_settlement_size);

    auto wages = json_report["wages"];
    auto expected_wages = json{ {"amount", 15.4}, {"max", 1531} };
    expect(wages == expected_wages);
    auto entertainment = json_report["entertainment"];
    expect(entertainment == 76_i);

    // verify the products and the markets
    //
    // I_HORSE is guaranteed (100% chance in the plain terrain table) and always
    // first, so it's safe to check exactly. The winged horse slot (25% chance)
    // never shows here regardless of its roll: it's IT_ADVANCED and this
    // faction hasn't learned it (see the report's CanMakeAdv gate). Herbs is a
    // 30% roll that DOES show if it hits, so the visible list is legitimately
    // 1 or 2 items depending on the RNG stream — same reasoning as the
    // grain_price range check below, applied to product count instead of price.
    auto products = json_report["products"].size();
    expect(products >= 1_ul && products <= 2_ul);
    auto expected_product = json{ {"tag", "HORS"}, {"name", "horse"}, {"plural", "horses"}, {"amount", 15 } };
    auto first_product = json_report["products"][0];
    expect(first_product == expected_product);

    auto for_sale = json_report["markets"]["for_sale"].size();
    expect(for_sale == 2_ul);

    auto expected_sale = json{
      {"tag", "NOMA"}, {"name", "nomad"}, {"plural", "nomads"}, {"amount", 5444 }, { "price", 68 }
    };
    auto first_sale = json_report["markets"]["for_sale"][0];
    expect(first_sale == expected_sale);

    auto wanted = json_report["markets"]["wanted"].size();
    expect(wanted == 7_ul);
    auto first_wanted = json_report["markets"]["wanted"][0];
    // Wanted price is baseprice * (100 + random(50)) / 100 (economy.cpp). The base
    // price is balance data that may legitimately differ between world branches,
    // so check the range instead of hardcoding the rolled value.
    int grain_base = ItemDefs[I_GRAIN].baseprice;
    int grain_price = first_wanted["price"];
    expect(grain_price >= grain_base);
    expect(grain_price <= grain_base * 149 / 100);
    auto expected_wanted = json{
      {"tag", "GRAI"}, {"name", "grain"}, {"plural", "grain"}, {"amount", 84 }, { "price", grain_price }
    };
    expect(first_wanted == expected_wanted);

    auto exits = json_report["exits"].size();
    expect(exits == 3_ul);  // for our 4 hex world, from this hex, it'll be se, s, and sw.
    auto expected_exit_s = json{
      {"direction", "South" },
      { "region",
        {
          { "coordinates", { {"x", 0}, {"y", 2}, {"z", 0}, {"label", "surface"} } },
          { "province", "Testing Wilds" },
          { "terrain", "forest" }
        }
      }
    };
    auto exit_s = json_report["exits"][1];
    expect(exit_s == expected_exit_s);
    // The other 2 exits point to the same region due to wrapping.
    auto exit_se_region = json_report["exits"][0]["region"];
    auto exit_sw_region = json_report["exits"][2]["region"];
    expect(exit_se_region == exit_sw_region);
  };

  "Region contains object data which includes correct details"_test = []
  {
    UnitTestHelper helper;
    helper.initialize_game();
    helper.setup_turn();

    helper.setup_reports();

    // Generate just this single regions json object.
    Faction *faction = helper.create_faction("Test Faction");
    Faction *faction2 = helper.create_faction("Test Faction 2");
    ARegion *region = helper.get_region(0, 0, 0);
    ARegionList& regions = helper.get_regions();
    Unit *leader = helper.get_first_unit(faction);
    // Create a fleet in the region for the faction.  **THIS MOVES THE UNIT INTO THE FLEET**
    helper.create_fleet(region, leader, I_GALLEON, 3); // 3 galleons
    helper.create_fleet(region, leader, I_LONGSHIP, 2); // 2 longships

    // Get a report for each region so we can verify that fleet data is correct for owners and non-owners.
    json json_report_1;
    json json_report_2;
    region->build_json_report(json_report_1, faction, helper.get_month(), regions);
    region->build_json_report(json_report_2, faction2, helper.get_month(), regions);

    // Verify that owner sees additional data
    auto capacity = json_report_1["structures"][1]["capacity"];
    expect(capacity == 8400_ul);

    // Verify that non-owner does not see additional data
    auto capacity2 = json_report_2["structures"][1]["capacity"];
    expect(capacity2 == nullptr);

    // Verify they both see the same ships
    auto ships = json_report_1["structures"][1]["ships"];
    auto ships2 = json_report_2["structures"][1]["ships"];
    expect(ships == ships2);
  };

  "Unit json contains the right data"_test = []
  {
    UnitTestHelper helper;
    helper.initialize_game();
    helper.setup_turn();

    helper.setup_reports();

    // Generate just this single regions json object.
    Faction *faction = helper.create_faction("Test Faction");
    Unit *leader = helper.get_first_unit(faction);
    leader->set_name("My Leader");
    stringstream ss;
    ss << "#atlantis " << faction->num << "\n";
    ss << "unit " << leader->num << "\n";
    ss << "@work\n";
    ss << "turn\n";
    ss << "  form 1\n";
    ss << "    buy 1 lead\n";
    ss << "  end\n";
    ss << "endturn\n";
    helper.parse_orders(faction->num, ss);

    // Get a report for each region so we can verify that fleet data is correct for owners and non-owners.
    json json_unit_report;
    leader->build_json_report(json_unit_report, -1, 1, 1, 1, AttitudeType::ALLY, 1);

    string name = json_unit_report["name"];
    string expected_name = "My Leader";
    expect(name == expected_name);

    auto id = json_unit_report["number"];
    expect(id == leader->num);

    string faction_name = json_unit_report["faction"]["name"];
    string expected_faction_name = "Test Faction";
    expect(faction_name == expected_faction_name);

    auto faction_id = json_unit_report["faction"]["number"];
    expect(faction_id == 3_i);

    auto guard = json_unit_report["flags"]["guard"];
    expect(guard == _b(false));

    auto items_count = json_unit_report["items"].size();
    expect(items_count == 1_ul);

    auto item = json_unit_report["items"][0];
    auto expected_item = json{ {"tag", "LEAD"}, {"name", "leader"}, {"plural", "leaders"}, {"amount", 1 } };
    expect(item == expected_item);

    auto orders_count = json_unit_report["orders"].size();
    // top level orders are the work order, the turn, and the endturn
    expect(orders_count == 3_ul);

    // verify the work order
    auto work_order = json_unit_report["orders"][0];
    auto expected_work_order = json{ {"order", "@work"} };
    expect(work_order == expected_work_order);

    // verify the turn order
    string turn_order = json_unit_report["orders"][1]["order"];
    string expected_turn_order = "TURN";
    expect(turn_order == expected_turn_order);
    auto turn_orders_count = json_unit_report["orders"][1]["nested"].size();
    expect(turn_orders_count == 2_ul);

    auto turn_orders = json_unit_report["orders"][1]["nested"];
    auto form_order = turn_orders[0]["order"];
    auto expected_form_order = "form 1";
    expect(form_order == expected_form_order);
    auto form_orders_count = turn_orders[0]["nested"].size();
    expect(form_orders_count == 1_ul);

    auto form_orders = turn_orders[0]["nested"];
    auto buy_order = json{ {"order", "buy 1 lead"} };
    expect(form_orders[0] == buy_order);

    // verify the endform
    auto endform_order = json{ {"order", "end"} };
    expect(turn_orders[1] == endform_order);

    // verify the endturn
    auto endturn_order = json{ {"order", "ENDTURN"} };
    expect(json_unit_report["orders"][2] == endturn_order);
  };

  // Regression: the order writer used to pop an empty stack when a TURN block
  // closed more blocks than it opened, then dereference a null JSON value
  // (nlohmann invalid_iterator.214) while building the faction report.
  "Unit json orders tolerate an unmatched closing block"_test = []
  {
    UnitTestHelper helper;
    helper.initialize_game();
    helper.setup_turn();
    helper.setup_reports();

    Faction *faction = helper.create_faction("Test Faction");
    Unit *leader = helper.get_first_unit(faction);
    Unit *second = helper.create_unit(faction, leader->object->region);

    stringstream ss;
    ss << "#atlantis " << faction->num << "\n";

    // Valid nesting: the FORM block inside the TURN block stays nested.
    ss << "unit " << leader->num << "\n";
    ss << "@work\n";
    ss << "turn\n";
    ss << "  form 1\n";
    ss << "    buy 1 lead\n";
    ss << "  end\n";
    ss << "endturn\n";

    helper.parse_orders(faction->num, ss);

    json valid_report;
    leader->build_json_report(valid_report, -1, 1, 1, 1, AttitudeType::ALLY, 1);

    auto valid_orders = valid_report["orders"];
    expect(valid_orders.size() == 3_ul) << "work, wrapped turn block, endturn";
    expect(valid_orders[0] == json{{"order", "@work"}});
    expect(valid_orders[1]["order"] == "TURN");
    auto turn_nested = valid_orders[1]["nested"];
    expect(turn_nested.size() == 2_ul);
    expect(turn_nested[0]["order"] == "form 1");
    expect(turn_nested[0]["nested"].size() == 1_ul);
    expect(turn_nested[0]["nested"][0] == json{{"order", "buy 1 lead"}});
    expect(turn_nested[1] == json{{"order", "end"}});
    expect(valid_orders[2] == json{{"order", "ENDTURN"}});

    // An unmatched closer must be reported without throwing: it stays an
    // ordinary order at the current level.
    second->oldorders = {"END", "ENDTURN", "@work"};

    json trigger_report;
    second->build_json_report(trigger_report, -1, 1, 1, 1, AttitudeType::ALLY, 1);

    auto trigger_orders = trigger_report["orders"];
    expect(trigger_orders.is_array());
    expect(trigger_orders.size() == 3_ul);
    expect(trigger_orders[0] == json{{"order", "END"}});
    expect(trigger_orders[1] == json{{"order", "ENDTURN"}});
    expect(trigger_orders[2] == json{{"order", "@work"}});
  };

  "Monster spoil tiers name the loot tiers of a spoiltype mask"_test = []
  {
    UnitTestHelper helper;
    helper.initialize_game();

    using tiers = vector<string>;
    expect(spoil_tiers(-1) == tiers{}) << "no spoils names no tier";
    expect(spoil_tiers(IT_ADVANCED) == tiers{"advanced"});
    expect(spoil_tiers(IT_MAGIC) == tiers{"magic"});
    expect(spoil_tiers(IT_NORMAL | IT_ADVANCED | IT_TRADE) == tiers{"normal", "advanced", "trade"})
      << "a mask with several tiers names every one of them";

    int saved = Globals->SPOILS_NO_TRADE;
    Globals->SPOILS_NO_TRADE = 1;
    expect(spoil_tiers(IT_NORMAL) == tiers{"normal"}) << "no trade substitution when SPOILS_NO_TRADE is set";
    Globals->SPOILS_NO_TRADE = 0;
    expect(spoil_tiers(IT_NORMAL) == tiers{"normal", "trade"}) << "IT_NORMAL may be paid in trade goods";
    Globals->SPOILS_NO_TRADE = saved;
  };

  "Monster stats in the JSON report carry spoil tiers, not item tags"_test = []
  {
    UnitTestHelper helper;
    helper.initialize_game();
    helper.setup_turn();
    Game &game = helper.game_object();

    const vector<string> allowed = {"normal", "advanced", "magic", "trade"};
    auto find_dragon = [](const json &report) -> const json * {
      for (auto &entry : report["item_reports"])
        if (entry.value("description", "").rfind("dragon [DRAG]", 0) == 0) return &entry;
      return nullptr;
    };

    // GM report (faction 1): every monster, written by build_gm_json_report
    Faction *gm = helper.get_faction(1);
    int saved = Globals->GM_REPORT;
    Globals->GM_REPORT = 1;
    json gm_report;
    gm->build_json_report(gm_report, &game, nullptr);
    Globals->GM_REPORT = saved;

    size_t checked = 0;
    for (auto &entry : gm_report["item_reports"]) {
      if (!entry.contains("_stats") || !entry["_stats"].contains("spoiltype")) continue;
      const json &spoils = entry["_stats"]["spoiltype"];
      expect(spoils.is_array()) << "spoiltype must be an array of tier names";
      if (!spoils.is_array()) continue;
      for (auto &tier : spoils)
        expect(tier.is_string() && find(allowed.begin(), allowed.end(), tier.get<string>()) != allowed.end())
          << "every spoil tier is one of normal/advanced/magic/trade";
      checked++;
    }
    expect(checked > 0_ul) << "the GM report must contain monster stats to check";
    const json *gm_dragon = find_dragon(gm_report);
    expect(gm_dragon != nullptr) << "the GM report must contain the dragon";
    if (gm_dragon) expect((*gm_dragon)["_stats"]["spoiltype"] == json::array({"magic"}))
      << "GM report: the dragon's IT_MAGIC spoils read as [magic]";

    // Player report: a faction that has seen a dragon, written by build_json_report
    Faction *faction = helper.create_faction("Test Faction");
    faction->DiscoverItem(I_DRAGON, 1, 1);
    json player_report;
    faction->build_json_report(player_report, &game, nullptr);
    const json *player_dragon = find_dragon(player_report);
    expect(player_dragon != nullptr) << "a faction that discovered the dragon reports it";
    if (player_dragon) expect((*player_dragon)["_stats"]["spoiltype"] == json::array({"magic"}))
      << "player report: the dragon's IT_MAGIC spoils read as [magic]";
  };
};
