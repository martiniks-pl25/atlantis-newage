#include "external/boost/ut.hpp"
#include "battle.h"
#include "game.h"
#include "gamedata.h"
#include "namegen.h"
#include "quests.h"
#include "rng.hpp"
#include "string_filters.hpp"
#include "testhelper.hpp"

#include <algorithm>
#include <array>
#include <sstream>

namespace ut = boost::ut;

namespace {
    DungeonInstance make_ruins(int id, ARegion *surface, ARegion *room, DungeonSlotState state)
    {
        DungeonInstance d;
        d.id = id;
        d.state = state;
        d.spawn_turn = 1;
        d.surface_region_num = surface->num;
        d.entry_region_num = room->num;
        d.room_nums = { room->num };
        return d;
    }

    Object *add_portal(ARegion *region, int number)
    {
        auto *portal = new Object(region);
        portal->type = O_DUNGEON_ENTRANCE;
        portal->num = number;
        portal->incomplete = 0;
        portal->set_name("Old Portal");
        region->objects.push_back(portal);
        return portal;
    }
}

ut::suite<"DungeonName"> dungeon_name_suite = [] {
    using namespace ut;

    "themed pools contain distinct report-safe names"_test = [] {
        std::set<std::string> all;
        for (std::size_t i = 0; i < DungeonTypeDefs.size(); ++i) {
            const auto &pool = dungeonNamePool(static_cast<DungeonType>(i));
            expect(pool.size() >= 900_ul);
            for (const auto &name : pool) {
                expect(std::all_of(name.begin(), name.end(), [](unsigned char ch) {
                    return ch >= 32 && ch <= 126;
                }));
                expect((name | filter::legal_characters) == name);
                expect(all.insert(name).second);
            }
        }
    };

    "name generation skips used names without drawing from the game RNG"_test = [] {
        const auto type = DungeonType::DUNGEON_SKELETON_RUINS;
        std::array<int, 8> before{}, after{};
        rng::seed_random(0x12345678);
        for (auto &value : before) value = rng::get_random(1000000);

        rng::seed_random(0x12345678);
        const auto first = getDungeonName(type, 42, {});
        expect(getDungeonName(type, 42, {}) == first);
        expect(getDungeonName(type, 42, {first}) != first);
        const auto &pool = dungeonNamePool(type);
        std::set<std::string> used(pool.begin(), pool.end());
        expect(getDungeonName(type, 42, used) == first + " II");
        used.insert(first + " II");
        used.insert(first + " III");
        expect(getDungeonName(type, 42, used) == first + " IV");
        for (auto &value : after) value = rng::get_random(1000000);
        expect(before == after);
    };

    "legacy dungeons are named once and retain their open and closed portals"_test = [] {
        UnitTestHelper helper;
        helper.initialize_game();
        helper.setup_turn();
        auto *surface = helper.get_region(1, 1, 0);
        auto *second_surface = helper.get_region(1, 3, 0);
        auto *room = helper.get_region(0, 2, 0);
        auto *second_room = helper.get_region(0, 0, 0);
        surface->set_name("Greywood");
        second_surface->set_name("Greywood");
        auto *entrance = add_portal(surface, 42);
        auto *exit = add_portal(room, 43);
        auto *closing_exit = add_portal(second_room, 43);

        auto open = make_ruins(8, surface, room, DungeonSlotState::ACTIVE);
        open.entrance_object_num = 42;
        open.exit_object_num = 43;
        auto closing = make_ruins(5, second_surface, second_room, DungeonSlotState::DYING);
        closing.exit_object_num = 43;
        helper.inject_dungeon(open);
        helper.inject_dungeon(closing);
        helper.ensure_dungeon_names();

        const auto first = helper.get_dungeon(0);
        const auto second = helper.get_dungeon(1);
        expect(!first.name.empty());
        expect(!second.name.empty());
        expect(first.name != second.name);
        expect(room->name == dungeon::display_name(first));
        expect(second_room->name == dungeon::display_name(second));
        expect(entrance->name.starts_with(dungeon::display_name(first)));
        expect(entrance->describe.find("Ancient ruins. Opened in January, Year 1.") != std::string::npos);
        expect(exit->name.starts_with("Exit to Greywood"));
        expect(closing_exit->name.starts_with("Exit to Greywood"));
        expect(closing_exit->describe == "Leads back to Greywood.");
        expect(second.entrance_object_num == -1);

        helper.ensure_dungeon_names();
        expect(helper.get_dungeon(0).name == first.name);
        expect(helper.get_dungeon(1).name == second.name);
        expect(helper.get_dungeon(0).spawn_turn == open.spawn_turn);
        expect(helper.used_dungeon_names().size() == 2_ul);
    };

    "saves retain dungeon names and IDs even after the last instance collapses"_test = [] {
        UnitTestHelper helper;
        helper.initialize_game();
        helper.setup_turn();
        auto *surface = helper.get_region(1, 1, 0);

        std::istringstream pre_dungeon_save("");
        expect(helper.read_dungeons(pre_dungeon_save));
        std::stringstream legacy;
        legacy << "DUNGEONS\n1\nBEGIN_DUNGEON\nid 42\nname \nstate 1\nsurface_region "
               << surface->num << "\nEND_DUNGEON\nEND_DUNGEONS\n";
        expect(helper.read_dungeons(legacy));
        expect(helper.next_dungeon_id() == 43);
        expect(helper.get_dungeon(0).name.empty());
        helper.ensure_dungeon_names();
        const auto assigned = helper.get_dungeon(0).name;

        std::stringstream named;
        helper.write_dungeons(named);
        expect(helper.read_dungeons(named, true));
        expect(helper.get_dungeon(0).name == assigned);
        expect(helper.used_dungeon_names().contains(assigned));

        helper.game_object().activeDungeons.front().state = DungeonSlotState::COLLAPSING;
        helper.run_process_dungeons();
        expect(helper.dungeons_empty());
        std::stringstream collapsed;
        helper.write_dungeons(collapsed);
        expect(helper.read_dungeons(collapsed, true));
        expect(helper.dungeons_empty());
        expect(helper.next_dungeon_id() == 43);
        expect(helper.used_dungeon_names().contains(assigned));
        expect(getDungeonName(DungeonType::DUNGEON_SKELETON_RUINS, 42, helper.used_dungeon_names()) != assigned);
    };

    "a missing or truncated naming block cannot be accepted for a new save"_test = [] {
        UnitTestHelper helper;
        std::istringstream missing("DUNGEONS\n0\nEND_DUNGEONS\n");
        std::istringstream truncated("DUNGEONS\n0\nEND_DUNGEONS\nDUNGEON_NAMING 43 2\n\"Ashvault Ruins\"\n");
        expect(!helper.read_dungeons(missing, true));
        expect(!helper.read_dungeons(truncated, true));
    };

    "the mayor and closure reports identify the same ruins when two share a province"_test = [] {
        UnitTestHelper helper;
        helper.initialize_game();
        helper.setup_turn();
        auto *fac = helper.create_faction("Adventurers");
        auto *city = helper.get_region(0, 0, 0);
        auto *surface = helper.get_region(1, 1, 0);
        auto *room = helper.get_region(0, 2, 0);
        auto *second_surface = helper.get_region(1, 3, 0);
        surface->set_name("Greywood");
        second_surface->set_name("Greywood");
        auto *entrance = add_portal(surface, 42);
        add_portal(second_surface, 42);
        auto *attacker = helper.create_unit(fac, room);
        attacker->SetMen(I_LEADERS, 200);
        attacker->items.SetNum(I_MSWORD, 200);
        helper.set_skill_level(attacker, S_COMBAT, 5);
        helper.create_unit(fac, surface);
        helper.create_unit(fac, second_surface);

        auto d = make_ruins(42, surface, room, DungeonSlotState::ACTIVE);
        d.entrance_object_num = 42;
        auto *boss = helper.create_monster(room, I_LICH, 1);
        helper.inject_dungeon(d);
        auto second = make_ruins(43, second_surface, city, DungeonSlotState::ACTIVE);
        second.entrance_object_num = 42;
        helper.create_monster(city, I_LICH, 1);
        helper.inject_dungeon(second);
        helper.ensure_dungeon_names();
        const auto first_name = helper.get_dungeon(0).name;
        const auto second_name = helper.get_dungeon(1).name;
        expect(first_name != second_name);
        expect(entrance->name.starts_with("The " + first_name));
        expect(room->name == "The " + first_name);

        auto quest = std::make_shared<Quest>();
        quest->num = 1;
        quest->scope = Quest::SCOPE_LOCAL;
        quest->subtype = Quest::LOCAL_LAIR_CLEAR;
        quest->issuer_region = city->num;
        quest->created_turn = 1;
        quest->expires_turn = 99;
        quest->tokens = 5;
        quest->regionnum = surface->num;
        quest->target = boss->num;
        quest->building = -(static_cast<int>(d.type) + 1);
        quests.push_back(quest);
        fac->known_local_quests.insert(quest->num);
        helper.setup_reports();

        json report;
        fac->build_json_report(report, &helper.game_object(), nullptr);
        const auto &local = report["bounty_quests"]["local"];
        expect(local.size() == 1_ul);
        if (!local.empty())
            expect(local.front().value("description", std::string{}).find(first_name) != std::string::npos);

        auto register_a = helper.build_dungeons_json();
        expect(register_a.size() == 2_ul);
        for (const auto &entry : register_a) expect(entry["state"] == "open");

        helper.setup_turn();
        room->ZeroNeighbors();  // The two stand-in rooms belong to separate dungeon cells.
        const auto result = helper.run_battle(room, attacker, boss);
        expect(result == BATTLE_WON);
        if (result != BATTLE_WON) return;
        expect(quests.size() == 0_ul);
        helper.run_delete_empty_units();
        helper.run_process_dungeons();

        auto register_b = helper.build_dungeons_json();
        expect(register_b.size() == 2_ul);
        for (const auto &entry : register_b) {
            const bool closed = entry["id"] == d.id;
            expect(entry["name"] == "The " + (closed ? first_name : second_name));
            const char *state = closed ? "closing" : "open";
            expect(entry["state"] == state);
        }
        bool warned = false;
        for (const auto &event : fac->events) {
            if (event.category != "dungeon" || event.message.find("The Exit is still open.") == std::string::npos)
                continue;
            warned = true;
            expect(event.message.find(first_name) != std::string::npos);
            expect(event.region == nullptr);
        }
        expect(warned);
        const auto issue = helper.game_object().events->WriteJSON("World", "January", 1, {});
        expect(issue.find(first_name) != std::string::npos);
        expect(issue.find(second_name) == std::string::npos);
    };
};
