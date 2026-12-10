#include "external/boost/ut.hpp"
#include "external/nlohmann/json.hpp"
#include "battle.h"
#include "game.h"
#include "gamedata.h"
#include "dungeon.h"
#include "aregion.h"
#include "object.h"
#include "quests.h"
#include "testhelper.hpp"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <initializer_list>
#include <list>
#include <set>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

namespace ut = boost::ut;
using namespace std;

// ---------------------------------------------------------------------------
// Gazette JSON — dungeon events, dungeon register, and per-type settlement
// breakdown. Times JSON gains three additive keys:
//   - events[].highlight       (dungeon events: the name and surface region)
//   - "dungeons"               (every non-pirate dungeon still alive)
//   - settlement_stats["uncontrolled_by_type"] / ["contested_by_type"]
// See docs/plans/2026-09-18-gazette-dungeon-registry.md.
// ---------------------------------------------------------------------------

namespace {
    struct WorldEventsEnabled {
        int previous = Globals->WORLD_EVENTS;
        WorldEventsEnabled() { Globals->WORLD_EVENTS = 1; }
        ~WorldEventsEnabled() { Globals->WORLD_EVENTS = previous; }
    };

    const char *dungeon_subtype(DungeonEventType t) {
        switch (t) {
            case DungeonEventType::SPAWN:       return "spawn";
            case DungeonEventType::BOSS_KILLED: return "boss_killed";
            case DungeonEventType::COLLAPSING:  return "collapsing";
            case DungeonEventType::DECAYING:    return "decaying";
        }
        return "";
    }

    DungeonInstance make_registry_dungeon(DungeonType type, DungeonSlotState state,
                                          int surface_num) {
        DungeonInstance d;
        d.id = 999;
        d.type = type;
        d.state = state;
        d.surface_region_num = surface_num;
        return d;
    }
}

ut::suite<"GazetteDungeonJson"> gazette_dungeon_json_suite = [] {
    using namespace ut;

    // -----------------------------------------------------------------------
    // Every dungeon phase produces an event whose subtype is the phase name,
    // whose highlight is exactly {name, region}, and whose text contains both
    // phrases (so the portal can find them and set them in bold).
    // -----------------------------------------------------------------------
    "dungeon events carry subtype and highlight for every phase"_test = [] {
        const char *name = "Bellgrave Ruins";
        const char *region = "Greywood";
        DungeonEventType phases[] = {
            DungeonEventType::SPAWN, DungeonEventType::BOSS_KILLED,
            DungeonEventType::COLLAPSING, DungeonEventType::DECAYING
        };
        for (auto phase : phases) {
            for (int i = 0; i < 40; i++) {
                DungeonFact f;
                f.event_type = phase;
                f.dungeon_name = name;
                f.region_name = region;
                list<Event> events;
                f.GetEvents(events);

                expect(events.size() == 1_ul);
                const Event &e = events.front();
                expect(e.subtype == dungeon_subtype(phase));
                expect(e.highlight.size() == 2_ul);
                expect(e.highlight[0] == name);
                expect(e.highlight[1] == region);
                expect(e.text.find("the Bellgrave Ruins") != string::npos);
                expect(e.text.find(region) != string::npos);
            }
        }
    };

    // -----------------------------------------------------------------------
    // WriteJSON emits "highlight" for dungeon events and leaves it off other
    // event categories.
    // -----------------------------------------------------------------------
    "WriteJSON emits highlight for dungeon events and omits it elsewhere"_test = [] {
        Events events;
        auto *df = new DungeonFact();
        df->event_type = DungeonEventType::SPAWN;
        df->dungeon_name = "Demon Pit";
        df->region_name = "Ashenvale";
        events.AddFact(df);
        auto *pf = new PirateSightingFact();
        pf->ship_name = "Black Galleon";
        pf->captain_name = "Captain Cormorant";
        pf->terrain_name = "ocean";
        pf->region_name = "The Deep";
        events.AddFact(pf);

        string out = events.WriteJSON("World", "January", 1, {}, {}, {});
        json j = json::parse(out);

        const json *dungeon_ev = nullptr;
        const json *pirate_ev = nullptr;
        for (const auto &e : j["events"]) {
            string cat = e.value("category", string());
            if (cat == "dungeon") dungeon_ev = &e;
            if (cat == "pirate_sighting") pirate_ev = &e;
        }

        expect(dungeon_ev != nullptr);
        expect(pirate_ev != nullptr);
        if (dungeon_ev) {
            expect(dungeon_ev->contains("highlight"));
            expect((*dungeon_ev)["highlight"].size() == 2_ul);
            expect((*dungeon_ev)["highlight"][0] == "Demon Pit");
            expect((*dungeon_ev)["highlight"][1] == "Ashenvale");
        }
        if (pirate_ev) {
            expect(!pirate_ev->contains("highlight"));
        }
    };

    // -----------------------------------------------------------------------
    // The "dungeons" block lists ACTIVE ("open") before DYING ("closing"),
    // and skips COLLAPSING slots and pirate hideouts.
    // -----------------------------------------------------------------------
    "dungeons block lists open before closing and skips collapsed and hideouts"_test = [] {
        UnitTestHelper helper;
        helper.initialize_game();
        helper.setup_turn();

        ARegion *r0 = helper.get_region(0, 0, 0);
        ARegion *r1 = helper.get_region(0, 2, 0);
        ARegion *r2 = helper.get_region(1, 1, 0);
        ARegion *r3 = helper.get_region(1, 3, 0);

        auto lair = make_registry_dungeon(DungeonType::DUNGEON_DRAGON_LAIR, DungeonSlotState::ACTIVE, r0->num);
        lair.name = "Frostfang Lair";
        helper.inject_dungeon(lair);
        helper.inject_dungeon(make_registry_dungeon(DungeonType::DUNGEON_SKELETON_RUINS,
                                                    DungeonSlotState::DYING, r1->num));
        helper.inject_dungeon(make_registry_dungeon(DungeonType::DUNGEON_KOBOLD_WARRENS,
                                                    DungeonSlotState::COLLAPSING, r2->num));
        helper.inject_dungeon(make_registry_dungeon(DungeonType::DUNGEON_PIRATE_HIDEOUT,
                                                    DungeonSlotState::ACTIVE, r3->num));

        json dungeons = helper.build_dungeons_json();

        expect(dungeons.is_array());
        expect(dungeons.size() == 2_ul) << "collapsed and pirate-hideout slots are skipped";

        expect(dungeons[0].value("id", 0) == 999);
        expect(dungeons[0].value("name", string()) == "The Frostfang Lair");
        expect(dungeons[0].value("type", string()) == "Dragon Lair");
        expect(dungeons[0].value("region", string()) == r0->name);
        expect(dungeons[0].value("state", string()) == "open");
        expect(dungeons[1].value("type", string()) == "Skeleton Ruins");
        expect(dungeons[1].value("name", string()) == "Skeleton Ruins");
        expect(dungeons[1].value("region", string()) == r1->name);
        expect(dungeons[1].value("state", string()) == "closing");
    };

    // -----------------------------------------------------------------------
    // With no live dungeons the block is still written, as an empty array.
    // -----------------------------------------------------------------------
    "dungeons block is an empty array when nothing is alive"_test = [] {
        UnitTestHelper helper;
        helper.initialize_game();
        helper.setup_turn();

        json dungeons = helper.build_dungeons_json();

        expect(dungeons.is_array());
        expect(dungeons.empty());
    };

    "the gazette never announces the closure or collapse of a pirate hideout"_test = [] {
        for (auto phase : {DungeonEventType::BOSS_KILLED, DungeonEventType::DECAYING,
                           DungeonEventType::COLLAPSING}) {
            UnitTestHelper helper;
            helper.initialize_game();
            helper.setup_turn();
            auto *surface = helper.get_region(1, 1, 0);
            auto *room = helper.get_region(0, 2, 0);
            auto *other = helper.get_region(1, 3, 0);
            auto d = make_registry_dungeon(DungeonType::DUNGEON_PIRATE_HIDEOUT, DungeonSlotState::ACTIVE,
                                           surface->num);
            d.name = "Saltglass Cove";
            d.room_nums = { room->num };
            const auto &type = DungeonTypeDefs[static_cast<int>(d.type)];
            if (phase == DungeonEventType::DECAYING) {
                helper.create_monster(room, I_PIRATE_KING, 1);
                d.spawn_turn = helper.turn_number() - type.max_lifetime_turns;
            }
            if (phase == DungeonEventType::COLLAPSING) {
                d.state = DungeonSlotState::DYING;
                d.phase_turn = helper.turn_number() - type.dying_turns;
            }
            helper.inject_dungeon(d);

            auto ruins = make_registry_dungeon(DungeonType::DUNGEON_SKELETON_RUINS, DungeonSlotState::ACTIVE,
                                               other->num);
            ruins.id = 998;
            ruins.name = "Ashvault Ruins";
            helper.inject_dungeon(ruins);
            helper.run_process_dungeons();

            auto *events = helper.game_object().events;
            const auto out = events->WriteJSON("World", "January", 1, {});
            const auto issue = json::parse(out);
            expect(issue["events"].size() == 1_ul);
            expect(out.find("Ashvault Ruins") != string::npos);
            expect(out.find("Saltglass Cove") == string::npos);
            if (phase == DungeonEventType::COLLAPSING) expect(helper.dungeon_count() == 1_ul);
            else expect(helper.get_dungeon(0).state == DungeonSlotState::DYING);
        }
    };

    "pirate sightings and bounties call only a single galley a galley"_test = [] {
        UnitTestHelper helper;
        helper.initialize_game();
        helper.setup_turn();
        auto &game = helper.game_object();
        game.year = 778;
        game.month = 0;
        auto *ocean = helper.get_region(1, 1, 0);
        ocean->type = R_OCEAN;
        auto *player = helper.create_faction("Bounty Hunters");
        helper.create_unit(player, helper.get_region(0, 0, 0));

        struct Scenario {
            std::initializer_list<int> ships;
            const char *name;
            const char *label;
        };
        const Scenario scenarios[] = {
            {{I_GALLEY}, "Lone Galley", "pirate galley"},
            {{I_COG, I_COG}, "Twin Cogs", "pirate fleet"},
            {{I_GALLEY, I_COG}, "Mixed Fleet", "pirate fleet"},
            {{I_GALLEY, I_GALLEY}, "Twin Galleys", "pirate fleet"},
        };
        std::vector<std::pair<std::string, std::string>> expected;
        int quest_num = 1;
        for (const auto &scenario : scenarios) {
            auto *fleet = helper.create_empty_fleet_multi(ocean, scenario.ships, scenario.name);
            auto *captain = helper.create_npc_pirate_captain(ocean, fleet);
            auto quest = make_shared<Quest>();
            quest->num = quest_num++;
            quest->scope = Quest::SCOPE_GLOBAL;
            quest->subtype = Quest::GLOBAL_BOSS_HUNT;
            if (quest->num == 2) quest->type = Quest::HUNT_PIRATE;
            quest->target = captain->num;
            quest->created_turn = 1;
            quests.push_back(quest);
            expected.emplace_back(scenario.label, fleet->name);
        }

        helper.setup_reports();
        json report;
        player->build_json_report(report, &game, nullptr);

        const auto prefix = "times." + to_string(helper.turn_number()) + ".";
        const auto issue_files = [&] {
            std::set<filesystem::path> paths;
            for (const auto &entry : filesystem::directory_iterator(".")) {
                if (entry.path().filename().string().starts_with(prefix)) paths.insert(entry.path());
            }
            return paths;
        };
        const auto previous_files = issue_files();
        game.WriteWorldEvents();

        json issue;
        for (const auto &path : issue_files()) {
            if (previous_files.contains(path)) continue;
            if (path.extension() == ".json") {
                ifstream file(path);
                file >> issue;
            }
            filesystem::remove(path);
        }
        expect(issue.is_object());
        if (!issue.is_object()) return;

        const auto contains_text = [](const json &rows, const char *field, const std::string &text) {
            return std::any_of(rows.begin(), rows.end(), [&](const json &row) {
                return row.value(field, std::string{}).find(text) != std::string::npos;
            });
        };
        for (const auto &[label, fleet_name] : expected) {
            expect(contains_text(issue["events"], "text", "The " + label + " " + fleet_name));
            expect(contains_text(issue["quests"], "text", "commands the " + label + " '" + fleet_name + "'"));
            expect(contains_text(report["bounty_quests"]["global"], "description", "The " + label + " " + fleet_name));
        }
    };

    "a bounty for a pirate officer does not publish the hidden cove"_test = [] {
        UnitTestHelper helper;
        helper.initialize_game();
        helper.setup_turn();
        auto *room = helper.get_region(0, 2, 0);
        auto *surface = helper.get_region(1, 1, 0);
        room->level->levelType = ARegionArray::LEVEL_DUNGEON;
        room->type = R_DUNGEON;
        auto d = make_registry_dungeon(DungeonType::DUNGEON_PIRATE_HIDEOUT, DungeonSlotState::ACTIVE, surface->num);
        d.name = "Saltglass Cove";
        d.room_nums = { room->num };
        room->set_name(dungeon::display_name(d));
        helper.inject_dungeon(d);

        auto *captain = helper.create_monster(room, I_PIRATE_CAPTAIN, 1);
        auto quest = make_shared<Quest>();
        quest->num = 1;
        quest->scope = Quest::SCOPE_GLOBAL;
        quest->subtype = Quest::GLOBAL_BOSS_HUNT;
        quest->target = captain->num;
        quest->created_turn = 1;
        quests.push_back(quest);
        expect(helper.build_pirates_json().empty());

        auto *player = helper.create_faction("Bounty Hunters");
        helper.create_unit(player, surface);
        helper.setup_reports();
        json report;
        player->build_json_report(report, &helper.game_object(), nullptr);
        const auto &bounties = report["bounty_quests"]["global"];
        expect(bounties.size() == 1_ul);
        expect(bounties.dump().find("Saltglass Cove") == string::npos);
    };

    "battle reports keep the location of a hideout private in the gazette"_test = [] {
        struct Scenario {
            const char *category;
            bool pirate_attacker;
            bool pirate_defender;
            bool assassination;
            bool secret;
        };
        const Scenario scenarios[] = {
            {"monster_hunt", false, true, false, true},
            {"monster_aggression", true, false, false, true},
            {"battle", false, false, false, true},
            {"assassination", false, false, true, true},
            {"monster_hunt", false, true, false, false}
        };
        for (const auto &scenario : scenarios) {
            UnitTestHelper helper;
            helper.initialize_game();
            helper.setup_turn();
            WorldEventsEnabled world_events;
            auto *room = helper.get_region(0, 2, 0);
            auto *surface = helper.get_region(1, 1, 0);
            helper.clear_npc_units_in_region(room);
            room->level->levelType = ARegionArray::LEVEL_DUNGEON;
            room->type = R_DUNGEON;
            auto d = make_registry_dungeon(scenario.secret ? DungeonType::DUNGEON_PIRATE_HIDEOUT
                                                          : DungeonType::DUNGEON_SKELETON_RUINS,
                                           DungeonSlotState::ACTIVE, surface->num);
            d.name = scenario.secret ? "Saltglass Cove" : "Bellgrave Ruins";
            d.room_nums = { room->num };
            room->set_name(dungeon::display_name(d));
            helper.inject_dungeon(d);

            Unit *attacker = scenario.pirate_attacker ? helper.create_monster(room, I_PIRATES, 2)
                : helper.create_unit(helper.create_faction("Explorers"), room);
            Unit *defender = scenario.pirate_defender ? helper.create_monster(room, I_PIRATES, 2)
                : helper.create_unit(helper.create_faction("Defenders"), room);
            if (!scenario.pirate_attacker && !scenario.assassination) {
                attacker->SetMen(I_LEADERS, 200);
                attacker->items.SetNum(I_MSWORD, 200);
            }
            if (!scenario.pirate_attacker) helper.set_skill_level(attacker, S_COMBAT, 5);
            auto *fort = new Object(room);
            fort->type = O_FORT;
            fort->num = 42;
            fort->incomplete = 0;
            fort->set_name("Private Fort");
            room->objects.push_back(fort);
            defender->MoveUnit(fort);

            Faction *player = scenario.pirate_attacker ? defender->faction : attacker->faction;
            auto &game = helper.game_object();
            auto result = game.RunBattle(room, attacker, defender, scenario.assassination,
                                         0, scenario.assassination ? TRIGGER_ASSASSINATION : TRIGGER_ATTACK_ORDER);
            expect(result != BATTLE_IMPOSSIBLE);
            if (result == BATTLE_IMPOSSIBLE) continue;

            const auto out = game.events->WriteJSON("World", "January", 1, {});
            const auto issue = json::parse(out);
            bool found = false;
            for (const auto &event : issue["events"]) {
                if (event.value("category", string()) != scenario.category) continue;
                found = true;
                const auto message = event.value("text", string());
                expect(message.find(scenario.secret ? "the depths" : d.name) != string::npos);
            }
            expect(found);
            if (scenario.secret) {
                const auto public_text = game.events->Write("World", "January", 1);
                const auto coordinates = "(" + to_string(room->xloc) + "," + to_string(room->yloc);
                for (const auto *content : {&out, &public_text}) {
                    expect(content->find("Saltglass") == string::npos);
                    expect(content->find("Private") == string::npos);
                    expect(content->find(coordinates) == string::npos);
                }
            }
            json report;
            game.battles.back()->build_json_report(report, player);
            expect(report.dump().find(d.name) != string::npos);
        }
    };

    // -----------------------------------------------------------------------
    // settlement_stats gains per-type uncontrolled/contested breakdowns that
    // partition the world exactly: total == owned + uncontrolled + contested.
    // -----------------------------------------------------------------------
    "settlement_stats breaks down uncontrolled and contested by type"_test = [] {
        UnitTestHelper helper;
        helper.initialize_game();
        helper.setup_turn();

        ARegion *city    = helper.get_region(0, 0, 0);
        ARegion *town    = helper.get_region(0, 2, 0);
        ARegion *village = helper.get_region(1, 1, 0);

        // Wipe NPC guards/monsters so only the factions below guard anything.
        helper.clear_npc_units_in_region(city);
        helper.clear_npc_units_in_region(town);
        helper.clear_npc_units_in_region(village);

        // Owned settlement: the starting city, guarded by one player faction.
        Faction *solo = helper.create_faction("Solo Keepers");
        Unit *solo_guard = helper.get_first_unit(solo);
        solo_guard->guard = GUARD_GUARD;

        // Contested settlement: a town guarded by two player factions.
        town->add_town(TOWN_TOWN);
        Faction *red = helper.create_faction("Red Banner");
        Unit *red_guard = helper.create_unit(red, town);
        red_guard->guard = GUARD_GUARD;
        Faction *blue = helper.create_faction("Blue Banner");
        Unit *blue_guard = helper.create_unit(blue, town);
        blue_guard->guard = GUARD_GUARD;

        // Unguarded settlement: a village with no guarders at all.
        village->add_town(TOWN_VILLAGE);

        // A distinctive turn so this test only ever touches its own files.
        helper.game_object().year = 777;
        helper.game_object().month = 0;
        int turn = helper.turn_number();
        string prefix = "times." + to_string(turn) + ".";

        // Remove any stale files from a previous crashed run.
        for (auto const &entry : filesystem::directory_iterator(".")) {
            string name = entry.path().filename().string();
            if (name.rfind(prefix, 0) == 0) filesystem::remove(entry.path());
        }

        helper.game_object().WriteWorldEvents();

        // Locate the JSON newspaper written for this distinctive turn.
        string json_path;
        for (auto const &entry : filesystem::directory_iterator(".")) {
            string name = entry.path().filename().string();
            if (name.rfind(prefix, 0) == 0 && name.size() > 5 &&
                name.substr(name.size() - 5) == ".json") {
                json_path = entry.path().string();
                break;
            }
        }
        expect(!json_path.empty()) << "WriteWorldEvents must write a times JSON file";
        if (json_path.empty()) return;

        json j;
        {
            ifstream f(json_path);
            stringstream ss;
            ss << f.rdbuf();
            j = json::parse(ss.str());
        }

        // Remove the files written by this test.
        for (auto const &entry : filesystem::directory_iterator(".")) {
            string name = entry.path().filename().string();
            if (name.rfind(prefix, 0) == 0) filesystem::remove(entry.path());
        }

        const json &stats = j["settlement_stats"];
        expect(stats.value("total", 0) == 3) << "three settlements in total";
        expect(stats.value("uncontrolled", 0) == 1) << "one settlement is uncontrolled";
        expect(stats.value("contested", 0) == 1) << "one settlement is contested";

        const json &u = stats["uncontrolled_by_type"];
        const json &c = stats["contested_by_type"];
        const json &t = stats["total_by_type"];

        // The specific scenario: village unguarded, town contested, city owned.
        expect(u.value("villages", 0) == 1);
        expect(u.value("towns", 0) == 0);
        expect(u.value("cities", 0) == 0);
        expect(c.value("villages", 0) == 0);
        expect(c.value("towns", 0) == 1);
        expect(c.value("cities", 0) == 0);

        // Invariant: per-type sums equal the aggregate counts.
        int u_sum = u.value("villages", 0) + u.value("towns", 0) + u.value("cities", 0);
        int c_sum = c.value("villages", 0) + c.value("towns", 0) + c.value("cities", 0);
        expect(u_sum == stats.value("uncontrolled", 0));
        expect(c_sum == stats.value("contested", 0));

        // Invariant: total_by_type == owned + uncontrolled + contested per type.
        int owned_v = 0, owned_t = 0, owned_c = 0;
        for (const auto &o : stats["all_owners"]) {
            owned_v += o.value("villages", 0);
            owned_t += o.value("towns", 0);
            owned_c += o.value("cities", 0);
        }
        expect(t.value("villages", 0) == owned_v + u.value("villages", 0) + c.value("villages", 0));
        expect(t.value("towns", 0)    == owned_t + u.value("towns", 0)    + c.value("towns", 0));
        expect(t.value("cities", 0)   == owned_c + u.value("cities", 0)   + c.value("cities", 0));
        expect(owned_v == 0 && owned_t == 0 && owned_c == 1)
            << "the city is the only owned settlement";
    };
};
