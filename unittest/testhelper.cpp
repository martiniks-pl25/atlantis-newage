#include "../game.h"
#include "../battle.h"
#include "../gamedata.h"
#include "../quests.h"
#include "../rng.hpp"
#include "../logger.hpp"
#include "testhelper.hpp"

UnitTestHelper::UnitTestHelper() {
    rng::seed_random(0xdeadbeef); // Seed the random number generator with a fixed value for reproducibility.

    // std::cerr << "Seeding random number generator with 0xdeadbeef" << std::endl;
    // for (int i = 0; i < 10; i++) {
    //     std::cerr << "rng::generator() = " << rng::generator()() << std::endl;
    // }

    game.init_random_seed = []() { rng::seed_random(0xdeadbeef); };

    // Set up the output streams to capture the output.
    logger::set_stream(log_stream);
}

UnitTestHelper::~UnitTestHelper() { }

int UnitTestHelper::initialize_game() {
    // Clear global quest state so tests don't bleed into each other.
    quests = QuestList{};
    return game.NewGame();
}

void UnitTestHelper::setup_turn() {
    game.ModifyTablesPerRuleset();
    game.PreProcessTurn();
}

void UnitTestHelper::setup_reports() {
    game.MakeFactionReportLists();
}

int UnitTestHelper::get_region_count() {
    return game.regions.size();
}

Game& UnitTestHelper::game_object() {
    return game;
}

Faction *UnitTestHelper::create_faction(std::string name) {
    auto fac = game.AddFaction(0, nullptr);
    fac->set_name(name);
    return fac;
}

Faction *UnitTestHelper::get_faction(int id) {
    return GetFaction(game.factions, id);
}

Unit *UnitTestHelper::get_first_unit(Faction *faction) {
    // This is pretty gross.. a faction should have a link to it's own units, but it doesn't.
    for (size_t i = 0; i < game.maxppunits; i++) {
        if (game.ppUnits[i] && game.ppUnits[i]->faction == faction) return game.ppUnits[i];
    }
    return nullptr;
}

Unit *UnitTestHelper::create_unit(Faction *faction, ARegion *region) {
    Unit *temp2 = game.GetNewUnit(faction);
    temp2->SetMen(I_LEADERS, 1);
    temp2->MoveUnit(region->GetDummy());
    return temp2;
}

void UnitTestHelper::create_fleet(ARegion *region, Unit *owner, int ship_type, int ship_count) {
    for (auto i = 0; i < ship_count; i++)
        game.CreateShip(region, owner, ship_type);

}

void UnitTestHelper::create_building(ARegion *region, Unit *owner, int building_type) {
    Object * obj = new Object(region);
    obj->type = building_type;
    obj->num = region->buildingseq++;
    obj->set_name("Building");
    region->objects.push_back(obj);
    ObjectType ob = ObjectDefs[building_type];
    if (ob.flags & ObjectType::SACRIFICE) {
        // set up the items sacrifice needed
        obj->incomplete = -(ob.sacrifice_amount);
    } else {
        obj->incomplete = -(ob.maxMaintenance);
    }
    if (owner) owner->MoveUnit(obj);
}

ARegion *UnitTestHelper::get_region(int x, int y, int z) {
    ARegionArray *level = game.regions.pRegionArrays[z];
    return level->GetRegion(x, y);
}

void UnitTestHelper::set_surface_world_size(int width, int height) {
    SetUnittestSurfaceWorldSize(width, height);
}

int UnitTestHelper::connected_distance(ARegion *reg1, ARegion *reg2, int penalty, int max) {
    return game.regions.get_connected_distance(reg1, reg2, penalty, max);
}

std::string UnitTestHelper::log_output() {
    return log_stream.str();
}

void UnitTestHelper::parse_orders(int faction_id, std::istream& orders, orders_check *check) {
    game.ParseOrders(faction_id, orders, check);
}

void UnitTestHelper::check_transport_orders() {
    game.CheckTransportOrders();
}

void UnitTestHelper::move_units() {
    game.RunMovementOrders();
}

void UnitTestHelper::run_enter() {
    game.RunEnterOrders(0);
}

void UnitTestHelper::run_destroy() {
    game.RunDestroyOrders();
}

void UnitTestHelper::run_sacrifice() {
    game.RunSacrificeOrders();
}

void UnitTestHelper::run_pirate_raid(ARegion *r, Unit *u) {
    game.PirateRaidBuildings(r, u);
}

void UnitTestHelper::run_behemoth_trample(ARegion *r, Unit *u) {
    game.BehemothTrampleBuildings(r, u);
}

void UnitTestHelper::run_pirate_recruit_land_crew(const RecruitRules& rules) {
    game.PirateRecruitLandCrew(rules);
}

void UnitTestHelper::run_pirate_seize_empty_ships(const SeizeRules& rules) {
    game.PirateSeizeEmptyShips(rules);
}

void UnitTestHelper::run_pirate_promote_fleets(const PromotionRules& rules) {
    game.PromotePirateFleets(rules);
}

void UnitTestHelper::run_make_pirate_fleet(ARegion *region, const SpawnRules& rules) {
    game.MakePirateFleet(region, rules);
}

void UnitTestHelper::run_call_pirates(ARegion *region, Unit *caster, const WhistleRules& rules) {
    game.RunCallPirates(region, caster, rules);
}

void UnitTestHelper::run_make_pirate_lair(Object *obj, const SpawnRules& rules) {
    game.MakePirateLair(obj, rules);
}

Object *UnitTestHelper::create_empty_fleet(ARegion *region, int ship_type, const std::string& fleet_name) {
    Object *fleet = new Object(region);
    fleet->type = O_FLEET;
    fleet->num = game.shipseq++;
    fleet->set_name(fleet_name);
    fleet->AddShip(ship_type);
    region->objects.push_back(fleet);
    return fleet;
}

Object *UnitTestHelper::create_empty_fleet_multi(ARegion *region, std::initializer_list<int> ship_types, const std::string& fleet_name) {
    Object *fleet = new Object(region);
    fleet->type = O_FLEET;
    fleet->num = game.shipseq++;
    fleet->set_name(fleet_name);
    for (int t : ship_types) fleet->AddShip(t);
    region->objects.push_back(fleet);
    return fleet;
}

int UnitTestHelper::run_battle(ARegion *r, Unit *attacker, Unit *target) {
    return game.RunBattle(r, attacker, target, 0, 0, TRIGGER_ATTACK_ORDER);
}

Unit *UnitTestHelper::create_npc_pirate_fleet(ARegion *region, int pirate_count) {
    Faction *monfac = GetFaction(game.factions, game.monfaction);

    Object *fleet = new Object(region);
    fleet->type = O_FLEET;
    fleet->num = game.shipseq++;
    fleet->set_name("Pirate Cog");
    fleet->AddShip(I_COG);
    region->objects.push_back(fleet);

    Unit *pirates = game.GetNewUnit(monfac);
    pirates->type = U_WMON;
    pirates->guard = GUARD_AVOID;
    pirates->SetFlag(FLAG_HOLDING, 1);
    pirates->items.SetNum(I_PIRATES, pirate_count);
    pirates->MoveUnit(fleet);
    return pirates;
}

Unit *UnitTestHelper::create_npc_pirate_captain(ARegion *region, Object *fleet) {
    Faction *monfac = GetFaction(game.factions, game.monfaction);

    Unit *captain = game.GetNewUnit(monfac);
    captain->type = U_WMON;
    captain->guard = GUARD_AVOID;
    captain->SetFlag(FLAG_HOLDING, 1);
    captain->SetFlag(FLAG_BEHIND, 1);
    captain->items.SetNum(I_PIRATE_CAPTAIN, 1);
    captain->MoveUnit(fleet);
    return captain;
}

Unit *UnitTestHelper::create_npc_pirate_bosun(ARegion *region, Object *fleet) {
    Faction *monfac = GetFaction(game.factions, game.monfaction);

    Unit *bosun = game.GetNewUnit(monfac);
    bosun->type = U_WMON;
    bosun->guard = GUARD_AVOID;
    bosun->SetFlag(FLAG_HOLDING, 1);
    bosun->SetFlag(FLAG_BEHIND, 1);
    bosun->items.SetNum(I_PIRATE_BOSUN, 1);
    bosun->MoveUnit(fleet);
    return bosun;
}

Unit *UnitTestHelper::create_pirate_unit(ARegion *region, int count) {
    Faction *monfac = GetFaction(game.factions, game.monfaction);
    Unit *u = game.GetNewUnit(monfac);
    u->type = U_WMON;
    u->items.SetNum(I_PIRATES, count);
    u->MoveUnit(region->GetDummy());
    return u;
}

void UnitTestHelper::run_annihilation() {
    game.RunAnnihilateOrders();
}

void UnitTestHelper::transport_phase(TransportOrder::TransportPhase phase) {
    game.RunTransportPhase(phase);
}

void UnitTestHelper::collect_transported_goods() {
    game.CollectInterQMTransportItems();
}

void UnitTestHelper::run_month_orders() {
    // This will run all month long orders, which includes study, production, build, etc.
    game.RunMonthOrders();
}

void UnitTestHelper::run_buy_orders() {
    game.RunBuyOrders();
}

void UnitTestHelper::run_sell_orders() {
    game.RunSellOrders();
}

void UnitTestHelper::run_productions() {
    // This will run the production phase for all regions in the game.
    for (auto &region : game.regions) {
        game.RunProduceOrders(region); // This will run the produce orders for each region.
    }
}

void UnitTestHelper::activate_spell(int spell, SpellTestHelper helper) {
    // This is a bit of a hack, but it's the easiest way to get the game object to run the spell, especially since
    // C++ doesn't have actual introspection/reflection and the spell executors take different arguments.   The intent
    // is that you add the spell you want to test here as you need it by adding a case statement to call the appropriate
    // Run<Spell> function based on the skill associated with the spell.  This assumes that orders for the unit have
    // already been set up so that the unit is ready to cast the spell.
    switch(spell) {
        case S_CREATE_PHANTASMAL_BEASTS:
            game.RunPhanBeasts(helper.region, helper.unit);
            break;
        case S_TELEPORTATION:
            game.RunTeleport(helper.region, helper.object, helper.unit);
            break;
        case S_TRANSMUTATION:
            game.RunTransmutation(helper.region, helper.unit);
            break;
        case S_CALL_PIRATES:
            game.RunCallPirates(helper.region, helper.unit);
            break;
    }
}

void UnitTestHelper::enable(Type type, int id, bool enable) {
    switch(type) {
        case SKILL:
            if (enable) game.EnableSkill(id);
            else game.DisableSkill(id);
            break;
        case ITEM:
            if (enable) game.EnableItem(id);
            else game.DisableItem(id);
            break;
        case OBJECT:
            if (enable) game.EnableObject(id);
            else game.DisableObject(id);
            break;
        default:
            break;
    }
}

void UnitTestHelper::maintain_units() {
    game.AssessMaintenance();
}

void UnitTestHelper::set_ruleset_specific_data(const json &data) {
    game.rulesetSpecificData = data;
}

int UnitTestHelper::calculate_days_for_level(int level) {
    if (level <= 0 || level > 5) return 0;

    // Use the game's built-in function to calculate days needed for a level
    return GetDaysByLevel(level);
}

void UnitTestHelper::set_prerequisites(Unit *unit, int skill, int level) {
    if (!unit || level <= 0 || level > 5) return;

    // Get prerequisites for this skill
    const SkillType &sk = SkillDefs[skill];

    // For each prerequisite, ensure it's at least at the same level as the final skill
    for (int i = 0; i < 3; i++) {  // SkillDefs[skill].depends has 3 elements as per definition
        if (sk.depends[i].skill == NULL) break;  // No more prerequisites

        // Get the skill ID for the prerequisite
        int prereq_skill = lookup_skill(sk.depends[i].skill);
        if (prereq_skill == -1) continue;  // Invalid skill

        int prereq_level = std::max(level, sk.depends[i].level);

        // Recursively set this prerequisite (which will handle its own prerequisites)
        if (prereq_level > 0) {
            set_skill_level(unit, prereq_skill, prereq_level);
        }
    }
}

void UnitTestHelper::set_skill_level(Unit *unit, int skill, int level) {
    if (!unit || level <= 0 || level > 5) return;

    // First, make sure all prerequisites are met
    set_prerequisites(unit, skill, level);

    // Calculate days required for the given level
    int days_per_man = GetDaysByLevel(level);

    // Get the number of men in the unit
    int men = unit->GetMen();

    // Skip if no men in the unit
    if (men <= 0) return;

    // Total days = days per man * number of men
    int total_days = days_per_man * men;

    // For unit tests, directly set the skills to the requested value
    unit->skills.SetDays(skill, total_days);

    // Double-check that the skill was set correctly and add more days if needed
    if (unit->GetRealSkill(skill) < level) {
        unit->skills.SetDays(skill, total_days + men);
    }
}
