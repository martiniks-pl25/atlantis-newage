#pragma once
#ifndef GAME_CLASS
#define GAME_CLASS

class Game;

#include "aregion.h"
#include "faction.h"
#include "production.h"
#include "object.h"
#include "events.h"
#include "rng.hpp"
#include "indenter.hpp"
#include "string_parser.hpp"
#include "ruleset_config.h"

#include "external/nlohmann/json.hpp"
using json = nlohmann::json;

#include "dungeon.h"

#include <map>
#include <set>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>
#include <iosfwd>

#define CURRENT_ATL_VER MAKE_ATL_VER(5, 2, 13) // 5.2.13: persisted delivery history and objectives
inline constexpr ATL_VER REGION_HISTORY_SAVE_VERSION = MAKE_ATL_VER(5, 2, 13);
inline constexpr int MAX_DELIVERY_OFFER_HISTORY = 6;
#define JSON_REPORT_VERSION MAKE_ATL_VER(1, 6, 0) // 1.6.0: item and amount on visible delivery bounties

// Object number namespaces: buildings use 1..(FLEET_NUM_START-1), fleets use FLEET_NUM_START+.
// TODO: raise to 200 on next server restart (update shipseq init and BUILD scan limit together).
constexpr int FLEET_NUM_START = 100;

class orders_check
{
public:
    orders_check(std::ostream& f) : check_file(f), numshows(0), numerrors(0) { check_file << indent::clear; }

    std::ostream& check_file;
    Unit dummyUnit;
    Faction dummyFaction;
    Order dummyOrder;
    int numshows;
    int numerrors;

    void error(const std::string& err);
};

/**
 * @brief How a monster spends building damage in a region.
 *
 * Shared by every monster building raid so all of them pick targets through the one
 * filter in raid_targets(). An empty building enters the pick array emptyWeight
 * times, an occupied one occupiedWeight times; a weight of 0 leaves it out. A hit on
 * an occupied building lands with occupiedHitChance percent (see raid_lands()).
 */
struct RaidProfile {
    int emptyWeight;
    int occupiedWeight;
    int damagePerHit;
    int occupiedHitChance;
};

std::map<Object *, int> raid_snapshot(ARegion *r);
std::vector<Object *> raid_targets(ARegion *r, const std::map<Object *, int>& initialIncomplete,
                                   const RaidProfile& profile);
bool raid_lands(Object *target, const RaidProfile& profile);
void raid_hit(Object *target, const RaidProfile& profile);

/// The main game class
/** Currently this doc is here to switch on the class so that
I can see what the Item.cpp docs look like.
*/
class Game
{
    friend class Faction;
    // Rather than making all of the functions & variables public, we can allow this special class to access them.
    // This class won't be defined except in the unit test code, though it could be used in other places if there
    // were a good reason to do so.
    friend class UnitTestHelper;

public:
    Game();
    ~Game();

    int NewGame();
    int OpenGame();
    void DummyGame();

    // Valid world id = URL-safe slug: 1-32 chars of [a-z0-9_-]. Must match the
    // portal world slug (used in URLs, report filenames, JWT).
    static bool is_valid_world_id(const std::string &id);
    void InitMinimal(); // Minimal initialization for battle tests
    int SimulateBattle(const std::string& inputFile);

    void DefaultWorkOrder();

    int RunGame();
    int EditGame(int *pSaveGame);
    int SaveGame();
    int WritePlayers();
    bool ReadPlayers();
    bool ReadPlayersLine(parser::token& token, parser::string_parser& parser, Faction *fac, bool new_player);

    int view_map(const std::string& typestr,const std::string& mapfile);
    // LLS
    void UnitFactionMap();
    int generate_rules(const std::string& rules, const std::string& css, const std::string& intro,
        const std::string& world_name = "");
    std::string FactionTypeDescription(Faction &fac);
    int do_orders_check(const std::string& strOrders, const std::string& strCheck);

    Faction *AddFaction(int noleader = 0, ARegion *pStart = nullptr);

    //
    // Give this particular game a chance to set up the faction. This is in
    // extra.cpp.
    //
    int SetupFaction(Faction *fac);

    void ViewFactions();

    //
    // Get a new unit, with its number assigned.
    //
    Unit *GetNewUnit(Faction *fac, int an = 0);

    //
    // Setup the array of units.
    //
    void SetupUnitSeq();
    void SetupUnitNums();

    //
    // Get a unit by its number.
    //
    Unit *GetUnit(int num);

    // Handle special gm unit modification functions
    Unit *parse_gm_unit(std::string tag, Faction *fac);

    int TurnNumber();

    // JLT
    // Functions to allow enabling/disabling parts of the data tables
    void ModifyTablesPerRuleset(void);

    void RecordFact(FactBase *fact);
    void WriteWorldEvents();

private:
    // Build the gazette "regalia" block: crowns held per faction and declared
    // capitals (Trident victory summary). Crowns reuse CountItem(); capitals
    // resolve Faction::capital_region. Returns {"crowns":[...],"capitals":[...]}.
    json BuildRegaliaJson();

    // Build the gazette "dungeons" block: every dungeon still alive at the end of
    // the turn, as [{ "type", "region", "state": "open" | "closing" }]. Pirate
    // hideouts are left out: they are private treasure-map finds and the gazette
    // never announces them.
    json BuildDungeonsJson();

    // Build the gazette "pirates" block: one record per elite pirate captain (the
    // sightings set) plus any captain a HUNT_PIRATE / GLOBAL_BOSS_HUNT quest
    // targets, as [{ "captain", "captain_num", "ship", "ship_num", "terrain",
    // "region", "near", "bounty" }]. Bounty captains sort first, then by captain
    // name. Never carries coordinates — the portal merges these into its
    // "Wanted at Sea" list and coordinates are forbidden by design.
    json BuildPiratesJson();

    // Trident coronation victory check (engine-side so it is unit-testable, unlike
    // the ruleset-stubbed CheckVictory). Gated on rulesetSpecificData victory_type
    // == "coronation"; advances/resets each faction's Faction::coronation counter
    // and returns the winning faction (counter >= coronation_turns) or nullptr.
    Faction *check_coronation();

    //
    // Game editing functions.
    //
    ARegion *EditGameFindRegion();
    void EditGameFindUnit();
    void EditGameCreateUnit();
    void EditGameRegion(ARegion *pReg);
    void EditGameRegionObjects(ARegion *pReg);
    void EditGameRegionTerrain(ARegion *pReg);
    void EditGameRegionMarkets(ARegion *pReg);
    void EditGameUnit(Unit *pUnit);
    void EditGameUnitItems(Unit *pUnit);
    void EditGameUnitSkills(Unit *pUnit);
    void EditGameUnitMove(Unit *pUnit);
    void EditGameUnitDetails(Unit *pUnit);

    void PreProcessTurn();
    void ReadOrders();
    void RunOrders();
    void ClearOrders(Faction *);
    void MakeFactionReportLists();
    void CountAllSpecialists();

    void WriteReport();

    void DeleteDeadFactions();

    //
    // Standard creation functions.
    //
    void CreateCityMons();
    void CreateWMons();
    void CreateLMons();
    void CreateVMons();
    Unit *MakeManUnit(Faction *, int, int, int, int, int, int);

    //
    // Game-specific creation functions (see world.cpp).
    //
    void CreateWorld();
    void CreateNPCFactions();
    void CreateCityMon(ARegion *pReg, int percent, int needmage);
    void CreateGuardMelee(ARegion *pReg, int percent);
    void CreateGuardRanged(ARegion *pReg, int percent);
    void CreateGuardMageESHI(ARegion *pReg);
    void CreateGuardMageFSHI(ARegion *pReg);
    void CreateGuardMageFIRE(ARegion *pReg);
    void CreateGuardCommander(ARegion *pReg);
    void CreateMayor(ARegion *pReg, Object *target = nullptr);
    int MakeWMon(ARegion *pReg);
    void MakeLMon(Object *pObj);
    int MakePirateFleet(ARegion *pReg, const SpawnRules& rules = ruleset_config().pirates.spawn);
    void MakePirateLair(Object *pObj, const SpawnRules& rules = ruleset_config().pirates.spawn);
    // The pirates of a pirate lair fight as one crew (GUARD_NONE).
    // RallyPirateLairs() applies it to every lair, once per turn from PreProcessTurn().
    void RallyPirateLair(Object *lair);
    void RallyPirateLairs();

    // Generation-time tuning report; see GENERATION_TUNING_STATS.
    void MonsterStatistics();

    void WriteSurfaceMap(std::ostream& f, ARegionArray *pArr, int type);
    void WriteUnderworldMap(std::ostream& f, ARegionArray *pArr, int type);
    char GetRChar(ARegion *r);
    std::string GetXtraMap(ARegion *, int type);

public:
    // LLS
    // Functions to do upgrades to the ruleset -- should be in extras.cpp
    bool upgrade_major_version(int current_version);
    bool upgrade_minor_version(int current_version);
    bool upgrade_patch_level(int current_version);

    /**
     * @brief Describes a single balance patch notification.
     *
     * When RULESET_VERSION patch is bumped, list affected skills and items here.
     * deliver_balance_patch() will re-send their descriptions to all factions
     * that already know them — so players see updated stats in the next report.
     *
     * How to use when making a balance change:
     *   1. Change the value in gamedata.cpp / rules.cpp
     *   2. Bump RULESET_VERSION patch in neworigins/rules.cpp (e.g. 8.1.0 → 8.1.1)
     *   3. Add entry to the patches array in upgrade_patch_level() in game.cpp:
     *        { <new_patch_number>, { S_SKILL, ... }, { I_ITEM, ... } }
     *
     * See docs/BALANCE_NOTIFICATION_SYSTEM.md for full details.
     */
    struct PatchNotification {
        int patch;
        std::vector<int> skills;
        std::vector<int> items;
    };
    void deliver_balance_patch(const PatchNotification& p);

    // JLT
    // Functions to allow enabling/disabling parts of the data tables
    void EnableSkill(int sk);  // Enabled a disabled skill
    void DisableSkill(int sk); // Prevents skill being studied or used
    void ModifySkillDependancy(int sk, int i, char const *dep, int lev);
    void ModifySkillFlags(int sk, int flags);
    void ModifySkillCost(int sk, int cost);
    void modify_skill_special(int sk, const std::string& special);
    void modify_skill_range(int sk, const std::string& range);

    void EnableItem(int it);  // Enables a disabled item
    void DisableItem(int it); // Prevents item being generated/produced
    void ModifyItemName(int it, char const *name, char const *names);
    void ModifyItemFlags(int it, int flags);
    void ModifyItemType(int it, int type);
    void ModifyItemWeight(int it, int weight);
    void ModifyItemBasePrice(int it, int price);
    void ModifyItemCapacities(int it, int walk, int ride, int fly, int swim);
    void ModifyItemSpeed(int it, int speed);
    void ModifyItemProductionBooster(int it, int item, int bonus);
    void ModifyItemHitch(int it, int item, int bonus);
    void ModifyItemProductionSkill(int it, char const *sk, int lev);
    void ModifyItemProductionOutput(int it, int months, int count);
    void ModifyItemProductionInput(int it, int i, int input, int amount);
    void ModifyItemMagicSkill(int it, char *sk, int lev);
    void ModifyItemMagicOutput(int it, int count);
    void ModifyItemMagicInput(int it, int i, int input, int amount);
    void ModifyItemEscape(int it, int escape, char const *skill, int val);

    void modify_race_skill_levels(const std::string& race, int special, int def);
    void modify_race_skills(const std::string& race, int i, const std::string& sk);

    void modify_monster_attack_level(const std::string& mon, int lev);
    void modify_monster_defense(const std::string& mon, int defenseType, int level);
    void modify_monster_attacks_and_hits(const std::string& mon, int num, int hits, int regen, int hitDamage);
    void modify_monster_skills(const std::string& mon, int tact, int stealth, int obs);
    void modify_monster_special(const std::string& mon, const std::string& special, int lev);
    void modify_monster_spoils(const std::string& mon, int silver, int spoilType);
    void modify_monster_threat(const std::string& mon, int num, int hostileChance);

    void modify_weapon_skills(const std::string& weap, const std::string& baseSkill, const std::string& orSkill);
    void modify_weapon_flags(const std::string& weap, int flags);
    void modify_weapon_attack(const std::string& weap, int wclass, int attackType, int numAtt, int hitDamage);
    void modify_weapon_bonuses(const std::string& weap, int attack, int defense, int vsMount);
    void modify_weapon_bonus_malus(
        const std::string& weap, int index, const std::string& weaponAbbr, int attackModifer, int defenseModifer
    );

    void modify_armor_flags(const std::string& armor, int flags);
    void modify_armor_save_from(const std::string& armor, int from);
    void modify_armor_save_value(const std::string& armor, int wclass, int val);

    void modify_mount_skill(const std::string& mount, const std::string& skill);
    void modify_mount_bonuses(const std::string& mount, int min, int max, int hampered);
    void modify_mount_special(const std::string& mount, const std::string& special, int level);

    void EnableObject(int ob);  // Enables a disabled object
    void DisableObject(int ob); // Prevents object being built
    void ModifyObjectFlags(int ob, int flags);
    void ModifyObjectDecay(int ob, int maxMaint, int maxMonthDecay, int mFact);
    void ModifyObjectProduction(int ob, int it);
    void ModifyObjectMonster(int ob, int monster);
    void ModifyObjectConstruction(int ob, int it, int num, char const *sk, int lev);
    void ModifyObjectManpower(int ob, int prot, int cap, int sail, int mages);
    void ModifyObjectDefence(int ob, int co, int en, int sp, int we, int ri, int ra);
    void ModifyObjectName(int ob, char const *name);

    void ClearTerrainRaces(int t);
    void ModifyTerrainRace(int t, int i, int r);
    void ModifyTerrainCoastRace(int t, int i, int r);
    void ClearTerrainItems(int t);
    void ModifyTerrainItems(int t, int i, int p, int c, int a);
    void ModifyTerrainWMons(int t, int freq, int smon, int bigmon, int hum);
    void ModifyTerrainLairChance(int t, int chance);
    void ModifyTerrainLair(int t, int i, int lair);
    void ModifyTerrainEconomy(int t, int pop, int wages, int econ, int move);
    void ModifyTerrainFlags(int t, int flags);

    void modify_battle_item_flags(const std::string& item, int flags);
    void modify_battle_item_special(const std::string& item, const std::string& special, int level);

    void ModifySpecialTargetFlags(char const *special, int targetflags);
    void ModifySpecialTargetObjects(char const *special, int index, int obj);
    void ModifySpecialTargetItems(char const *special, int index, int item);
    void ModifySpecialTargetEffects(char const *special, int index, char const *effect);
    void ModifySpecialEffectFlags(char const *special, int effectflags);
    void ModifySpecialShields(char const *special, int index, int type);
    void ModifySpecialDefenseMods(char const *special, int index, int type, int val);
    void ModifySpecialDamage(char const *special, int index, int type, int min,
                             int val, int flags, int cls, char const *effect, int hitDamage);

    void ModifyEffectFlags(char const *effect, int flags);
    void ModifyEffectAttackMod(char const *effect, int val);
    void ModifyEffectDefenseMod(char const *effect, int index, int type, int val);
    void ModifyEffectCancelEffect(char const *effect, char *uneffect);

    void modify_range_flags(const std::string& range, int flags);
    void modify_range_class(const std::string& range, int rclass);
    void modify_range_multiplier(const std::string& range, int mult);
    void modify_range_level_penalty(const std::string& range, int pen);

    void ModifyAttribMod(char const *mod, int index, int flags, char const *ident,
                         int type, int val);
    void ModifyHealing(int level, int patients, int success);

    std::list<Faction *> factions;
    std::vector<Battle *> battles;
    int current_battle_phase = -1;   // -1 = before movement; else the movement phase a battle follows
    ARegionList regions;
    int factionseq;
    unsigned int unitseq;
    Unit **ppUnits;
    unsigned int maxppunits;
    int shipseq;
    int questseq;  // unique-id source for quests; serialised since engine 5.2.6
    std::string worldId = "none";  // stable per-world identifier; serialised since engine 5.2.9. "none" = unset
    int year;
    int month;


    // These hooks are meant to allow the game engine for a custom game to override some basic functions.
    // For our existing case, these are going to be used by the unit test framework to ensure a consistent
    // run (by overriding the seeding of the random number generator).  In general, there should be *very*
    // few of these hooks and they should exist for a very explicit purpose and be used with extreme care.

    // control the random number seed used for new game generation (by default it uses the existing
    // seedrandomrandom function) which uses the current time.
    std::function<void()> init_random_seed = static_cast<void(*)()>(&rng::seed_random);

    enum
    {
        GAME_STATUS_UNINIT,
        GAME_STATUS_NEW,
        GAME_STATUS_RUNNING,
        GAME_STATUS_FINISHED,
    };
    int gameStatus;

    int guardfaction;
    int monfaction;
    int doExtraInit;

    // Active dungeon instances; serialized in DUNGEONS section of game.dat.
    std::vector<DungeonInstance> activeDungeons;
    int nextDungeonId = 1;
    std::set<std::string> usedDungeonNames;

    // Nonempty rows hold up to six distinct item IDs, oldest offer first.
    std::map<int, std::vector<int>> delivery_offer_history;
    // (issuer region, item) closed by completion or expiry; never serialized.
    std::set<std::pair<int, int>> delivery_closed_this_turn;

    // Per-turn cache for the pirate map-chance ramp — computed once in
    // UpdateMapChanceRamp() (called from PreProcessTurn()), read by every battle
    // this turn via Game::RunBattle(). See docs/PIRATE_MAP_CHANCE_RAMP_PLAN.md.
    int cachedCrewMapChance = 10;
    int cachedTmapShare = 10;

    // Per-turn claim map for CAST CPIR: fleet owner → best (smallest) BFS distance claimed.
    // Populated and cleared inside RunCastOrders(). Ensures "closest apprentice wins"
    // when multiple BWHI-users cast in the same turn.
    std::unordered_map<Unit *, int> whistle_claims;

    Events *events;

    // We need some way to track game specific data that can be used globally
    // (specifically added for testing of NO7 victory conditions, but generally
    // useful).  I use json here so that it can store arbitrary data in a structured way.
    json rulesetSpecificData;

    //
    // Parsing functions
    //
    void parse_error(orders_check *checker, Unit *unit, Faction *faction, const std::string &error);
    void overwrite_month_warning(std::string type, Unit *u, orders_check *checker);
    UnitId *parse_unit(parser::string_parser& parser);
    int parse_dir(const parser::token& token);

    void ParseOrders(int faction, std::istream& ordersFile, orders_check *checker);
    void ProcessOrder(int order, Unit *unit, parser::string_parser& parser, orders_check *checker, bool repeating);
    void ProcessMoveOrder(Unit *u, parser::string_parser& parser, orders_check *checker);
    void ProcessAdvanceOrder(Unit *u, parser::string_parser& parser, orders_check *checker);
    Unit *ProcessFormOrder(Unit *former, parser::string_parser& order, orders_check *checker, bool repeating);
    void ProcessAddressOrder(Unit *u, parser::string_parser& parser, orders_check *checker);
    void ProcessAvoidOrder(Unit *u, parser::string_parser& parser, orders_check *checker);
    void ProcessGuardOrder(Unit *u, parser::string_parser& parser, orders_check *checker);
    void ProcessNameOrder(Unit *u, parser::string_parser& parser, orders_check *checker);
    void ProcessDescribeOrder(Unit *u, parser::string_parser& parser, orders_check *checker);
    void ProcessBehindOrder(Unit *u, parser::string_parser& parser, orders_check *checker);
    void ProcessGiveOrder(int, Unit *u, parser::string_parser& parser, orders_check *checker);
    void ProcessWithdrawOrder(Unit *u, parser::string_parser& parser, orders_check *checker);
    void ProcessDeclareOrder(Faction *f, parser::string_parser& parser, orders_check *checker);
    void ProcessStudyOrder(Unit *u, parser::string_parser& parser, orders_check *checker);
    void ProcessTeachOrder(Unit *u, parser::string_parser& parser, orders_check *checker);
    void ProcessWorkOrder(Unit *u, int quiet, orders_check *checker);
    void ProcessProduceOrder(Unit *u, parser::string_parser& parser, orders_check *checker);
    void ProcessBuyOrder(Unit *u, parser::string_parser& parser, orders_check *checker, bool repeating);
    void ProcessSellOrder(Unit *u, parser::string_parser& parser, orders_check *checker, bool repeating);
    void ProcessAttackOrder(Unit *u, parser::string_parser& parser, orders_check *checker);
    void ProcessBuildOrder(Unit *u, parser::string_parser& parser, orders_check *checker);
    void ProcessCreateOrder(Unit *u, parser::string_parser& parser, orders_check *checker);
    // Helper functions for ProcessBuildOrder
    BuildOrder *ProcessBuildHelp(Unit *u, parser::string_parser& parser, orders_check *checker);
    BuildOrder *ProcessBuildObject(Unit *u, int object_type, orders_check *checker);
    BuildOrder *ProcessBuildShip(Unit *u, int object_type, orders_check *checker);
    BuildOrder *ProcessBuildStructure(Unit *u, int object_type, orders_check *checker);
    BuildOrder *ProcessContinuedBuild(Unit *u, orders_check *checker);
    //bool ProcessBuildComplete(Unit *u, BuildOrder *order, parser::token token, orders_check *checker);
    //void CheckBuildOrderConflicts(Unit *u, orders_check *checker);
    void ProcessSailOrder(Unit *u, parser::string_parser& parser, orders_check *checker);
    void ProcessEnterOrder(Unit *u, parser::string_parser& parser, orders_check *checker);
    void ProcessLeaveOrder(Unit *u, orders_check *checker);
    void ProcessPromoteOrder(Unit *u, parser::string_parser& parser, orders_check *checker);
    void ProcessEvictOrder(Unit *u, parser::string_parser& parser, orders_check *checker);
    void ProcessTaxOrder(Unit *u, orders_check *checker);
    void ProcessPillageOrder(Unit *, orders_check *checker);
    void ProcessConsumeOrder(Unit *u, parser::string_parser& parser, orders_check *checker);
    void ProcessRevealOrder(Unit *u, parser::string_parser& parser, orders_check *checker);
    void ProcessFindOrder(Unit *u, parser::string_parser& parser, orders_check *checker);
    void ProcessDestroyOrder(Unit *u, orders_check *checker);
    void ProcessQuitOrder(Unit *u, parser::string_parser& parser, orders_check *checker);
    void ProcessRestartOrder(Unit *u, parser::string_parser& parser, orders_check *checker);
    void ProcessAssassinateOrder(Unit *u, parser::string_parser& parser, orders_check *checker);
    void ProcessStealOrder(Unit *u, parser::string_parser& parser, orders_check *checker);
    void ProcessFactionOrder(Unit *u, parser::string_parser& parser, orders_check *checker);
    void ProcessClaimOrder(Unit *u, parser::string_parser& parser, orders_check *checker);
    void ProcessCombatOrder(Unit *u, parser::string_parser& parser, orders_check *checker);
    void ProcessPrepareOrder(Unit *u, parser::string_parser& parser, orders_check *checker);
    void ProcessWeaponOrder(Unit *u, parser::string_parser& parser, orders_check *checker);
    void ProcessArmorOrder(Unit *u, parser::string_parser& parser, orders_check *checker);
    void ProcessCastOrder(Unit *u, parser::string_parser& parser, orders_check *checker);
    void ProcessEntertainOrder(Unit *u, orders_check *checker);
    void ProcessForgetOrder(Unit *u, parser::string_parser& parser, orders_check *checker);
    void ProcessReshowOrder(Unit *u, parser::string_parser& parser, orders_check *checker);
    void ProcessHoldOrder(Unit *u, parser::string_parser& parser, orders_check *checker);
    void ProcessNoaidOrder(Unit *u, parser::string_parser& parser, orders_check *checker);
    void ProcessNocrossOrder(Unit *u, parser::string_parser& parser, orders_check *checker);
    void ProcessNospoilsOrder(Unit *u, parser::string_parser& parser, orders_check *checker);
    void ProcessSpoilsOrder(Unit *u, parser::string_parser& parser, orders_check *checker);
    void ProcessAutoTaxOrder(Unit *u, parser::string_parser& parser, orders_check *checker);
    void ProcessOptionOrder(Unit *u, parser::string_parser& parser, orders_check *checker);
    void ProcessPasswordOrder(Unit *u, parser::string_parser& parser, orders_check *checker);
    void ProcessExchangeOrder(Unit *u, parser::string_parser& parser, orders_check *checker);
    void ProcessIdleOrder(Unit *u, orders_check *checker);
    void ProcessTransportOrder(Unit *u, parser::string_parser& parser, orders_check *checker);
    void ProcessShareOrder(Unit *u, parser::string_parser& parser, orders_check *checker);
    std::string ProcessTurnOrder(Unit *u, std::istream& f, orders_check *checker, bool repeating);
    void ProcessJoinOrder(Unit *u, parser::string_parser& parser, orders_check *checker);
    void ProcessAnnihilateOrder(Unit *u, parser::string_parser& parser, orders_check *checker);
    void ProcessSacrificeOrder(Unit *u, parser::string_parser& parser, orders_check *checker);
    void ProcessQuestOrder(Unit *u, parser::string_parser& parser, orders_check *checker);
    std::optional<DeliverRequest> ParseDeliveryOrder(
        Unit *u, parser::string_parser& parser, orders_check *checker, bool repeating);
    void ProcessExploreOrder(Unit *u, parser::string_parser& parser, orders_check *checker);
    void ProcessCapitalOrder(Unit *u, orders_check *checker);

    void RemoveInactiveFactions();

    //
    // Game running functions
    //

    //
    // This can be called by parse functions
    //
    int CountMages(Faction *);
    int CountApprentices(Faction *);
    int CountQuarterMasters(Faction *);
    int CountTacticians(Faction *);

    void FindDeadFactions();
    void DeleteEmptyUnits();
    void DeleteEmptyInRegion(ARegion *);
    void EmptyHell();
    void DoGuard1Orders();
    void DoGiveOrders();
    void DoWithdrawOrders();

    void write_times_article(std::string article);
    std::string GenerateWantedSection();
    std::vector<std::pair<int,std::string>> CollectWanted();

    void DoExchangeOrders();
    void DoExchangeOrder(ARegion *, Unit *, ExchangeOrder *);

    //
    // Faction limit functions.
    //
    // The first 4 are game specific and can be found in extra.cpp. They
    // may return -1 to indicate no limit.
    //
    int AllowedMages(Faction *pFac);
    int AllowedApprentices(Faction *pFact);
    int AllowedQuarterMasters(Faction *pFact);
    int AllowedTacticians(Faction *pFact);
    int AllowedTaxes(Faction *pFac);
    int AllowedTrades(Faction *pFac);
    int AllowedMartial(Faction *pFac);
    bool ActivityCheck(ARegion *pReg, Faction *pFac, FactionActivity activity);

    //
    // The DoGiveOrder returns 0 normally, or 1 if no more GIVE orders
    // should be allowed
    //
    int DoGiveOrder(ARegion *, Unit *, GiveOrder *);
    //
    // The DoWithdrawOrder returns 0 normally, or 1 if no more WITHDRAW
    // orders should be allowed
    //
    int DoWithdrawOrder(ARegion *, Unit *, WithdrawOrder *);

    //
    // These are game specific, and can be found in extra.cpp
    //
    void CheckUnitMaintenance(int consume);
    void CheckFactionMaintenance(int consume);
    void CheckAllyMaintenance();

    // Similar to the above, but for minimum food requirements
    void CheckUnitHunger();
    void CheckFactionHunger();
    void CheckAllyHunger();

    void CheckUnitMaintenanceItem(int item, int value, int consume);
    void CheckFactionMaintenanceItem(int item, int value, int consume);
    void CheckAllyMaintenanceItem(int item, int value);

    // Hunger again
    void CheckUnitHungerItem(int item, int value);
    void CheckFactionHungerItem(int item, int value);
    void CheckAllyHungerItem(int item, int value);

    void AssessMaintenance();

    void GrowWMons(int);
    void GrowLMons(int);
    void GrowVMons();
    void PostProcessUnit(ARegion *, Unit *);
    void MidProcessUnit(ARegion *, Unit *);

    //
    // Mid and PostProcessUnitExtra can be used to provide game-specific
    // unit processing at the approrpriate times.
    //
    void MidProcessUnitExtra(ARegion *, Unit *);
    void MidProcessTurn();
    void PostProcessUnitExtra(ARegion *, Unit *);
    void PostProcessTurn();
    void AutoNameBuildings();
    void AutoNameSoloUnits();
    void ResetCityMarketsExceptTrade(); // TEMPORARY — remove after one server turn
    void AssignTradeMarketsRoundRobin();
    void DoTowerObservation();
    /// LOCAL quests removed by one ExpireLocalQuests() sweep, by reason.
    struct LocalQuestSweep {
        int expired  = 0; ///< TTL ran out
        int orphaned = 0; ///< issuing mayor is gone
    };
    void UpdateQuestAwareness();
    LocalQuestSweep ExpireLocalQuests();
    // One aggregate [quest] line per turn: new quests by subtype, the sweep
    // counts, and the active LOCAL total. Call after the starter pass.
    void LogLocalQuestSummary(const LocalQuestSweep& sweep, int turn) const;
    // Fills one mayor's board with the targets he is the closest proposer for.
    // Kept for tests and tools: no handoff of targets he cannot post.
    void GenerateLocalQuestsForMayor(ARegion *city, Unit *mayor);
    // Fills the ordinary board of every invested mayor in a completed Town Hall.
    // The mayors are gathered first so a target contested by overlapping domains
    // goes to the closest eligible mayor, with deterministic tie-breaking; a
    // target its owner leaves unposted is offered to the next eligible proposer
    // in the same turn.
    void GenerateLocalQuestsForAllMayors();
    void GenerateTownHallQuestForMayor(ARegion *city, Unit *mayor);
    std::set<int> ComputeMayorDomain(ARegion *city);
    void ProcessDungeons();       // dungeon.cpp — see docs/DUNGEON_SYSTEM_DESIGN.md
    // Index into activeDungeons whose room_nums contains region_num, or -1 if
    // the region belongs to no active dungeon instance. Used by
    // GetRegionInRange() (spells.cpp) to stop level-crossing spells from
    // hopping between two DIFFERENT dungeons that happen to sit on adjacent
    // cells of the shared LEVEL_DUNGEON grid — the range check is plain
    // coordinate distance and knows nothing about instance boundaries.
    int find_dungeon_instance_for_region(int region_num);
    bool is_pirate_hideout_room(const ARegion *region);
    // battle.cpp — see docs/PIRATE_MAP_CHANCE_RAMP_PLAN.md
    void UpdateMapChanceRamp(const MapDropRules& rules = ruleset_config().pirates.map_drop);
    void try_spawn_dungeon();
    ARegion* find_entrance_spot();
    bool region_has_dungeon_exit(const ARegion *r);
    void generate_dungeon_cell(DungeonInstance &d);
    void populate_dungeon(const DungeonInstance &d);
    ARegion* find_pirate_hideout_spot(ARegion* origin);
    bool spawn_pirate_hideout(ARegion* origin, Unit* u);
    void ensure_dungeon_names();
    bool read_dungeons(std::istream &f, bool require_naming);
    void write_dungeons(std::ostream &f);

    // Versioned REGION_HISTORY trailer after the complete dungeon section.
    bool read_region_history(std::istream& f, ATL_VER engine_version);
    bool write_region_history(std::ostream& f);

    // Processing regions grow after production phase
    void ProcessEconomics();

    // Migration effects for alternate player-driven economy
    void ProcessMigration();

    // Run setup and equilibration turns (econ-only) at start
    void DevelopTowns();
    void Equilibrate();

    // Handle escaped monster check
    void MonsterCheck(ARegion *r, Unit *u);

    // Pirates raid empty production buildings and roads in non-ocean regions
    void PirateRaidBuildings(ARegion *r, Unit *u);
    // A behemoth tramples production buildings and roads; its damage budget grows with maturity
    void BehemothTrampleBuildings(ARegion *r, Unit *u);
    // Pirates recruit new crew when docked on land (before movement phase)
    void PirateRecruitLandCrew(const RecruitRules& rules = ruleset_config().pirates.recruit);

    // Pirate activity context collected during turn processing for AI gazette content.
    // Elite = named ships with a captain (I_PIRATE_CAPTAIN).
    // Populated by PirateRaidBuildings() and PirateRecruitLandCrew().
    // Consumed (and cleared) by WriteWorldEvents() → serialized as "pirate_context" in times.json.
    std::vector<std::string> pirate_context_elite;
    std::vector<std::string> pirate_context_regular;
    // Building raids by monsters other than pirates (the behemoth trample), for the
    // gazette. Consumed (and cleared) by WriteWorldEvents() -> "monster_raid_context".
    std::vector<std::string> monster_raid_context;
    // Pirates seize empty ships docked in the same non-ocean region
    void PirateSeizeEmptyShips(const SeizeRules& rules = ruleset_config().pirates.seize);
    // Pirates mature into officers (bosun, captain) and captainless fleets that
    // meet in one region merge under a newly promoted captain. Runs once per turn
    // before EnsureElitePirateQuests(). See docs/PIRATE_PROMOTION_AND_ELITE_AI_DESIGN.md.
    void PromotePirateFleets(const PromotionRules& rules = ruleset_config().pirates.promotion);
    // One world scan: the sea/lake hex count and the living pirate captains, total
    // and deep. Shared by the promotion ceiling and the born-elite spawn gate.
    void CountPirateCaptains(int& water_hexes, int& total, int& deep);
    // Create a HUNT_PIRATE quest for the given captain (unconditional).
    void TryCreatePirateHuntQuest(Unit *cap);
    // Each turn: fill open HUNT_PIRATE quest slots from uncovered captains (unconditional).
    void EnsureElitePirateQuests();

    //
    // CheckVictory is used to see if the game is over.
    //
    Faction *CheckVictory();

    void EndGame(Faction *pVictor);

    void RunBuyOrders();
    void RunDeliverOrders();
    void DoBuy(ARegion *, Market *);
    int GetBuyAmount(ARegion *, Market *);
    void RunSellOrders();
    void DoSell(ARegion *, Market *);
    int GetSellAmount(ARegion *, Market *);
    void DoAttackOrders();
    void CheckWMonAttack(ARegion *, Unit *);
    Unit *GetWMonTar(ARegion *, int, Unit *);
    int CountWMonTars(ARegion *, Unit *);
    void AttemptAttack(ARegion *, Unit *, Unit *, int, int = 0, int trigger = 0);
    void DoAutoAttacks();
    void DoAdvanceAttack(ARegion *, Unit *);
    void DoAutoAttack(ARegion *, Unit *);
    void DoMovementAttacks(std::list<Location *>& locs);
    void DoMovementAttack(ARegion *, Unit *);
    void DoAutoAttackOn(ARegion *, Unit *);
    void RemoveEmptyObjects();
    void RunEnterOrders(int);
    void Do1EnterOrder(ARegion *, Object *, Unit *);
    void Do1JoinOrder(ARegion *, Object *, Unit *);
    void RunPromoteOrders();
    void Do1PromoteOrder(Object *, Unit *);
    void Do1EvictOrder(Object *, Unit *);
    void RunPillageOrders();
    int CountPillagers(ARegion *);
    void ClearPillagers(ARegion *);
    void RunPillageRegion(ARegion *);
    void RunTaxOrders();
    void RunTaxRegion(ARegion *);
    int FortTaxBonus(Object *, Unit *);
    int CountTaxes(ARegion *);
    void RunFindOrders();
    void RunFindUnit(Unit *);
    void RunDestroyOrders();
    void Do1Destroy(ARegion *, Object *, Unit *);
    void RunQuitOrders();
    void RunForgetOrders();
    void Do1Quit(Faction *);
    void SinkUncrewedFleets();
    void DrownUnits();
    void RunStealthOrders();
    void RunTransportOrders();
    void RunTransportPhase(TransportOrder::TransportPhase phase);
    void RunAnnihilateOrders();
    void RunSacrificeOrders();
    void RunQuestOrders();   // redeem I_BOUNTY tokens at Town Halls
    void RunExploreOrders(ARegion *r); // process EXPLORE RMAP/TMAP in a region
    void CollectInterQMTransportItems();
    void CheckTransportOrders();
    std::list<Faction *>CanSeeSteal(ARegion *r, Unit *u);
    void Do1Steal(ARegion *, Object *, Unit *);
    void Do1Assassinate(ARegion *, Object *, Unit *);
    void Do1Annihilate(ARegion *reg);
    void AdjustCityMons(ARegion *pReg);
    void AdjustCityMon(ARegion *pReg, Unit *u);

    //
    // Month long orders
    //
    void RunMoveOrders();
    Location *DoAMoveOrder(Unit *, ARegion *, Object *);
    void DoMoveEnter(Unit *unit, ARegion *region);
    void RunMonthOrders();
    void RunStudyOrders(ARegion *);
    void Do1StudyOrder(Unit *, Object *);
    void RunTeachOrders();
    void Do1TeachOrder(ARegion *, Unit *);
    void RunProduceOrders(ARegion *);
    void RunIdleOrders(ARegion *);
    int consume_production_inputs(Unit *u, int item, int maxproduced);
    int ValidProd(Unit *, ARegion *, Production *);
    int FindAttemptedProd(ARegion *, Production *);
    void RunAProduction(ARegion *, Production *);
    void RunUnitProduce(ARegion *, Unit *);
    void Run1BuildOrder(ARegion *, Object *, Unit *);
    void Run1CreateOrder(ARegion *, Unit *);
    void RunBuildShipOrder(ARegion *, Object *, Unit *);
    void AddNewBuildings(ARegion *);
    void RunBuildHelpers(ARegion *);
    int ShipConstruction(ARegion *, Unit *, Unit *, int, int, int);
    void CreateShip(ARegion *, Unit *, int);
    void RunSailOrders();
    void RunMovementOrders();

    // Nexus entry: one allocation per movement phase, feeding the O_GATEWAY branch of
    // DoAMoveOrder. See docs/plans/2026-08-11-nexus-entry-allocation.md.
    struct NexusEntryResult {
        ARegion *dest = nullptr;
        int level = 0;          // rung that placed the unit, 1..9
        int own_terrain = -1;
        int town_type = -1;     // TOWN_VILLAGE / TOWN_TOWN / TOWN_CITY of the destination
        int others = 0;         // other player units sharing the hex once the batch is seated
    };
    void allocate_nexus_entry();
    std::map<int, NexusEntryResult> nexus_entry_results;   // keyed by Unit::num

    Location *Do1SailOrder(ARegion *, Object *, Unit *);
    void ClearCastEffects();
    void RunCastOrders();
    void RunACastOrder(ARegion *, Object *, Unit *);
    void RunTeleportOrders();

    //
    // include spells.h for spell function declarations
    //
#define GAME_SPELLS
#include "spells.h"
#undef GAME_SPELLS

    //
    // Battle function
    //
    int KillDead(Location *, Battle *, int, int);
    // trigger and the AttemptAttack one below carry a BattleTrigger value (battle.h). They
    // are typed int because game.h is included nearly everywhere and must not pull battle.h
    // into the whole build graph.
    int RunBattle(ARegion *, Unit *, Unit *, int = 0, int = 0, int trigger = 0);
    void GetSides(
        ARegion *r, std::set<Faction *>& afacs, std::set<Faction *>& dfacs, std::list<Location *>& atts,
        std::list<Location *>& defs, Unit *att, Unit *tar, int ass = 0, int adv = 0
    );
    int CanAttack(ARegion *r, std::set<Faction *>& afacs, Unit * u);
    void GetAFacs(
        ARegion *f, Unit *att, Unit *tar, std::set<Faction *>& dfacs,
        std::set<Faction *>& afacs, std::list<Location *> &atts
    );
    void GetDFacs(ARegion *r, Unit *t, std::set<Faction*>& facs);

    // For faction statistics
    void CountItems(size_t **citems);
    int CountItem(Faction *, int);
};

#endif
