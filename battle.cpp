#include "game.h"
#include "battle.h"
#include "army.h"
#include "gamedefs.h"
#include "gamedata.h"
#include "quests.h"
#include "items.h"
#include "strings_util.hpp"
#include "string_filters.hpp"

#include <algorithm>

using namespace std;

MapChanceRamp compute_map_chance_ramp(int turnNumber, int cap)
{
    if (cap <= 0) return { 10, 10 };  // dormant: pre-ramp baseline (crew 10%, TMAP share 10%)
    int clamped = (turnNumber < cap) ? turnNumber : cap;
    return { clamped, clamped };
}

int apply_hideout_supply_throttle(int tmapShare, int activeHideouts, int softCap, int floorShare)
{
    if (softCap <= 0) return tmapShare;
    double factor = 1.0 - (double)activeHideouts / (double)softCap;
    if (factor < 0.0) factor = 0.0;
    int throttled = (int)(tmapShare * factor);
    return (throttled < floorShare) ? floorShare : throttled;
}

int pirate_officer_chance(bool had_captain, bool had_bosun, bool had_admiral)
{
    return (had_captain ? 20 : 0) + (had_bosun ? 20 : 0) + (had_admiral ? 20 : 0);
}

/**
 * @brief Computes this turn's pirate map-drop odds once, before any battle.
 *
 * The mature crew's per-vessel map chance and the treasure-map share both ramp as
 * "turn N = N%", capped at chance_cap (0 leaves the ramp dormant at 10/10); the
 * TMAP share is then throttled by live hideouts against hideout_soft_cap_percent,
 * never below tmap_share_floor. Results are cached on Game for Army::Lose.
 *
 * @param rules Map-drop tuning (default: the ruleset's pirates.map_drop)
 * @see compute_map_chance_ramp(), apply_hideout_supply_throttle()
 */
void Game::UpdateMapChanceRamp(const MapDropRules& rules)
{
    const int cap                   = rules.chance_cap;
    const int floorShare            = rules.tmap_share_floor;
    const int hideoutSoftCapPercent = rules.hideout_soft_cap_percent;

    MapChanceRamp ramp = compute_map_chance_ramp(TurnNumber(), cap);

    int hideoutSoftCap = 0;
    if (hideoutSoftCapPercent > 0) {
        ARegionArray *da = regions.get_first_region_array_of_type(ARegionArray::LEVEL_DUNGEON);
        if (da) {
            int totalCells = dungeon_total_cells(da->x, da->y);
            hideoutSoftCap = std::max(1, totalCells * hideoutSoftCapPercent / 100);
        }
    }

    int activeHideouts = 0;
    if (hideoutSoftCap > 0) {
        for (const auto& d : activeDungeons)
            if (d.type == DungeonType::DUNGEON_PIRATE_HIDEOUT && d.state == DungeonSlotState::ACTIVE)
                activeHideouts++;
    }

    cachedCrewMapChance = ramp.crewChance;
    cachedTmapShare = apply_hideout_supply_throttle(ramp.tmapShare, activeHideouts, hideoutSoftCap, floorShare);
}

// Passed as the observation of a capture site whose BattleUnit is serialized as a bare
// {name, number} reference, so the faction is never disclosed. Lower than any stealth.
static constexpr int NO_FACTION_DISCLOSURE = -1;

// Mirrors Unit::battle_report() / Unit::get_name(): a unit's faction is disclosed only when
// the ruleset reports faction info at all, and the unit either reveals its faction outright
// or fails to out-stealth the opposing side's best observation. The same Battle is handed to
// every faction that witnessed the fight, so the structured fields must hide exactly what the
// prose hides. See docs/report-format/BATTLE_REPORT_DESIGN.md §3.4.
//
// @param observation best observation of the opposing side (dobs judges attackers, aobs
//                    defenders); NO_FACTION_DISCLOSURE to never disclose.
static bool battle_faction_visible(Unit* u, int observation) {
    if (!Globals->BATTLE_FACTION_INFO) return false;
    if (u->reveal == REVEAL_FACTION) return true;
    return observation > u->GetAttribute("stealth");
}

// Captures a Unit* as a BattleUnit reference (name/number/faction), mirroring
// Unit::build_json_descriptor(). Called during Run() while the unit is still alive.
// The faction is recorded only when the opposing side could identify it.
static void capture_battle_unit(Unit* u, BattleUnit& bu, int observation = NO_FACTION_DISCLOSURE) {
    if (!u) return;
    bu.name = (u->type == U_WMON) ? (u->GetMonsterDisplayName() | filter::strip_number)
                                  : (u->name | filter::strip_number);
    bu.number = u->num;
    if (u->faction && battle_faction_visible(u, observation)) {
        bu.faction_name = u->faction->name | filter::strip_number;
        bu.faction_number = u->faction->num;
        bu.faction_known = true;
    }
}

// Groups a round's death map ({(unitNum, race) -> count}) into per-item-type losses,
// mirroring FormatDeathBreakdown() but structured for the JSON report.
static void capture_losses(const std::map<std::pair<int, int>, int>& roundDeaths,
                           std::vector<BattleLoss>& out) {
    if (roundDeaths.empty()) return;
    std::map<int, std::map<int, int>> byRace;
    for (const auto& [key, cnt] : roundDeaths) byRace[key.second][key.first] += cnt;
    for (const auto& [race, unitCounts] : byRace) {
        BattleLoss loss;
        loss.tag = ItemDefs[race].abr;
        loss.name = ItemDefs[race].name;
        loss.plural = ItemDefs[race].names;
        for (const auto& [unum, c] : unitCounts) {
            loss.count += c;
            loss.units.push_back({ unum, c });
        }
        out.push_back(std::move(loss));
    }
}

void Battle::capture_unit(Unit* u, BattleUnit& bu) {
    capture_battle_unit(u, bu);
}

void Battle::push_total_casualty(Unit* leader) {
    BattleTotalCasualty tc;
    capture_battle_unit(leader, tc.army);
    total_casualties.push_back(std::move(tc));
}

// Captures a battle's spoils ItemList into structured BattleSpoil entries.
static void capture_spoils(ItemList& spoils, Battle& b) {
    for (const auto i : spoils) {
        if (!i) continue;
        BattleSpoil s;
        s.tag = ItemDefs[i->type].abr;
        s.name = ItemDefs[i->type].name;
        s.plural = ItemDefs[i->type].names;
        s.count = i->num;
        b.spoil_items.push_back(std::move(s));
    }
}

// Formats the per-round death breakdown for the "loses X" line.
// Groups deaths by item type, listing contributing units with ×count.
// Example: ": 5 centaur [CTAU] (unit 5×3, unit 7×2), 4 gnome [GNOM] (unit 6×4)"
// Returns empty string if no deaths.
static std::string FormatDeathBreakdown(const std::map<std::pair<int,int>, int>& roundDeaths) {
    if (roundDeaths.empty()) return "";

    // Group by itemType → { unitNum → count }
    std::map<int, std::map<int, int>> byRace;
    for (const auto& [key, cnt] : roundDeaths)
        byRace[key.second][key.first] += cnt;

    std::string result = ": ";
    bool firstRace = true;
    for (const auto& [itemType, unitCounts] : byRace) {
        if (!firstRace) result += ", ";
        firstRace = false;

        int total = 0;
        for (const auto& [u, c] : unitCounts) total += c;

        const std::string& raceName = (total == 1)
            ? ItemDefs[itemType].name
            : ItemDefs[itemType].names;
        result += std::to_string(total) + " " + raceName
               + " [" + ItemDefs[itemType].abr + "]";

        result += " (";
        bool firstUnit = true;
        for (const auto& [unitNum, cnt] : unitCounts) {
            if (!firstUnit) result += ", ";
            firstUnit = false;
            result += "unit " + std::to_string(unitNum) + ": " + std::to_string(cnt);
        }
        result += ")";
    }
    return result;
}

enum class StatsCategory {
    ROUND,
    BATTLE
};

void WriteStats(Battle &battle, Army &army, StatsCategory category) {
    auto leaderName = army.leader->name;
    std::string header = leaderName + " army:";

    battle.AddLine(header);

    auto stats = category == StatsCategory::ROUND
        ? army.stats.roundStats
        : army.stats.battleStats;

    int statLines = 0;
    for (auto &uskv : stats) {
        UnitStat us = uskv.second;
        if (us.attackStats.empty()) {
            continue;
        }

        battle.AddLine("- " + us.unitName + ":");

        for (auto &att : us.attackStats) {
            std::string s = "  - ";

            if (att.weaponIndex != -1) {
                ItemType &weapon = ItemDefs[att.weaponIndex];
                s += std::string(weapon.name) + " [" + weapon.abr + "]";
            }
            else if (att.effect != "") {
                 s += att.effect;
            }
            else {
                 s += "without weapon";
            }

            s += " (";

            switch (att.weaponClass)  {
                case SLASHING: s += "slashing"; break;
                case PIERCING: s += "piercing"; break;
                case CRUSHING: s += "cruhsing"; break;
                case CLEAVING: s += "cleaving"; break;
                case ARMORPIERCING: s += "armor piercing"; break;
                case MAGIC_ENERGY: s += "magic"; break;
                case MAGIC_SPIRIT: s += "magic"; break;
                case MAGIC_WEATHER: s += "magic"; break;

                default: s += "unknown"; break;
            }

            switch (att.attackType) {
                case ATTACK_COMBAT: s += " melee"; break;
                case ATTACK_RIDING: s += " riding"; break;
                case ATTACK_RANGED: s += " ranged"; break;
                case ATTACK_ENERGY: s += " energy"; break;
                case ATTACK_SPIRIT: s += " spirit"; break;
                case ATTACK_WEATHER: s += " weather"; break;

                default: s += " unknown"; break;
            }

            s += " attack)";

            int succeeded = att.attacks - att.failed;
            int reachedTarget = succeeded - att.missed;

            s += ", attacked " + to_string(succeeded) + " of " + to_string(att.attacks) + " " + strings::plural(att.attacks, "time", "times");
            s += ", " + to_string(reachedTarget) + " successful " + strings::plural(reachedTarget, "attack", "attacks");
            s += ", " + to_string(att.blocked) + " blocked by armor";
            if (att.stunned > 0)
                s += ", " + to_string(att.stunned) + " " + strings::plural(att.stunned, "enemy", "enemies") + " stunned";
            s += ", " + to_string(att.hit) + " " + strings::plural(att.killed, "hit", "hits");
            s += ", " + to_string(att.damage) + " total damage";
            s += ", and killed " + to_string(att.killed)  + " " + strings::plural(att.killed, "enemy", "enemies") + ".";

            battle.AddLine(s);
        }

        statLines++;
    }

    if (statLines == 0) battle.AddLine("Army made no attacks.");
}

Battle::Battle() { }
Battle::~Battle() { }

// Checks if army A is overwhelmed by army B
bool IsArmyOverwhelmedBy(Army * a, Army * b) {
    if (!Globals->OVERWHELMING) return false;

    int aPower;
    int bPower;
    if (Globals->ARMY_ROUT == GameDefs::ARMY_ROUT_FIGURES) {
        aPower = Globals->OVERWHELMING * a->NumFront();
        bPower = b->NumFront();
    }
    else {
        aPower = Globals->OVERWHELMING * a->NumFrontHits();
        bPower = b->NumFrontHits();
    }

    return bPower > aPower;
}

void Battle::FreeRound(Army * att,Army * def, int ass)
{
    /* Write header */
    AddLine(att->leader->name + " gets a free round of attacks.");

    // Structured free round (JSON): number -1 marks it as a free round.
    BattleRound br;
    br.number = -1;
    rounds.push_back(std::move(br));

    /* Update both army's shields */
    att->shields.clear();
    UpdateShields(att);

    def->shields.clear();
    UpdateShields(def);

    //
    // Update the attacking armies round counter
    //
    att->round++;

    bool attOverwhelm = IsArmyOverwhelmedBy(def, att);
    if (attOverwhelm) {
        AddLine(def->leader->name + " is overwhelmed.");
        BattleEvent ev;
        capture_battle_unit(def->leader, ev.unit);
        ev.kind = "overwhelm";
        ev.text = def->leader->name + " is overwhelmed.";
        AddEvent(ev);
    }

    /* Run attacks until done */
    int alv = def->NumAlive();
    while (att->CanAttack() && def->NumAlive()) {
        int num = rng::get_random(att->CanAttack());
        int behind;
        Soldier * a = att->GetAttacker(num, behind);
        DoAttack(att->round, a, att, def, behind, ass, attOverwhelm, false);
    }
    AddLine("");

    /* Write losses */
    def->Regenerate(this);
    alv -= def->NumAlive();
    AddLine(def->leader->name + " loses " + std::to_string(alv)
        + FormatDeathBreakdown(def->roundDeaths) + ".");

    BattleCasualty cd;
    capture_battle_unit(def->leader, cd.army);
    cd.lost = alv;
    capture_losses(def->roundDeaths, cd.losses);
    rounds.back().casualties.push_back(std::move(cd));

    AddLine("");

    if (Globals->BATTLE_LOG_LEVEL == BattleLogLevel::VERBOSE) {
        AddLine("Free round statistics:");
        AddLine("");

        WriteStats(*this, *att, StatsCategory::ROUND);
        AddLine("");

        WriteStats(*this, *def, StatsCategory::ROUND);
        AddLine("");
    }

    att->Reset();
    att->stats.ClearRound();
    def->roundDeaths.clear();
    def->stats.ClearRound();
}

void Battle::DoAttack(int round, Soldier *a, Army *attackers, Army *def,
        int behind, int ass, bool canAttackBehind, bool canAttackFromBehind)
{
    // Stun: unit is stunned from a hammer blow absorbed by armor — skip this turn
    if (a->has_effect("stun")) {
        a->clear_effect("stun");
        return;
    }

    DoSpecialAttack(round, a, attackers, def, behind, canAttackBehind);
    if (!def->NumAlive()) return;

    if (!behind && (a->riding != -1)) {
        auto mount = find_mount(ItemDefs[a->riding].abr).value().get();
        if (mount.mountSpecial != NULL) {
            int i, num, tot = -1;
            auto spd = find_special(mount.mountSpecial ? mount.mountSpecial : "").value().get();
            for (i = 0; i < 4; i++) {
                int times = spd.damage[i].value;
                int hitDamage =  spd.damage[i].hitDamage;

                if (spd.effectflags & SpecialType::FX_USE_LEV) times *= mount.specialLev;
                int realtimes = spd.damage[i].minnum + rng::get_random(times) + rng::get_random(times);
                num = def->DoAnAttack(
                    this, mount.mountSpecial, realtimes, spd.damage[i].type, mount.specialLev, spd.damage[i].flags,
                    spd.damage[i].dclass, spd.damage[i].effect, 0, a, attackers, canAttackBehind, hitDamage
                );
                if (num != -1) {
                    if (tot == -1) tot = num;
                    else tot += num;
                }
            }
            // Accumulate mount special results for the round; zero hits are
            // silently dropped. FlushMountSpecials() prints one summary line per
            // unit after all attacks in the round are done.
            if (tot > 0) {
                std::string key = a->name + "|" + std::string(mount.mountSpecial);
                auto& acc = mountSpecialAccum[key];
                acc.unitName   = a->name;
                acc.spelldesc  = spd.spelldesc;
                acc.spelldesc2 = spd.spelldesc2;
                acc.spelltarget = spd.spelltarget;
                acc.total += tot;
                capture_unit(a->unit, acc.unit);
            }
        }
    }
    if (!def->NumAlive()) return;

    int numAttacks = a->attacks;
    if (a->attacks < 0) {
        // Rounds are 1-based: -N means one attack every N rounds. N == 1 must
        // fire in every round, which a `round % N == 1` test can never match.
        numAttacks = ((round - 1) % ( -1 * a->attacks ) == 0) ? 1 : 0;
    } else if (ass && (Globals->MAX_ASSASSIN_FREE_ATTACKS > 0) && (numAttacks > Globals->MAX_ASSASSIN_FREE_ATTACKS)) {
        numAttacks = Globals->MAX_ASSASSIN_FREE_ATTACKS;
    }

    for (int i = 0; i < numAttacks; i++) {
        auto weapon_def = (a->weapon != -1) ? find_weapon(ItemDefs[a->weapon].abr) : std::nullopt;

        if (behind && !canAttackFromBehind) {
            if (!weapon_def) break;
            if (!(weapon_def->get().flags & WeaponType::RANGED)) break;
        }

        int flags = 0;
        int attackType = ATTACK_COMBAT;
        int mountBonus = 0;
        int attackClass = SLASHING;
        int hitDamage = a->hitDamage;

        if (weapon_def) {
            flags = weapon_def->get().flags;
            attackType = weapon_def->get().attackType;
            mountBonus = weapon_def->get().mountBonus;
            attackClass = weapon_def->get().weapClass;
        }
        def->DoAnAttack(this, NULL, 1, attackType, a->askill, flags, attackClass,
                NULL, mountBonus, a, attackers, canAttackBehind, hitDamage);
        if (!def->NumAlive()) break;
    }

    a->clear_one_time_effects();
}

void Battle::NormalRound(int round,Army * a,Army * b)
{
    /* Write round header */
    AddLine("Round " + to_string(round) + ":");

    BattleRound br;
    br.number = round;

    if (a->tactics_bonus > b->tactics_bonus) {
        AddLine(a->leader->name + " tactics bonus " + std::to_string(a->tactics_bonus) + ".");
        br.has_tactics_bonus = true;
        br.tactics_bonus = a->tactics_bonus;
        capture_battle_unit(a->leader, br.tactics_army);
    }
    if (b->tactics_bonus > a->tactics_bonus) {
        AddLine(b->leader->name + " tactics bonus " + std::to_string(b->tactics_bonus) + ".");
        br.has_tactics_bonus = true;
        br.tactics_bonus = b->tactics_bonus;
        capture_battle_unit(b->leader, br.tactics_army);
    }
    rounds.push_back(std::move(br));

    /* Update both army's shields */
    UpdateShields(a);
    UpdateShields(b);

    /* Initialize variables */
    a->round++;
    b->round++;
    int aalive = a->NumAlive();
    int aialive = aalive;
    int balive = b->NumAlive();
    int bialive = balive;
    int aatt = a->CanAttack();
    int batt = b->CanAttack();

    bool aOverwhelm = IsArmyOverwhelmedBy(b, a);
    if (aOverwhelm) {
        AddLine(b->leader->name + " is overwhelmed.");
        BattleEvent ev;
        capture_battle_unit(b->leader, ev.unit);
        ev.kind = "overwhelm";
        ev.text = b->leader->name + " is overwhelmed.";
        AddEvent(ev);
    }

    bool bOverwhelm = IsArmyOverwhelmedBy(a, b);
    if (bOverwhelm) {
        AddLine(a->leader->name + " is overwhelmed.");
        BattleEvent ev;
        capture_battle_unit(a->leader, ev.unit);
        ev.kind = "overwhelm";
        ev.text = a->leader->name + " is overwhelmed.";
        AddEvent(ev);
    }

    /* Run attacks until done */
    while (aalive && balive && (aatt || batt))
    {
        int num = rng::get_random(aatt + batt);
        int behind;
        if (num >= aatt)
        {
            num -= aatt;

            Soldier * s = b->GetAttacker(num, behind);
            DoAttack(b->round, s, b, a, behind, 0, bOverwhelm, aOverwhelm);
        }
        else
        {
            Soldier * s = a->GetAttacker(num, behind);
            DoAttack(a->round, s, a, b, behind, 0, aOverwhelm, bOverwhelm);
            // ---
        }
        aalive = a->NumAlive();
        balive = b->NumAlive();
        aatt = a->CanAttack();
        batt = b->CanAttack();
    }
    FlushMountSpecials();
    AddLine("");

    /* Finish round */
    a->Regenerate(this);
    b->Regenerate(this);
    aialive -= aalive;
    AddLine(a->leader->name + " loses " + std::to_string(aialive)
        + FormatDeathBreakdown(a->roundDeaths) + ".");
    bialive -= balive;
    AddLine(b->leader->name + " loses " + std::to_string(bialive)
        + FormatDeathBreakdown(b->roundDeaths) + ".");

    // Structured per-round casualties (JSON report).
    BattleCasualty ca;
    capture_battle_unit(a->leader, ca.army);
    ca.lost = aialive;
    capture_losses(a->roundDeaths, ca.losses);
    rounds.back().casualties.push_back(std::move(ca));
    BattleCasualty cb;
    capture_battle_unit(b->leader, cb.army);
    cb.lost = bialive;
    capture_losses(b->roundDeaths, cb.losses);
    rounds.back().casualties.push_back(std::move(cb));

    AddLine("");

    if (Globals->BATTLE_LOG_LEVEL == BattleLogLevel::VERBOSE) {
        AddLine("Round " + std::to_string(round) + " statistics:");
        AddLine("");

        WriteStats(*this, *a, StatsCategory::ROUND);
        AddLine("");

        WriteStats(*this, *b, StatsCategory::ROUND);
        AddLine("");
    }

    a->Reset();
    a->stats.ClearRound();

    b->Reset();
    b->stats.ClearRound();
}

void Battle::GetSpoils(std::list<Location *>& losers, ItemList& spoils, int ass, Events *events)
{
    string quest_rewards;
    string quest_rewards_unaware;

    for(const auto l : losers) {
        Unit *u = l->unit;
        int numalive = u->GetSoldiers();
        int numdead = u->losses;
        if (!numalive) {
            int issuer_region = -1;
            int qnum = -1;
            int tokens = -1;
            if (quests.check_kill_target(u, spoils, &quest_rewards, &issuer_region, events,
                                         &qnum, &quest_rewards_unaware, &quest_global, &tokens)) {
                AddLine("Quest completed! " + quest_rewards);
                messages.push_back("Quest completed! " + quest_rewards);
                if (issuer_region != -1) quest_issuer_region = issuer_region;
                if (qnum != -1)          quest_num           = qnum;
                // The quest's own grant, not spoils.GetNum(I_BOUNTY): that pot also holds
                // looted tokens and earlier grants. A battle killing several bounty targets
                // reports the last one, so num/issuer_region/tokens/global stay consistent
                // with each other; every completion still gets its own messages[] line.
                quest_tokens = tokens;
                if (tokens > 0) quest_tokens_total += tokens;
                this->quest_rewards         = quest_rewards;
                this->quest_rewards_unaware = quest_rewards_unaware;
            }
        }
        for(auto it = u->items.begin(); it != u->items.end();) {
            Item *i = *it;
            // We are going to advance the iterator here so that even if the item under the current iterator
            // gets deleted by setting it's amount to 0, the iterator is still good.
            ++it;
            if (IsSoldier(i->type)) continue;
            // ignore incomplete ships
            if (ItemDefs[i->type].type & IT_SHIP) continue;
            // New rule:  Assassins with RINGS cannot get AMTS in spoils
            // This rule is only meaningful with Proportional AMTS usage
            // is enabled, otherwise it has no effect.
            if ((ass == 2) && (i->type == I_AMULETOFTS)) continue;
            float percent = (float)numdead/(float)(numalive + numdead);
            // incomplete ships:
            if (ItemDefs[i->type].type & IT_SHIP) {
                if (rng::get_random(100) < percent) {
                    u->items.SetNum(i->type, 0);
                    if (i->num < spoils.GetNum(i->type)) spoils.SetNum(i->type, i->num);
                }
            } else {
                int num = (int)(i->num * percent);
                int num2 = (num + rng::get_random(2))/2;
                if (ItemDefs[i->type].type & IT_ALWAYS_SPOIL) num2 = num;
                if (ItemDefs[i->type].type & IT_NEVER_SPOIL) num2 = 0;
                spoils.SetNum(i->type, spoils.GetNum(i->type) + num2);
                u->items.SetNum(i->type, i->num - num);
            }
        }
    }
}

/** @brief Builds the place published in the gazette, concealing treasure-map hideouts. */
static EventLocation public_combat_location(ARegion *region, bool secret_dungeon)
{
    if (!secret_dungeon) return EventLocation::Create(region);
    return {
        .x = -1, .y = -1, .z = -1, .terrainType = R_DUNGEON,
        .province = "the depths", .settlement = {}, .settlementType = -1, .landmarks = {}
    };
}

void AddBattleFact(
    Events* events,
    ARegion* region,
    Unit* attacker,
    Unit* defender,
    Army* attackerArmy,
    Army* defenderArmy,
    int outcome,
    bool secret_dungeon
) {
    if (!Globals->WORLD_EVENTS) return;

    auto fact = new BattleFact();

    fact->location = public_combat_location(region, secret_dungeon);

    if (region->level && region->level->levelType == ARegionArray::LEVEL_DUNGEON) {
        fact->in_dungeon = true;
        fact->dungeon_name = dungeon::phrase_name(fact->location.province);
    }

    fact->attacker.AssignUnit(attacker);
    fact->attacker.AssignArmy(attackerArmy);

    fact->defender.AssignUnit(defender);
    fact->defender.AssignArmy(defenderArmy);

    fact->outcome = outcome;

    std::unordered_set<Unit *> units;
    for (int i = 0; i < defenderArmy->count; i++) {
        auto soldier = defenderArmy->soldiers[i];
        units.emplace(soldier->unit);
    }

    int protect = 0;
    int fortType = -1;
    std::string name;

    for (auto *unit : units) {
        ObjectType& type = ObjectDefs[unit->object->type];
        if (type.flags & ObjectType::GROUP) {
            continue;
        }

        if (unit->object->IsFleet()) {
            continue;
        }

        if (protect >= type.protect) {
            continue;
        }

        protect = type.protect;
        fortType = unit->object->type;
        name = unit->object->name;
    }

    if (!secret_dungeon && !name.empty()) {
        fact->fortification = name;
        fact->fortificationType = fortType;
    }


    events->AddFact(fact);
}

void AddAssassinationFact(
    Events* events,
    ARegion* region,
    Unit* defender,
    Army* defenderArmy,
    int outcome,
    bool secret_dungeon
) {
    if (!Globals->WORLD_EVENTS) return;

    auto fact = new AssassinationFact();

    fact->location = public_combat_location(region, secret_dungeon);
    fact->in_dungeon = region->level && region->level->levelType == ARegionArray::LEVEL_DUNGEON;

    // fact->victim.AssignUnit(defender);
    // fact->victim.AssignArmy(defenderArmy);

    fact->outcome = outcome;

    events->AddFact(fact);
}

int Battle::Run(
    Events* events, ARegion *region, Unit *att, std::list<Location *>& atts,
    Unit *tar, std::list<Location *>& defs, int ass, bool secret_dungeon
)
{
    Army * armies[2];
    std::string temp;
    assassination = ASS_NONE;
    attacker = att->faction;

    armies[0] = new Army(att, atts, region->type, ass);
    armies[1] = new Army(tar, defs, region->type, ass);

    if (ass) {
        FreeRound(armies[0],armies[1], ass);
    } else {
        if (Globals->ADVANCED_TACTICS) {
            int tactics_bonus = 0;
            if (armies[0]->tac > armies[1]->tac) {
                tactics_bonus = armies[0]->tac - armies[1]->tac;
                if (tactics_bonus > 3) tactics_bonus = 3;
                armies[0]->tactics_bonus = tactics_bonus;
            }
            if (armies[1]->tac > armies[0]->tac) {
                tactics_bonus = armies[1]->tac - armies[0]->tac;
                if (tactics_bonus > 3) tactics_bonus = 3;
                armies[1]->tactics_bonus = tactics_bonus;
            }
        } else {
            if (armies[0]->tac > armies[1]->tac) FreeRound(armies[0],armies[1]);
            if (armies[1]->tac > armies[0]->tac) FreeRound(armies[1],armies[0]);
        }
    }

    int round = 1;
    while (!armies[0]->Broken() && !armies[1]->Broken() && round < 101) {
        armies[0]->stats.ClearRound();
        armies[1]->stats.ClearRound();

        NormalRound(round++,armies[0],armies[1]);
    }

    if ((armies[0]->Broken() && !armies[1]->Broken()) ||
        (!armies[0]->NumAlive() && armies[1]->NumAlive())) {
        if (ass) assassination = ASS_FAIL;

        outcome = BATTLE_LOST;
        capture_battle_unit(armies[0]->leader, defeat_unit);
        defeat_routed = armies[0]->NumAlive() > 0;

        if (armies[0]->NumAlive()) {
            AddLine(armies[0]->leader->name + " is routed!");
            FreeRound(armies[1],armies[0]);
        } else {
            AddLine(armies[0]->leader->name + " is destroyed!");
        }
        AddLine("");

        if (Globals->BATTLE_LOG_LEVEL >= BattleLogLevel::DETAILED) {
            AddLine("Battle statistics:");
            AddLine("");

            WriteStats(*this, *armies[0], StatsCategory::BATTLE);
            AddLine("");

            WriteStats(*this, *armies[1], StatsCategory::BATTLE);
            AddLine("");
        }

        if (!ass) {
            AddBattleFact(events, region, att, tar, armies[0], armies[1], BATTLE_LOST, secret_dungeon);
        }
        else {
            AddAssassinationFact(events, region, tar, armies[1], BATTLE_WON, secret_dungeon);
        }

        AddLine("Total Casualties:");
        ItemList spoils;
        armies[0]->Lose(this, spoils);
        GetSpoils(atts, spoils, ass, events);
        if (spoils.size()) {
            temp = "Spoils: " + spoils.report(2,0,1) + ".";
        } else {
            temp = "Spoils: none.";
        }

        capture_spoils(spoils, *this);
        armies[1]->Win(this, spoils);

        AddLine("");
        AddLine(temp);
        AddLine("");

        delete armies[0];
        delete armies[1];
        return BATTLE_LOST;
    }

    if ((armies[1]->Broken() && !armies[0]->Broken()) ||
        (!armies[1]->NumAlive() && armies[0]->NumAlive())) {
        if (ass) {
            assassination = ASS_SUCC;
            asstext = armies[1]->leader->name + " is assassinated in " + region->short_print() + "!";
        }

        outcome = BATTLE_WON;
        capture_battle_unit(armies[1]->leader, defeat_unit);
        defeat_routed = armies[1]->NumAlive() > 0;

        if (armies[1]->NumAlive()) {
            AddLine(armies[1]->leader->name + " is routed!");
            FreeRound(armies[0],armies[1]);
        } else {
            AddLine(armies[1]->leader->name + " is destroyed!");
        }
        AddLine("");

        if (Globals->BATTLE_LOG_LEVEL >= BattleLogLevel::DETAILED) {
            AddLine("Battle statistics:");
            AddLine("");

            WriteStats(*this, *armies[0], StatsCategory::BATTLE);
            AddLine("");

            WriteStats(*this, *armies[1], StatsCategory::BATTLE);
            AddLine("");
        }

        if (!ass) {
            AddBattleFact(events, region, att, tar, armies[0], armies[1], BATTLE_WON, secret_dungeon);
        }
        else {
            AddAssassinationFact(events, region, tar, armies[1], BATTLE_LOST, secret_dungeon);
        }

        AddLine("Total Casualties:");
        ItemList spoils;
        armies[1]->Lose(this, spoils);
        GetSpoils(defs, spoils, ass, events);
        if (spoils.size()) {
            temp = "Spoils: " + spoils.report(2,0,1) + ".";
        } else {
            temp = "Spoils: none.";
        }

        capture_spoils(spoils, *this);
        armies[0]->Win(this, spoils);
        AddLine("");
        AddLine(temp);
        AddLine("");

        delete armies[0];
        delete armies[1];
        return BATTLE_WON;
    }

    AddLine("The battle ends indecisively.");
    AddLine("");
    outcome = BATTLE_DRAW;

    if (Globals->BATTLE_LOG_LEVEL >= BattleLogLevel::DETAILED) {
        AddLine("Battle statistics:");
        AddLine("");

        WriteStats(*this, *armies[0], StatsCategory::BATTLE);
        AddLine("");

        WriteStats(*this, *armies[1], StatsCategory::BATTLE);
        AddLine("");
    }

    if (!ass) {
        AddBattleFact(events, region, att, tar, armies[0], armies[1], BATTLE_DRAW, secret_dungeon);
    }
    else {
        AddAssassinationFact(events, region, tar, armies[1], BATTLE_DRAW, secret_dungeon);
    }

    AddLine("Total Casualties:");

    armies[0]->Tie(this);
    armies[1]->Tie(this);
    temp = "Spoils: none.";
    AddLine("");
    AddLine(temp);
    AddLine("");

    delete armies[0];
    delete armies[1];
    return BATTLE_DRAW;
}

void Battle::WriteSides(
    ARegion * r, Unit * att, Unit * tar, std::list<Location *>& atts, std::list<Location *>& defs, int ass
)
{
    if (ass) AddLine(att->name + " attempts to assassinate " + tar->name + " in " + r->short_print() + "!");
    else AddLine(att->name + " attacks " + tar->name + " in " + r->short_print() + "!");
    AddLine("");

    // Structured opening data for the JSON report (units still alive here). The attacker /
    // defender pair is captured at the end of this function, once dobs and aobs are known.
    region_x = r->xloc;
    region_y = r->yloc;
    region_z = r->zloc;
    region_terrain = TerrainDefs[r->type].name;
    region_province = r->name;
    region_label = (r->level && !r->level->strName.empty()) ? r->level->strName : "surface";

    int dobs = 0;
    int aobs = 0;
    for(const auto d : defs) {
        int a = d->unit->GetAttribute("observation");
        if (a > dobs) dobs = a;
    }

    AddLine("Attackers:");
    for(const auto at : atts) {
        int a = at->unit->GetAttribute("observation");
        if (a > aobs) aobs = a;
        AddLine(at->unit->battle_report(dobs));
        BattleUnit bu;
        capture_battle_unit(at->unit, bu, dobs);
        bu.behind = at->unit->GetFlag(FLAG_BEHIND);
        attackers.push_back(bu);
    }

    AddLine("");
    AddLine("Defenders:");
    for(const auto de : defs) {
        AddLine(de->unit->battle_report(aobs));
        BattleUnit bu;
        capture_battle_unit(de->unit, bu, aobs);
        bu.behind = de->unit->GetFlag(FLAG_BEHIND);
        defenders.push_back(bu);
    }
    AddLine("");

    // Same disclosure gate as the roster lines above: dobs judges the attacker, aobs the
    // defender. Both observations are final only once the loops above have run.
    capture_battle_unit(att, attacker_unit, dobs);
    capture_battle_unit(tar, defender_unit, aobs);
}

// Emits a BattleUnit as a full reference (name, number, faction, behind). The faction key is
// absent when the opposing side could not identify it, mirroring the prose roster line.
static void battle_unit_full_json(const BattleUnit& bu, json& j) {
    j["name"] = bu.name;
    j["number"] = bu.number;
    if (bu.faction_known) j["faction"] = { { "name", bu.faction_name }, { "number", bu.faction_number } };
    if (bu.behind) j["behind"] = true;
}

// Emits a BattleUnit as a bare reference (name, number only).
static void battle_unit_ref_json(const BattleUnit& bu, json& j) {
    j["name"] = bu.name;
    j["number"] = bu.number;
}

void Battle::build_json_report(json& j, Faction *fac) {
    if(assassination == ASS_SUCC && fac != attacker) {
        j["type"] = "assassination";
        j["report"] = json::array();
        j["report"].push_back(asstext);
        j["report"].push_back(""); // All battle reports end with a new line.  Pre-json code added the line here.
        return;
    }
    j["type"] = "battle";
    j["report"] = text;

    // Timing / trigger
    if (phase >= 0) {
        j["phase"] = { { "timing", "movement" }, { "index", phase } };
    } else {
        j["phase"] = { { "timing", "before_movement" }, { "index", nullptr } };
    }
    const char* trigger_str = "attack_order";
    switch (trigger) {
        case TRIGGER_AUTO_ATTACK:   trigger_str = "auto_attack"; break;
        case TRIGGER_ADVANCE:       trigger_str = "advance"; break;
        case TRIGGER_ASSASSINATION: trigger_str = "assassination"; break;
        default:                    trigger_str = "attack_order"; break;
    }
    j["trigger"] = trigger_str;

    // Opening
    {
        json ja; battle_unit_full_json(attacker_unit, ja);
        json jd; battle_unit_full_json(defender_unit, jd);
        j["attacker"] = ja;
        j["defender"] = jd;
    }
    j["region"] = {
        { "coordinates", { { "x", region_x }, { "y", region_y }, { "z", region_z }, { "label", region_label } } },
        { "terrain", region_terrain },
        { "province", region_province }
    };

    {
        json jatt = json::array();
        for (const auto& bu : attackers) { json ju; battle_unit_full_json(bu, ju); jatt.push_back(ju); }
        j["attackers"] = jatt;
        json jdef = json::array();
        for (const auto& bu : defenders) { json ju; battle_unit_full_json(bu, ju); jdef.push_back(ju); }
        j["defenders"] = jdef;
    }

    // Rounds
    {
        json jrounds = json::array();
        for (const auto& r : rounds) {
            json jr;
            jr["number"] = r.number;
            if (r.has_tactics_bonus) {
                json jt; battle_unit_ref_json(r.tactics_army, jt);
                jr["tactics_bonus"] = { { "army", jt }, { "bonus", r.tactics_bonus } };
            }
            json jevents = json::array();
            for (const auto& ev : r.events) {
                json je;
                json ju; battle_unit_ref_json(ev.unit, ju);
                je["unit"] = ju;
                je["kind"] = ev.kind;
                if (ev.killed >= 0) je["killed"] = ev.killed;
                if (ev.hits >= 0) je["hits"] = ev.hits;
                if (ev.current >= 0) je["current"] = ev.current;
                if (ev.max >= 0) je["max"] = ev.max;
                je["text"] = ev.text;
                jevents.push_back(je);
            }
            jr["events"] = jevents;
            json jcas = json::array();
            for (const auto& c : r.casualties) {
                json jc;
                json ja; battle_unit_ref_json(c.army, ja);
                jc["army"] = ja;
                jc["lost"] = c.lost;
                json jlosses = json::array();
                for (const auto& l : c.losses) {
                    json jl;
                    jl["tag"] = l.tag;
                    jl["name"] = l.name;
                    jl["plural"] = l.plural;
                    jl["count"] = l.count;
                    json junits = json::array();
                    for (const auto& [unum, cnt] : l.units) junits.push_back({ { "number", unum }, { "count", cnt } });
                    jl["units"] = junits;
                    jlosses.push_back(jl);
                }
                jc["losses"] = jlosses;
                jcas.push_back(jc);
            }
            jr["casualties"] = jcas;
            jrounds.push_back(jr);
        }
        j["rounds"] = jrounds;
    }

    // Outcome / defeat
    switch (outcome) {
        case BATTLE_WON:  j["outcome"] = "attacker_won"; break;
        case BATTLE_LOST: j["outcome"] = "defender_won"; break;
        default:          j["outcome"] = "draw"; break;
    }
    if (outcome == BATTLE_WON || outcome == BATTLE_LOST) {
        json jd;
        json jdu; battle_unit_ref_json(defeat_unit, jdu);
        jd["unit"] = jdu;
        jd["type"] = defeat_routed ? "routed" : "destroyed";
        j["defeat"] = jd;
    }

    // Total casualties
    {
        json jtc = json::array();
        for (const auto& tc : total_casualties) {
            json jt;
            json ja; battle_unit_ref_json(tc.army, ja);
            jt["army"] = ja;
            jt["lost"] = tc.lost;
            jt["damaged_units"] = tc.damaged_units;
            json jheals = json::array();
            for (const auto& h : tc.heals) {
                json jh;
                json jhu; battle_unit_ref_json(h.unit, jhu);
                jh["unit"] = jhu;
                jh["count"] = h.count;
                jh["source"] = h.source;
                jheals.push_back(jh);
            }
            jt["heals"] = jheals;
            jtc.push_back(jt);
        }
        j["total_casualties"] = jtc;
    }

    // Spoils
    {
        json jsp = json::array();
        for (const auto& s : spoil_items)
            jsp.push_back({ { "tag", s.tag }, { "name", s.name }, { "plural", s.plural }, { "count", s.count } });
        j["spoils"] = jsp;
    }

    // Quest
    if (quest_num != -1) {
        j["quest"] = {
            { "num", quest_num },
            { "issuer_region", quest_issuer_region },
            { "tokens", quest_tokens >= 0 ? quest_tokens : 0 },
            { "global", quest_global }
        };
    }

    // Post-battle messages
    if (!messages.empty()) j["messages"] = messages;
}

void Battle::AddLine(const std::string& line) {
    text.push_back(line);
}

void Battle::AddEvent(const BattleEvent& ev) {
    if (!rounds.empty()) rounds.back().events.push_back(ev);
}

// Called at the end of NormalRound only. FreeRound does not flush, so a mount special used
// in a free round is carried into the next normal round's summary, or dropped when the free
// round is the last one. That is long-standing prose behaviour; the events mirror it rather
// than diverge from it.
void Battle::FlushMountSpecials() {
    for (auto& [key, acc] : mountSpecialAccum) {
        if (acc.total > 0) {
            std::string temp = acc.unitName + " " + acc.spelldesc + ", "
                + acc.spelldesc2 + std::to_string(acc.total) + acc.spelltarget + ".";
            AddLine(temp);
            BattleEvent ev;
            ev.unit = acc.unit;
            ev.kind = "mount";
            ev.killed = acc.total;
            ev.text = temp;
            AddEvent(ev);
        }
    }
    mountSpecialAccum.clear();
}

void Game::GetDFacs(ARegion * r, Unit * t, std::set<Faction *>& facs)
{
    int AlliesIncluded = 0;

    // First, check whether allies should assist in this combat
    if (Globals->ALLIES_NOAID == 0) {
        AlliesIncluded = 1;
    } else {
        // Check whether any of the target faction's
        // units aren't set to noaid
        for(const auto obj : r->objects) {
            for(const auto u : obj->units) {
                if (u->IsAlive() && u->faction == t->faction && u->GetFlag(FLAG_NOAID) == 0) {
                    AlliesIncluded = 1;
                    break;
                }
                if (AlliesIncluded == 1) break; // forlist(units)
            }
            if (AlliesIncluded == 1) break; // forlist (objects)
        }
    }

    for(const auto obj : r->objects) {
        for(const auto u : obj->units) {
            if (u->IsAlive() &&
                (u->faction == t->faction ||
                    (AlliesIncluded == 1 && u->guard != GUARD_AVOID && u->GetAttitude(r,t) == AttitudeType::ALLY)
                )
            ) {
                facs.insert(u->faction);
            }
        }
    }
}

void Game::GetAFacs(
    ARegion *r, Unit *att, Unit *tar, std::set<Faction *>& dfacs,
    std::set<Faction *>& afacs, std::list<Location *>& atts
)
{
    // Fleet crew coordination: when the attacker is a WMon on a fleet,
    // same-faction WMon crewmates on the same fleet join the attack as
    // one crew, regardless of GUARD_AVOID. They are marked canattack=0
    // so DoAttackOrders skips their own WMon roll this turn.
    const bool att_on_fleet = (att->type == U_WMON && att->object && att->object->IsFleet());

    for(const auto obj : r->objects) {
        for(const auto u : obj->units) {
            if (u->canattack && u->IsAlive()) {
                int add = 0;
                const bool is_crew_mate = (att_on_fleet && u->type == U_WMON &&
                                           u->faction == att->faction &&
                                           u->object == att->object);
                if (
                    (u->faction == att->faction || u->GetAttitude(r,tar) == AttitudeType::HOSTILE) &&
                    (u->guard != GUARD_AVOID || u == att || is_crew_mate)
                ) {
                    add = 1;
                } else if (u->guard == GUARD_ADVANCE && u->GetAttitude(r,tar) != AttitudeType::ALLY) {
                    add = 1;
                } else if (u->attackorders) {
                    for(auto it = u->attackorders->targets.begin(); it != u->attackorders->targets.end();) {
                        UnitId *id = *it;
                        Unit *t = r->GetUnitId(id, u->faction->num);
                        if (!t) { ++it; continue; }
                        if (t == tar) {
                            it = u->attackorders->targets.erase(it);
                            delete id;
                        } else {
                            ++it;
                        }
                        if (t->faction == tar->faction) add = 1;
                    }
                }

                if (add && dfacs.find(u->faction) == dfacs.end()) {
                    Location * l = new Location;
                    l->unit = u;
                    l->obj = obj;
                    l->region = r;
                    atts.push_back(l);
                    afacs.insert(u->faction);
                    if (is_crew_mate && u != att) {
                        u->canattack = 0;
                    }
                }
            }
        }
    }
}

int Game::CanAttack(ARegion *r, std::set<Faction *>& afacs, Unit * u)
{
    int see = 0;
    int ride = 0;
    for(const auto f : afacs) {
        if (f->CanSee(r, u) == 2) {
            if (ride == 1) return 1;
            see = 1;
        }
        if (f->CanCatch(r, u)) {
            if (see == 1) return 1;
            ride = 1;
        }
    }
    return 0;
}

/**
 * @brief Collects the units that fight on each side of a battle
 *
 * Walks the battle region and its neighbours and fills @p atts / @p defs with
 * Location records. Defender rule for a same-faction unit with AVOID set:
 * it joins only if it is the target itself, or an attacking faction can both
 * identify it and catch it (CanAttack), or it is a monster sharing the
 * target's object, or it is a monster-crewed hull when a monster fleet is the
 * target (squadron rule). A player unit that the attacker cannot identify
 * stays out of the fight wherever it stands - open field, building or ship.
 *
 * @param r      Region where the battle takes place
 * @param afacs  Attacking factions (from GetAFacs)
 * @param dfacs  Defending factions (from GetDFacs)
 * @param atts   Out: attacking units; may already hold units added by GetAFacs
 * @param defs   Out: defending units
 * @param att    Unit that started the attack
 * @param tar    Unit that was attacked
 * @param ass    Non-zero for an assassination: only att and tar take part
 * @param adv    Non-zero when the attack comes from an ADVANCE move
 * @note All monsters in a hex defend one another whether or not the attacker
 *       sees them; scouting tells a player what an attack will face.
 * @see Game::CanAttack, Faction::CanSee, Faction::CanCatch, Game::GetAFacs
 */
void Game::GetSides(
    ARegion *r, std::set<Faction *>& afacs, std::set<Faction *>& dfacs, std::list<Location *>& atts,
    std::list<Location *>& defs, Unit *att, Unit *tar, int ass, int adv
)
{
    // When the target of an advance attack is a guard unit, all other city guard units
    // should join the defense (they fight together). This also prevents BATTLE_IMPOSSIBLE
    // when HOSTILE/UNFRIENDLY guards Forbid an advancing player.
    const bool targetIsGuard = tar->is_city_guard();

    // Monster crews aboard ships fight as one squadron: attacking any hull in the
    // region brings in every other monster-crewed hull there. Loose monsters get
    // this for free by sharing the region's dummy object, but each ship is an
    // object of its own, so without this a pirate watched the vessel alongside go
    // down unless the attacker happened to be observant enough to identify their
    // faction (see the CanAttack clause below).
    const bool targetIsMonsterFleet =
        (tar->type == U_WMON && tar->object && tar->object->IsFleet());

    if (ass) {
        /* Assassination attempt */
        Location * l = new Location;
        l->unit = att;
        l->obj = r->GetDummy();
        l->region = r;
        atts.push_back(l);

        l = new Location;
        l->unit = tar;
        l->obj = r->GetDummy();
        l->region = r;
        defs.push_back(l);

        return;
    }

    int j=NDIRS;
    int noaida = 0, noaidd = 0;

    for (int i=-1;i<j;i++) {
        ARegion * r2 = r;

        // Check if neighbor exists and assign r2 to a neighbor
        if (i>=0) {
            r2 = r->neighbors[i];
            if (!r2) continue;
        }

        // Define block to avoid conflicts with another forlist local created variables
        {
            for(const auto o : r2->objects) {
                // Can't get building bonus in another region without EXTENDED_FORT_DEFENCE
                if (i>=0 && !Globals->EXTENDED_FORT_DEFENCE) {
                    o->shelter_left = 0;
                    o->shelter_type = o->type;
                    o->shipno = o->ships.size();
                    continue;
                }

                /* How many men this structure shelters, and under whose defence */
                if (o->incomplete < 1 && o->IsBuilding()) {
                    o->shelter_left = ObjectDefs[o->type].protect;
                    o->shelter_type = o->type;
                    o->shipno = 0;
                    // AddLine("Fortification bonus added for ", o->name);
                    // AddLine("");
                } else if (o->IsFleet()) {
                    // Left at zero on purpose: the ship that shelters is chosen
                    // per soldier in Soldier::Soldier (army.cpp), which picks the
                    // best-defended ship still unused.
                    o->shelter_left = 0;
                    o->shelter_type = o->type;
                    o->shipno = 0;
                }
            }
        }

        for(const auto o : r2->objects) {
            for(const auto u : o->units) {
                int add = 0;

#define ADD_ATTACK 1
#define ADD_DEFENSE 2
                /* First, can the unit be involved in the battle at all?
                 * HOLD only keeps a unit from joining a fight in a neighbouring region. */
                if ((i==-1 || u->GetFlag(FLAG_HOLDING) == 0) && u->IsAlive()) {
                    if(afacs.find(u->faction) != afacs.end()) {
                        /*
                         * The unit is on the attacking side, check if the
                         * unit should be in the battle
                         */
                        if (i == -1 || (!noaida)) {
                            if (u->canattack &&
                                (u->guard != GUARD_AVOID || u==att) && u->CanMoveTo(r2,r) && !::GetUnit(atts, u->num)
                            ) {
                                add = ADD_ATTACK;
                            }
                        }
                    } else {
                        /* The unit is not on the attacking side */
                        /*
                         * First, check for the noaid flag; if it is set,
                         * only units from this region will join on the
                         * defensive side
                         */
                        if (!(i != -1 && noaidd)) {
                            if (u->is_city_guard()) {
                                /* The unit belongs to the city garrison: guardsman, mage or commander */
                                // Only guards standing in the battle hex take part. They defend
                                // any target the guard faction holds at NEUTRAL or better.
                                // In advance battles (adv=1) they join only when one of them is
                                // the target (targetIsGuard): the garrison fights together, and
                                // this prevents BATTLE_IMPOSSIBLE when guards Forbid an
                                // advancing unit.
                                if (i == -1 && (adv == 0 || targetIsGuard)) {
                                    if (targetIsGuard || u->GetAttitude(r, tar) >= AttitudeType::NEUTRAL) {
                                        add = ADD_DEFENSE;
                                    }
                                }
                            } else {
                                /*
                                 * The unit is not a city guardsman, check if
                                 * the unit is on the defensive side
                                 */
                                if (dfacs.find(u->faction) != dfacs.end()) {
                                    if (u->guard == GUARD_AVOID) {
                                        /*
                                         * The unit is avoiding, and doesn't
                                         * want to be in the battle if he can
                                         * avoid it
                                         */
                                        // A monster sharing the target's object - the
                                        // open field, a lair, a ship - always joins, so
                                        // a crew and its officers fight together and
                                        // hidden monsters can ambush. Player units only
                                        // join when the attacker can identify and catch
                                        // them (CanAttack).
                                        if (u == tar ||
                                            (u->faction == tar->faction && i == -1 && CanAttack(r, afacs,u)) ||
                                            (u->faction == tar->faction && u->type == U_WMON &&
                                             o == tar->object) ||
                                            (u->faction == tar->faction && i == -1 && targetIsMonsterFleet &&
                                             u->type == U_WMON && o->IsFleet())) {
                                            add = ADD_DEFENSE;
                                        }
                                    } else {
                                        /*
                                         * The unit is not avoiding, and wants
                                         * to defend, if it can
                                         */
                                        if (u->CanMoveTo(r2,r)) {
                                            add = ADD_DEFENSE;
                                        }
                                    }
                                }
                            }
                        }
                    }
                }

                if (add == ADD_ATTACK) {
                    Location * l = new Location;
                    l->unit = u;
                    l->obj = o;
                    l->region = r2;
                    atts.push_back(l);
                } else if (add == ADD_DEFENSE) {
                        Location * l = new Location;
                        l->unit = u;
                        l->obj = o;
                        l->region = r2;
                        defs.push_back(l);
                }
            }
        }
        //
        // If we are in the original region, check for the noaid status of
        // the units involved
        //
        if (i == -1) {
            noaida = 1;
            for(const auto l : atts) {
                if (!l->unit->GetFlag(FLAG_NOAID)) {
                    noaida = 0;
                    break;
                }
            }
        }

        noaidd = 1;
        for(const auto l : defs) {
            if (!l->unit->GetFlag(FLAG_NOAID)) {
                noaidd = 0;
                break;
            }
        }
    }
}

int Game::KillDead(Location * l, Battle *b, int max_susk, int max_rais)
{
    int uncontrolled = 0;
    int skel, undead;
    std::string tmp;

    if (!l->unit->IsAlive()) {
        l->region->Kill(l->unit);
        uncontrolled += l->unit->raised;
        l->unit->raised = 0;
    } else {
        if (l->unit->advancefrom) {
            l->unit->MoveUnit( l->unit->advancefrom->GetDummy() );
        }
        // Raise undead/skel if mage is in battle
        if (l->unit->raised > 0 && max_susk > 0) {
            // Raise UNDE only if mage has RAISE_UNDEAD skill
            undead = 0;
            if (max_rais > 0) {
                undead = rng::get_random(l->unit->raised * 2 / 3 + 1);
            }

            skel = l->unit->raised - undead;
            tmp = item_string(I_SKELETON, skel);
            if (undead > 0) {
                tmp += " and ";
                tmp += item_string(I_UNDEAD, undead);
            }
            tmp += " rise";
            if ((skel + undead) == 1)
                tmp += "s";
            tmp += " from the grave to join ";
            tmp += l->unit->name;
            tmp += ".";
            l->unit->items.SetNum(I_SKELETON, l->unit->items.GetNum(I_SKELETON) + skel);
            l->unit->items.SetNum(I_UNDEAD, l->unit->items.GetNum(I_UNDEAD) + undead);
            b->messages.push_back(tmp);
            b->AddLine(tmp);
            b->AddLine("");
            l->unit->raised = 0;
        }
    }

    return uncontrolled;
}

int Game::RunBattle(ARegion * r,Unit * attacker,Unit * target,int ass,
                     int adv, int trigger)
{
    std::set<Faction *> afacs, dfacs;
    std::list<Location *> atts, defs;
    int result;

    if (ass) {
        if (attacker->GetAttitude(r,target) == AttitudeType::ALLY) {
            attacker->error("ASSASSINATE: Can't assassinate an ally.");
            return BATTLE_IMPOSSIBLE;
        }
        /* Assassination attempt */
        afacs.insert(attacker->faction);
        dfacs.insert(target->faction);
    } else {
        if ( r->IsSafeRegion() ) {
            attacker->error("ATTACK: No battles allowed in safe regions.");
            return BATTLE_IMPOSSIBLE;
        }
        if (attacker->GetAttitude(r,target) == AttitudeType::ALLY) {
            attacker->error("ATTACK: Can't attack an ally.");
            if (adv) {
                attacker->canattack = 0;
                if (attacker->advancefrom) {
                    attacker->MoveUnit( attacker->advancefrom->GetDummy() );
                }
            }
            return BATTLE_IMPOSSIBLE;
        }
        GetDFacs(r, target, dfacs);
        if (dfacs.find(attacker->faction) != dfacs.end()) {
            attacker->error("ATTACK: Can't attack an ally.");
            if (adv) {
                attacker->canattack = 0;
                if (attacker->advancefrom) {
                    attacker->MoveUnit( attacker->advancefrom->GetDummy() );
                }
            }
            return BATTLE_IMPOSSIBLE;
        }
        GetAFacs(r, attacker, target, dfacs, afacs, atts);
    }

    GetSides(r, afacs, dfacs, atts, defs, attacker, target, ass, adv);

    if (atts.size() <= 0) {
        // This shouldn't happen, but just in case
        logger::write("Cannot find any attackers!");
        return BATTLE_IMPOSSIBLE;
    }
    if (defs.size() <= 0) {
        // This shouldn't happen, but just in case
        logger::write("Cannot find any defenders!");
        return BATTLE_IMPOSSIBLE;
    }

    Battle *b = new Battle;
    b->trigger = trigger;
    b->phase = current_battle_phase;
    b->pirate_promote_cooldown = ruleset_config().pirates.promotion.cooldown;
    const bool in_dungeon = r->level && r->level->levelType == ARegionArray::LEVEL_DUNGEON;
    if (!in_dungeon) {
        b->crewMapChance = cachedCrewMapChance;
        b->tmapShare = cachedTmapShare;
    }
    // Battles inside a dungeon level (a hideout's own rooms) keep Battle's
    // pre-ramp defaults (1.0/10) unconditionally — see docs/PIRATE_MAP_CHANCE_RAMP_PLAN.md.
    b->WriteSides(r, attacker, target, atts, defs, ass);

    battles.push_back(b);
    {
        for(const auto f : factions) {
            if(afacs.find(f) != afacs.end() || dfacs.find(f) != dfacs.end() || r->Present(f)) {
                f->battles.push_back(b);
            }
        }
    }
    // Capture guard info BEFORE battle - guards may die during combat
    bool hadCityGuards = r->HasCityGuards() && !ass;
    Unit* guardForRep = hadCityGuards ? r->GetCityGuard() : nullptr;
    // Every civic NPC belongs to the guard faction, so this covers the guards, their
    // mages, the commander and the mayor without a list that can drift. Attacking one
    // is grounds enough on its own: a mayor left without a garrison is not free to kill.
    bool civicTarget = !ass && guardfaction && target->faction->num == guardfaction;

    const bool secret_dungeon = Globals->WORLD_EVENTS && is_pirate_hideout_room(r);
    result = b->Run(events, r, attacker, atts, target, defs, ass, secret_dungeon);

    // Track guard reputation (after battle completes)
    // Note: guardForRep captured before battle because guards may die during combat
    if (civicTarget || (hadCityGuards && guardForRep)) {
        // Attacking a civic NPC needs no surviving witness.
        bool penalize = civicTarget;

        // Otherwise the penalty is for attacking a player the guards stand behind,
        // which does take a live guard to read an attitude from (never a monster).
        if (!penalize &&
            target->faction->num > 0 &&
            target->faction->num != monfaction &&
            guardForRep->GetAttitude(r, target) >= AttitudeType::NEUTRAL) {
            penalize = true;
        }

        if (penalize) {
            // Apply penalty to ALL attacking factions
            for (auto f : afacs) {
                if (f->num != guardfaction && f->num != monfaction) {
                    f->guard_attack_this_turn = 1;
                }
            }
        }
    }

    int attaker_max_susk = 0;
    int attaker_max_rais = 0;
    for(const auto l : atts) {
        int susk_level = l->unit->GetAttribute("susk");
        int rais_level = l->unit->GetAttribute("rais");
        if (susk_level > attaker_max_susk) {
            attaker_max_susk = susk_level;
        }
        if (rais_level > attaker_max_rais) {
            attaker_max_rais = rais_level;
        }
    }

    int defender_max_susk = 0;
    int defender_max_rais = 0;
    for(const auto l : defs) {
        int susk_level = l->unit->GetAttribute("susk");
        int rais_level = l->unit->GetAttribute("rais");
        if (susk_level > defender_max_susk) {
            defender_max_susk = susk_level;
        }
        if (rais_level > defender_max_rais) {
            defender_max_rais = rais_level;
        }
    }

    /* Remove all dead units */
    int uncontrolled = 0;
    for(const auto l : atts) {
        uncontrolled += KillDead(l, b, attaker_max_susk, attaker_max_rais);
    }
    for(const auto l : defs) {
        uncontrolled += KillDead(l, b, defender_max_susk, defender_max_rais);
    }
    if (uncontrolled > 0 && monfaction > 0) {
        // Number of UNDE or SKEL raised as uncontrolled
        int undead = rng::get_random(uncontrolled * 2 / 3 + 1);
        int skel = uncontrolled - undead;
        std::string tmp = item_string(I_SKELETON, skel);
        if (undead > 0) {
            tmp += " and ";
            tmp += item_string(I_UNDEAD, undead);
        }
        tmp += " rise";
        if ((skel + undead) == 1)
            tmp += "s";
        tmp += " from the grave to seek vengeance.";
        Faction *monfac = GetFaction(factions, monfaction);
        Unit *u = GetNewUnit(monfac, 0);
        u->MakeWMon("Undead", I_SKELETON, skel);
        u->items.SetNum(I_UNDEAD, undead);
        u->MoveUnit(r->GetDummy());
        b->messages.push_back(tmp);
        b->AddLine(tmp);
        b->AddLine("");
    }
    return result;
}
