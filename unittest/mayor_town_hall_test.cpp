#include "external/boost/ut.hpp"
#include "external/nlohmann/json.hpp"

using json = nlohmann::json;

#include "game.h"
#include "gamedata.h"
#include "market.h"
#include "object.h"
#include "unit.h"
#include "quests.h"
#include "testhelper.hpp"
#include <sstream>

namespace ut = boost::ut;

using namespace std;

namespace {
    // Find a LIVE mayor (1+ leader). Dead mayors (SetMen(0) leftovers) are skipped
    // — they otherwise persist in object lists until the engine's DeleteEmptyUnits.
    Unit *find_mayor(ARegion *r) {
        for (const auto o : r->objects) {
            for (const auto u : o->units) {
                if (u->type == U_MAYOR && u->GetMen() > 0) return u;
            }
        }
        return nullptr;
    }

    Object *find_town_hall(ARegion *r) {
        for (const auto o : r->objects) {
            if (o->type == O_TOWN_HALL) return o;
        }
        return nullptr;
    }

    // World-gen seeds the starting city with mayor + guards (CreateCityMons in
    // NewGame). Tests need a clean slate to drive the new spawn/flee paths
    // without interference. Kill all NPC city units in r.
    void clear_city_mons(ARegion *r, UnitTestHelper& helper) {
        int gfac = helper.get_guardfaction();
        bool removed_any = true;
        while (removed_any) {
            removed_any = false;
            for (auto o : r->objects) {
                for (auto u : o->units) {
                    if (u->faction->num != gfac) continue;
                    if (u->type == U_MAYOR || u->type == U_GUARD ||
                        u->type == U_GUARDMAGE || u->type == U_GUARDCOMMANDER) {
                        r->Kill(u);
                        removed_any = true;
                        break;
                    }
                }
                if (removed_any) break;
            }
        }
    }

    Unit *seed_city_guard(UnitTestHelper& helper, ARegion *r) {
        Faction *gfac = helper.get_faction(helper.get_guardfaction());
        Unit *g = helper.create_unit(gfac, r);
        g->type = U_GUARD;
        g->SetMen(I_LEADERS, 1000);   // overwhelming count to clear 50% × melee_max
        g->SetFlag(FLAG_BEHIND, 0);
        return g;
    }

    void expect_mayor_event(Faction *f, ARegion *r, const std::string& message) {
        int count = 0;
        for (const auto& event : f->events) {
            if (event.category != "mayor") continue;
            ++count;
            ut::expect(event.region == r);
            ut::expect(event.message == message);
        }
        ut::expect(count == 1);
    }

    void expect_eviction(Unit *unit, ARegion *r, int expected_count = 1) {
        int count = 0;
        const auto message = "The Mayor of " + r->town->name +
            " has taken office at the Town Hall. Your unit has been asked to vacate the building.";
        for (const auto& event : unit->faction->events) {
            if (event.category != "evict" || event.unit != unit) continue;
            ++count;
            ut::expect(event.region == r);
            ut::expect(event.message == message);
        }
        ut::expect(count == expected_count);
    }
}

ut::suite<"Mayor Town Hall"> mayor_town_hall_suite = [] {
    using namespace ut;

    "Newly spawned mayor has no equipment and no money"_test = [] {
        UnitTestHelper helper;
        helper.initialize_game();
        helper.setup_turn();

        Faction *f = helper.create_faction("Test Faction");
        Unit *leader = helper.get_first_unit(f);
        ARegion *r = leader->object->region;
        clear_city_mons(r, helper);

        helper.spawn_mayor(r);

        Unit *mayor = find_mayor(r);
        expect(mayor != nullptr);
        if (!mayor) return;

        expect(mayor->GetMen() == 1_i);
        expect(mayor->items.GetNum(I_SWORD) == 0_i);
        expect(mayor->items.GetNum(I_MSWORD) == 0_i);
        expect(mayor->items.GetNum(I_ADSWORD) == 0_i);
        expect(mayor->items.GetNum(I_CHAINARMOR) == 0_i);
        expect(mayor->items.GetNum(I_MCHAIN) == 0_i);
        expect(mayor->items.GetNum(I_ADRING) == 0_i);
        expect(mayor->items.GetNum(I_CORNUCOPIA) == 0_i);
        expect(mayor->items.GetNum(I_SHIELDSTONE) == 0_i);
        expect(mayor->GetMoney() == 0_i);
        expect(mayor->guard == GUARD_AVOID);
    };

    "After AdjustCityMons pass, mayor in hall gets full kit and base treasury"_test = [] {
        UnitTestHelper helper;
        helper.initialize_game();
        helper.setup_turn();

        Faction *f = helper.create_faction("Test Faction");
        Unit *leader = helper.get_first_unit(f);
        ARegion *r = leader->object->region;
        if (!r->town) return;
        clear_city_mons(r, helper);

        helper.create_building(r, nullptr, O_TOWN_HALL);
        Object *hall = find_town_hall(r);
        if (!hall) return;

        helper.spawn_mayor(r, hall);
        helper.run_adjust_city_mons(r);

        Unit *mayor = find_mayor(r);
        expect(mayor != nullptr);
        if (!mayor) return;

        bool has_weapon = mayor->items.GetNum(I_SWORD) > 0
                       || mayor->items.GetNum(I_MSWORD) > 0
                       || mayor->items.GetNum(I_ADSWORD) > 0;
        bool has_armor = mayor->items.GetNum(I_CHAINARMOR) > 0
                       || mayor->items.GetNum(I_MCHAIN) > 0
                       || mayor->items.GetNum(I_ADRING) > 0;
        expect(has_weapon);
        expect(has_armor);
        expect(mayor->items.GetNum(I_CORNUCOPIA) == 1_i);
        expect(mayor->items.GetNum(I_SHIELDSTONE) == 1_i);
        expect(mayor->GetMoney() >= (int)Globals->GUARD_MONEY);
        expect(mayor->guard == GUARD_AVOID);
    };

    "Mayor moves into empty completed Town Hall at end of turn"_test = [] {
        UnitTestHelper helper;
        helper.initialize_game();
        helper.setup_turn();

        Faction *f = helper.create_faction("Test Faction");
        Unit *leader = helper.get_first_unit(f);
        ARegion *r = leader->object->region;
        if (!r->town) return;
        clear_city_mons(r, helper);

        seed_city_guard(helper, r);
        helper.spawn_mayor(r);
        Unit *mayor = find_mayor(r);
        if (!mayor) return;
        expect(mayor->object == r->GetDummy());

        helper.create_building(r, nullptr, O_TOWN_HALL);
        Object *hall = find_town_hall(r);
        if (!hall) return;
        expect(hall->units.empty());

        helper.run_adjust_city_mons(r);

        expect(mayor->object == hall);
        expect_mayor_event(f, r, "The mayor of " + r->town->name + " has moved into the Town Hall.");
    };

    "Mayor does NOT move into incomplete Town Hall"_test = [] {
        UnitTestHelper helper;
        helper.initialize_game();
        helper.setup_turn();

        Faction *f = helper.create_faction("Test Faction");
        Unit *leader = helper.get_first_unit(f);
        ARegion *r = leader->object->region;
        if (!r->town) return;
        clear_city_mons(r, helper);

        seed_city_guard(helper, r);
        helper.spawn_mayor(r);
        Unit *mayor = find_mayor(r);
        if (!mayor) return;

        helper.create_building(r, leader, O_TOWN_HALL);
        Object *hall = find_town_hall(r);
        if (!hall) return;
        hall->incomplete = ObjectDefs[O_TOWN_HALL].cost;

        helper.run_adjust_city_mons(r);

        expect(mayor->object == r->GetDummy());
        expect(leader->object == hall);
        expect_eviction(leader, r, 0);
    };

    "Existing mayor takes ownership of an occupied Town Hall once"_test = [] {
        UnitTestHelper helper;
        helper.initialize_game();
        helper.setup_turn();

        Faction *f = helper.create_faction("Test Faction");
        Unit *leader = helper.get_first_unit(f);
        ARegion *r = leader->object->region;
        expect(r->town != nullptr);
        if (!r->town) return;
        clear_city_mons(r, helper);

        Unit *guard = seed_city_guard(helper, r);
        helper.spawn_mayor(r);
        Unit *mayor = find_mayor(r);
        expect(mayor != nullptr);
        if (!mayor) return;

        helper.create_building(r, nullptr, O_TOWN_HALL);
        Object *hall = find_town_hall(r);
        expect(hall != nullptr);
        if (!hall) return;
        guard->MoveUnit(hall);
        leader->MoveUnit(hall);
        Unit *builder = helper.create_unit(f, r);
        builder->MoveUnit(hall);
        Faction *visitors = helper.create_faction("Visitors");
        Unit *visitor = helper.create_unit(visitors, r);
        visitor->MoveUnit(hall);
        expect(hall->GetOwner() == guard);

        helper.run_adjust_city_mons(r);

        expect(mayor->object == hall);
        expect(hall->GetOwner() == mayor);
        expect(guard->object == hall);
        expect(hall->units.size() == 2_u);
        for (Unit *unit : {leader, builder, visitor}) {
            expect(unit->object == r->GetDummy());
            expect_eviction(unit, r);
        }

        visitor->MoveUnit(hall);
        helper.run_adjust_city_mons(r);

        expect(visitor->object == hall);
        expect(hall->GetOwner() == mayor);
        expect_eviction(visitor, r);
    };

    "Spawn into occupied completed Town Hall does not require 75% melee guards"_test = [] {
        UnitTestHelper helper;
        helper.initialize_game();
        helper.setup_turn();

        Faction *f = helper.create_faction("Test Faction");
        Unit *leader = helper.get_first_unit(f);
        ARegion *r = leader->object->region;
        expect(r->town != nullptr);
        if (!r->town) return;
        clear_city_mons(r, helper);

        leader->guard = GUARD_GUARD;

        helper.create_building(r, leader, O_TOWN_HALL);
        Object *hall = find_town_hall(r);
        expect(hall != nullptr);
        if (!hall) return;

        expect(find_mayor(r) == nullptr);
        expect(hall->GetOwner() == leader);

        helper.create_unit(f, r);
        helper.run_adjust_city_mons(r);

        Unit *mayor = find_mayor(r);
        expect(mayor != nullptr);
        if (mayor) {
            expect(mayor->object == hall);
            expect(hall->GetOwner() == mayor);
        }
        expect(leader->object == r->GetDummy());
        expect_eviction(leader, r);
        expect_mayor_event(f, r, "A new mayor has taken office at the Town Hall of " + r->town->name + ".");
    };

    "Mayor in Town Hall persists when guards drop (no attitude change)"_test = [] {
        UnitTestHelper helper;
        helper.initialize_game();
        helper.setup_turn();

        Faction *f = helper.create_faction("Test Faction");
        Unit *leader = helper.get_first_unit(f);
        ARegion *r = leader->object->region;
        if (!r->town) return;
        clear_city_mons(r, helper);

        helper.create_building(r, nullptr, O_TOWN_HALL);
        Object *hall = find_town_hall(r);
        if (!hall) return;

        helper.spawn_mayor(r, hall);
        Unit *mayor = find_mayor(r);
        if (!mayor) return;

        helper.run_adjust_city_mons(r);

        expect(find_mayor(r) != nullptr);
    };

    "Mayor in dummy flees when guards drop below 50%"_test = [] {
        UnitTestHelper helper;
        helper.initialize_game();
        helper.setup_turn();

        Faction *f = helper.create_faction("Test Faction");
        Unit *leader = helper.get_first_unit(f);
        ARegion *r = leader->object->region;
        if (!r->town) return;
        clear_city_mons(r, helper);

        helper.spawn_mayor(r);
        expect(find_mayor(r) != nullptr);

        helper.run_adjust_city_mons(r);

        expect(find_mayor(r) == nullptr);
        expect_mayor_event(f, r, "The mayor of " + r->town->name +
            " has fled the settlement after the city guard was weakened.");
    };

    "Mayor in hall flees when guard faction is HOSTILE to a guarding player"_test = [] {
        UnitTestHelper helper;
        helper.initialize_game();
        helper.setup_turn();

        Faction *f = helper.create_faction("Test Faction");
        Unit *leader = helper.get_first_unit(f);
        ARegion *r = leader->object->region;
        if (!r->town) return;
        clear_city_mons(r, helper);

        helper.create_building(r, nullptr, O_TOWN_HALL);
        Object *hall = find_town_hall(r);
        if (!hall) return;
        helper.spawn_mayor(r, hall);

        leader->guard = GUARD_GUARD;

        Faction *gfac = helper.get_faction(helper.get_guardfaction());
        gfac->set_attitude(f->num, AttitudeType::HOSTILE);

        helper.run_adjust_city_mons(r);

        expect(find_mayor(r) == nullptr);
        expect_mayor_event(f, r, "The mayor of " + r->town->name +
            " has left the settlement because the city guard is hostile toward a faction guarding it.");
    };

    "Mayor outside the hall reports HOSTILE when both departure conditions apply"_test = [] {
        UnitTestHelper helper;
        helper.initialize_game();
        helper.setup_turn();

        Faction *f = helper.create_faction("Test Faction");
        Unit *leader = helper.get_first_unit(f);
        ARegion *r = leader->object->region;
        expect(r->town != nullptr);
        if (!r->town) return;
        clear_city_mons(r, helper);
        helper.spawn_mayor(r);

        leader->guard = GUARD_GUARD;
        Faction *gfac = helper.get_faction(helper.get_guardfaction());
        gfac->set_attitude(f->num, AttitudeType::HOSTILE);

        helper.run_adjust_city_mons(r);

        expect(find_mayor(r) == nullptr);
        expect_mayor_event(f, r, "The mayor of " + r->town->name +
            " has left the settlement because the city guard is hostile toward a faction guarding it.");
    };

    "Mayor in hall stays when guard faction is UNFRIENDLY to a guarding player"_test = [] {
        // UNFRIENDLY is the soft penalty: mayor (and quests) survive; only quest
        // redemption is gated. Only HOSTILE causes the mayor to flee.
        UnitTestHelper helper;
        helper.initialize_game();
        helper.setup_turn();

        Faction *f = helper.create_faction("Test Faction");
        Unit *leader = helper.get_first_unit(f);
        ARegion *r = leader->object->region;
        if (!r->town) return;
        clear_city_mons(r, helper);

        helper.create_building(r, nullptr, O_TOWN_HALL);
        Object *hall = find_town_hall(r);
        if (!hall) return;
        helper.spawn_mayor(r, hall);

        leader->guard = GUARD_GUARD;

        Faction *gfac = helper.get_faction(helper.get_guardfaction());
        gfac->set_attitude(f->num, AttitudeType::UNFRIENDLY);

        helper.run_adjust_city_mons(r);

        expect(find_mayor(r) != nullptr);
    };

    "Mayor does NOT spawn when guard faction is UNFRIENDLY to guarding player"_test = [] {
        // UNFRIENDLY blocks spawn (e.g. attacker killed the previous mayor this turn).
        // Only an existing mayor is allowed to stay at UNFRIENDLY — a new one cannot appear.
        UnitTestHelper helper;
        helper.initialize_game();
        helper.setup_turn();

        Faction *f = helper.create_faction("Test Faction");
        Unit *leader = helper.get_first_unit(f);
        ARegion *r = leader->object->region;
        if (!r->town) return;
        clear_city_mons(r, helper);

        helper.create_building(r, nullptr, O_TOWN_HALL);
        if (!find_town_hall(r)) return;

        leader->guard = GUARD_GUARD;
        Faction *gfac = helper.get_faction(helper.get_guardfaction());
        gfac->set_attitude(f->num, AttitudeType::UNFRIENDLY);

        expect(find_mayor(r) == nullptr);

        helper.run_adjust_city_mons(r);

        expect(find_mayor(r) == nullptr);
    };

    "Mayor does NOT spawn when guard faction is HOSTILE to lone guarding player"_test = [] {
        UnitTestHelper helper;
        helper.initialize_game();
        helper.setup_turn();

        Faction *f = helper.create_faction("Test Faction");
        Unit *leader = helper.get_first_unit(f);
        ARegion *r = leader->object->region;
        if (!r->town) return;
        clear_city_mons(r, helper);

        helper.create_building(r, nullptr, O_TOWN_HALL);

        leader->guard = GUARD_GUARD;
        Faction *gfac = helper.get_faction(helper.get_guardfaction());
        gfac->set_attitude(f->num, AttitudeType::HOSTILE);

        helper.run_adjust_city_mons(r);

        expect(find_mayor(r) == nullptr);
    };

    "Mayor does not spawn when no one stands on guard"_test = [] {
        UnitTestHelper helper;
        helper.initialize_game();
        helper.setup_turn();

        Faction *f = helper.create_faction("Test Faction");
        Unit *leader = helper.get_first_unit(f);
        ARegion *r = leader->object->region;
        if (!r->town) return;
        clear_city_mons(r, helper);

        helper.create_building(r, leader, O_TOWN_HALL);
        Object *hall = find_town_hall(r);
        expect(hall != nullptr);
        if (!hall) return;

        helper.run_adjust_city_mons(r);

        expect(find_mayor(r) == nullptr);
        expect(leader->object == hall);
        expect_eviction(leader, r, 0);
    };

    "Mayor returns after hostility and evicts all occupants including newly formed units"_test = [] {
        UnitTestHelper helper;
        helper.initialize_game();
        helper.setup_turn();
        Faction *f = helper.create_faction("Builders");
        Unit *leader = helper.get_first_unit(f);
        ARegion *r = leader->object->region;
        expect(r->town != nullptr);
        if (!r->town) return;
        clear_city_mons(r, helper);
        Faction *guards = helper.get_faction(helper.get_guardfaction());
        leader->guard = GUARD_GUARD;
        helper.create_building(r, nullptr, O_TOWN_HALL);
        Object *hall = find_town_hall(r);
        expect(hall != nullptr);
        if (!hall) return;

        // Drive only the relevant phases. Set reputation explicitly instead of
        // waiting for random recovery in PostProcessTurn.
        const auto orders = [&](const string& body) {
            stringstream input;
            input << "#atlantis " << f->num << "\nunit " << leader->num << "\n"
                  << body << "\n#end\n";
            helper.parse_orders(f->num, input);
        };
        const auto enter_hall = [&] {
            orders("enter " + to_string(hall->num));
            helper.run_enter();
        };
        r->markets.insert(r->markets.begin(),
            new Market(Market::MarketType::M_BUY, I_LEADERS, 100, 10, 0, 10000, 1, 10));
        const auto recruit = [&](int alias) -> Unit * {
            orders("form " + to_string(alias) + "\nbuy 1 " + ItemDefs[I_LEADERS].abr + "\nend");
            Unit *unit = r->GetUnitAlias(alias, f->num);
            expect(unit != nullptr);
            if (!unit) return nullptr;
            unit->items.SetNum(I_SILVER, 100);
            helper.run_buy_orders();
            expect(unit->GetMen() == 1_i);
            return unit;
        };

        // 1. Start with a seated, invested mayor and a live local quest.
        helper.spawn_mayor(r, hall);
        Unit *old_mayor = find_mayor(r);
        expect(old_mayor != nullptr);
        if (!old_mayor) return;
        expect(hall->GetOwner() == old_mayor);
        helper.run_adjust_city_mons(r);
        helper.run_generate_quests_for_mayor(r, old_mayor);
        const auto has_old_quests = [issuer = old_mayor->num] {
            for (const auto& q : quests)
                if (q->scope == Quest::SCOPE_LOCAL && q->issuer_unit == issuer) return true;
            return false;
        };
        expect(has_old_quests());

        // 2. Flight clears the old board before the empty unit is removed.
        helper.setup_turn();
        guards->set_attitude(f->num, AttitudeType::HOSTILE);
        helper.run_adjust_city_mons(r);
        expect(!has_old_quests());
        helper.run_delete_empty_units();
        expect(find_mayor(r) == nullptr);
        expect(hall->units.empty());

        // 3–4. ENTER precedes FORM by a turn because FORM runs during parsing.
        helper.setup_turn();
        enter_hall();
        helper.run_adjust_city_mons(r);
        expect(hall->GetOwner() == leader);
        helper.setup_turn();
        Unit *inside = recruit(1);
        if (!inside) return;
        helper.run_adjust_city_mons(r);
        expect(inside->object == hall);

        // 5. UNFRIENDLY still blocks a successor.
        helper.setup_turn();
        guards->set_attitude(f->num, AttitudeType::UNFRIENDLY);
        helper.run_adjust_city_mons(r);
        expect(find_mayor(r) == nullptr);
        expect(hall->GetOwner() == leader);
        expect_eviction(leader, r, 0);
        expect_eviction(inside, r, 0);

        // 6. Unit numbers can be reused. The old object remains in regional
        // cleanup storage until ClearHell, so compare the actual units.
        helper.setup_turn();
        guards->set_attitude(f->num, AttitudeType::NEUTRAL);
        helper.run_adjust_city_mons(r);
        Unit *mayor = find_mayor(r);
        expect(mayor != nullptr);
        if (!mayor) return;
        expect(mayor != old_mayor);
        expect(hall->GetOwner() == mayor);
        expect(hall->units.size() == 1_u);
        expect(mayor->items.GetNum(I_CORNUCOPIA) == 0_i);
        for (auto unit : {leader, inside}) {
            expect(unit->object == r->GetDummy());
            expect_eviction(unit, r);
        }

        // 7. A neutral player cannot re-enter. The mayor receives the seal.
        helper.setup_turn();
        const auto errors = f->errors.size();
        enter_hall();
        expect(f->errors.size() == errors + 1);
        if (f->errors.size() > errors) {
            expect(f->errors.back().unit == leader);
            expect(f->errors.back().message == "ENTER: Is refused entry.");
        }
        expect(leader->object == r->GetDummy());
        helper.run_adjust_city_mons(r);
        expect(mayor->items.GetNum(I_CORNUCOPIA) == 1_i);

        // 8. FORM now starts outside, without another eviction.
        helper.setup_turn();
        Unit *outside = recruit(2);
        if (!outside) return;
        expect(outside->object == r->GetDummy());
        helper.run_adjust_city_mons(r);
        expect(hall->GetOwner() == mayor);
        expect_eviction(leader, r);
        expect_eviction(inside, r);
        expect_eviction(outside, r, 0);
    };

    "Mayor killed in combat has quests cleaned up at the end of the turn"_test = [] {
        UnitTestHelper helper;
        helper.initialize_game();
        helper.setup_turn();

        Faction *f = helper.create_faction("Test Faction");
        Unit *leader = helper.get_first_unit(f);
        ARegion *r = leader->object->region;
        if (!r->town) return;
        clear_city_mons(r, helper);

        helper.create_building(r, nullptr, O_TOWN_HALL);
        Object *hall = find_town_hall(r);
        if (!hall) return;

        helper.spawn_mayor(r, hall);
        Unit *mayor = find_mayor(r);
        if (!mayor) return;
        mayor->items.SetNum(I_CORNUCOPIA, 1);   // seal of office; quest generation requires it

        helper.run_generate_quests_for_mayor(r, mayor);
        int mayor_num = mayor->num;

        bool had_quests = false;
        for (const auto& q : quests)
            if (q->scope == Quest::SCOPE_LOCAL && q->issuer_unit == mayor_num)
                had_quests = true;
        expect(had_quests) << "mayor must have quests before test";

        // Combat kill, then the engine's own order: DeleteEmptyUnits removes the
        // dead mayor right after the fighting, long before PostProcessTurn runs
        // AdjustCityMons and then ExpireLocalQuests.
        mayor->SetMen(I_LEADERS, 0);
        helper.run_delete_empty_units();
        helper.run_adjust_city_mons(r);
        helper.run_expire_local_quests();

        bool quests_remain = false;
        for (const auto& q : quests)
            if (q->scope == Quest::SCOPE_LOCAL && q->issuer_unit == mayor_num)
                quests_remain = true;
        expect(!quests_remain) << "a combat-killed mayor's quests must be gone after the end-of-turn sweep";
    };

    "Fleeing mayor takes all gear — nothing leaks to the city guards"_test = [] {
        UnitTestHelper helper;
        helper.initialize_game();
        helper.setup_turn();

        Faction *f = helper.create_faction("Test Faction");
        Unit *leader = helper.get_first_unit(f);
        ARegion *r = leader->object->region;
        if (!r->town) return;
        clear_city_mons(r, helper);

        // A surviving ranged guard is the faction-mate that ARegion::Kill()
        // would otherwise gift the fleeing mayor's gear to. Ranged guards do
        // not count toward melee_men, so the mayor still flees (<50% melee).
        Faction *gfac = helper.get_faction(helper.get_guardfaction());
        Unit *archer = helper.create_unit(gfac, r);
        archer->type = U_GUARD;
        archer->SetMen(I_LEADERS, 20);
        archer->SetFlag(FLAG_BEHIND, 1);

        helper.spawn_mayor(r);
        Unit *mayor = find_mayor(r);
        if (!mayor) return;
        mayor->items.SetNum(I_MSWORD, 1);
        mayor->items.SetNum(I_MCHAIN, 1);
        mayor->items.SetNum(I_SHIELDSTONE, 1);

        // No melee guards → melee_men 0 < 50% → mayor flees.
        helper.run_adjust_city_mons(r);

        // Mayor fled empty-handed: men gone AND all gear gone.
        expect(mayor->GetMen() == 0_i);
        expect(mayor->items.GetNum(I_MSWORD) == 0_i);
        expect(mayor->items.GetNum(I_MCHAIN) == 0_i);
        expect(mayor->items.GetNum(I_SHIELDSTONE) == 0_i);

        // The guard did NOT inherit the mayor's artifacts.
        expect(archer->items.GetNum(I_MSWORD) == 0_i);
        expect(archer->items.GetNum(I_MCHAIN) == 0_i);
        expect(archer->items.GetNum(I_SHIELDSTONE) == 0_i);
    };

    "AdjustCityMon does not multiply a stray shieldstone on archers"_test = [] {
        UnitTestHelper helper;
        helper.initialize_game();
        helper.setup_turn();

        Faction *f = helper.create_faction("Test Faction");
        Unit *leader = helper.get_first_unit(f);
        ARegion *r = leader->object->region;
        if (!r->town) return;
        clear_city_mons(r, helper);

        // Ranged guard with a stray shieldstone (an IT_BATTLE artifact that is
        // NOT rank-issued). It must stay at 1, not get scaled to men-count.
        Faction *gfac = helper.get_faction(helper.get_guardfaction());
        Unit *archer = helper.create_unit(gfac, r);
        archer->type = U_GUARD;
        archer->SetMen(I_LEADERS, 10);
        archer->SetFlag(FLAG_BEHIND, 1);
        archer->items.SetNum(I_LONGBOW, 10);
        archer->items.SetNum(I_LEATHERARMOR, 10);
        archer->items.SetNum(I_SHIELDSTONE, 1);

        helper.run_adjust_city_mons(r);

        int men = archer->GetMen();
        expect(men > 0_i);
        // Stray shieldstone left untouched (not multiplied to men-count).
        expect(archer->items.GetNum(I_SHIELDSTONE) == 1_i);
        // Rank-issued kit is synced to the (grown) men count.
        expect(eq(archer->items.GetNum(I_LONGBOW), men));
        expect(eq(archer->items.GetNum(I_LEATHERARMOR), men));
    };
};
