// quest_generator.cpp — LOCAL quest generation, domain computation, TTL expiry,
// awareness pass.  All new quest system engine logic lives here.
//
// NewOrigins-specific quest creation (GLOBAL_BOSS_HUNT / pirate captains) is in
// neworigins/extra.cpp.  Order execution (QUEST order) is in runorders.cpp.
// Candidate tables and Add* API are in quest_data.cpp.
// Quest data model, check_kill_target, save/load are in quests.cpp.

#include "game.h"
#include "gamedata.h"
#include "market.h"
#include "quests.h"
#include "quest_data.h"
#include "ruleset_config.h"
#include "dungeon.h"
#include "rng.hpp"
#include <algorithm>
#include <array>
#include <climits>
#include <cstddef>
#include <map>
#include <queue>
#include <set>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

using namespace std;

// Tuning values live in RulesetConfig quests.generation (ruleset_config.h).

// ---------------------------------------------------------------------------
// Internal helpers
// ---------------------------------------------------------------------------

// BFS distances from start using neighbors[] — same map level only.
static unordered_map<int,int> region_bfs_dist(ARegion *start) {
    unordered_map<int,int> dist;
    queue<ARegion*> q;
    dist[start->num] = 0;
    q.push(start);
    while (!q.empty()) {
        ARegion *cur = q.front(); q.pop();
        for (int d = 0; d < NDIRS; d++) {
            ARegion *nb = cur->neighbors[d];
            if (!nb || dist.count(nb->num)) continue;
            if (nb->level->levelType != start->level->levelType) continue;
            dist[nb->num] = dist[cur->num] + 1;
            q.push(nb);
        }
    }
    return dist;
}

// BFS from `city` over land regions only (water skipped — roads can't cross water).
// Tracks first direction from city AND parent links for full path reconstruction.
// Returns map: region_num -> {dist, first_dir, parent_num, dir_from_parent}.
struct BfsDirEntry { int dist; int first_dir; int parent_num; int dir_from_parent; };
static unordered_map<int, BfsDirEntry> bfs_with_first_dir(ARegion *city, int level, int max_dist) {
    unordered_map<int, BfsDirEntry> result;
    struct Node { ARegion *r; int dist; int first_dir; };
    queue<Node> q;
    result[city->num] = {0, -1, -1, -1};

    for (int d = 0; d < NDIRS; d++) {
        ARegion *nb = city->neighbors[d];
        if (!nb || nb->level->levelType != level) continue;
        // Skip water — roads cannot be built there.
        if (TerrainDefs[nb->type].similar_type == R_OCEAN || nb->type == R_LAKE) continue;
        if (result.count(nb->num)) continue;
        result[nb->num] = {1, d, city->num, d};
        q.push({nb, 1, d});
    }
    while (!q.empty()) {
        auto [cur, dist, first_dir] = q.front(); q.pop();
        if (dist >= max_dist) continue;
        for (int d = 0; d < NDIRS; d++) {
            ARegion *nb = cur->neighbors[d];
            if (!nb || nb->level->levelType != level) continue;
            if (TerrainDefs[nb->type].similar_type == R_OCEAN || nb->type == R_LAKE) continue;
            if (result.count(nb->num)) continue;
            result[nb->num] = {dist + 1, first_dir, cur->num, d};
            q.push({nb, dist + 1, first_dir});
        }
    }
    return result;
}

static bool is_water_region(ARegion *r) {
    return TerrainDefs[r->type].similar_type == R_OCEAN || r->type == R_LAKE;
}

/**
 * @brief Settlement tier index for the quest board.
 * @param city Settlement region; a region without a town counts as a village.
 * @return 0 = Village, 1 = Town, 2 = City (index into QuestGenerationRules::tier).
 */
static int quest_tier(ARegion *city) {
    if (!city || !city->town) return TOWN_VILLAGE;
    const int tier = city->town->TownType();
    if (tier < TOWN_VILLAGE) return TOWN_VILLAGE;
    if (tier >= NTOWNS) return TOWN_CITY;
    return tier;
}

// Returns true if unit_num is already the target of an active kill quest.
static bool is_active_kill_target(int unit_num) {
    for (const auto& q : quests) {
        if ((q->subtype == Quest::LOCAL_HUNT ||
             q->subtype == Quest::LOCAL_LAIR_CLEAR ||
             q->subtype == Quest::GLOBAL_BOSS_HUNT) &&
            q->target == unit_num) return true;
    }
    return false;
}

/**
 * @brief True when an active infrastructure quest already asks for this object.
 *
 * A build target is identified by its region and object type; a road direction
 * is encoded in the object type, so two mayors can ask for different directions
 * in the same hex but never for the same segment. The starter Town Hall bounty
 * is standalone and does not take part: it has its own one-per-settlement rule.
 *
 * @param regionnum Region where the object must rise.
 * @param building  ObjectDefs index the quest asks for.
 */
static bool has_active_build_target(int regionnum, int building) {
    for (const auto& q : quests) {
        if (q->scope != Quest::SCOPE_LOCAL) continue;
        if (Quest::category_of(q->subtype) != Quest::CATEGORY_INFRASTRUCTURE) continue;
        if (q->regionnum == regionnum && q->building == building) return true;
    }
    return false;
}

// Best token payout for a unit's monster races; 0 if not in hunt_targets table.
static int best_hunt_tokens(Unit *u) {
    int best = 0;
    for (const auto& ht : hunt_targets) {
        if (u->items.GetNum(ht.race_item) > 0 && ht.tokens > best)
            best = ht.tokens;
    }
    return best;
}

// ---------------------------------------------------------------------------
// Board bookkeeping — active quests of one mayor, by category.
// ---------------------------------------------------------------------------

/**
 * @brief Active ordinary board of one mayor, indexed by category.
 *
 * Every category goes through the same quota logic; the dungeon counter is
 * tracked separately because it is a hard subset of combat.
 */
struct BoardUsage {
    int active  = 0; ///< ordinary local quests; the starter Town Hall quest is excluded
    int dungeon = 0; ///< dungeon subset of the combat category
    std::array<int, Quest::NCATEGORIES> by_category = {}; ///< active quests per category

    /// Active quests in one category.
    int category(const Quest::Category cat) const { return by_category[cat]; }

    /// Records one more active quest in @p cat.
    void count(const Quest::Category cat, const bool is_dungeon = false) {
        active++;
        by_category[cat]++;
        if (is_dungeon) dungeon++;
    }
};

/**
 * @brief Counts the ordinary quests a mayor currently has on his board.
 * @param mayor_num Issuing mayor's unit number.
 * @note The starter LOCAL_BUILD_TOWN_HALL quest is standalone and never counted;
 *       global bounties are SCOPE_GLOBAL and skipped by the scope check.
 */
static BoardUsage board_usage(int mayor_num) {
    BoardUsage usage;
    for (const auto& q : quests) {
        if (q->scope != Quest::SCOPE_LOCAL || q->issuer_unit != mayor_num) continue;
        if (q->subtype == Quest::LOCAL_BUILD_TOWN_HALL) continue;
        const Quest::Category cat = Quest::category_of(q->subtype);
        if (cat == Quest::CATEGORY_STANDALONE) continue;
        const bool is_dungeon =
            q->subtype == Quest::LOCAL_LAIR_CLEAR && q->building < 0;
        usage.count(cat, is_dungeon);
    }
    return usage;
}

// Active infrastructure quests of one subtype (used to spread watchtower and inn).
static int active_infra_of_subtype(int mayor_num, int subtype) {
    int count = 0;
    for (const auto& q : quests) {
        if (q->scope != Quest::SCOPE_LOCAL || q->issuer_unit != mayor_num) continue;
        if (q->subtype == subtype) count++;
    }
    return count;
}

// Active water quests of one mayor. At most one is allowed at a time.
static int active_ocean_quests(Game& game, int mayor_num) {
    int count = 0;
    for (const auto& q : quests) {
        if (q->scope != Quest::SCOPE_LOCAL || q->issuer_unit != mayor_num) continue;
        // A delivery has an issuer but no separate site to count as a water target.
        if (q->regionnum < 0 || static_cast<size_t>(q->regionnum) >= game.regions.size()) continue;
        ARegion *r = game.regions.GetRegion(q->regionnum);
        if (r && is_water_region(r)) count++;
    }
    return count;
}

// ---------------------------------------------------------------------------
// Infrastructure groups — one weighted draw over roads, tower/inn and the
// structure builds. The group order and the default weights follow
// docs/QUEST_IDEAS_AND_PLAYER_ACTIVITY.md section 9.9; the weights themselves
// live in RulesetConfig quests.generation.infra_group_weights.
// ---------------------------------------------------------------------------

enum InfraGroup {
    INFRA_ROADS = 0,   ///< road segment toward a neighbouring settlement
    INFRA_TOWER_INN,   ///< watchtower or inn in a domain region lacking one
    INFRA_PRODUCTION,  ///< farm, ranch, mine, quarry, timber yard, trapping hut
    INFRA_MOUNTS,      ///< stables, oasis
    INFRA_SPECIAL,     ///< temple, caravanserai
    NINFRA_GROUPS
};

/// One building a LOCAL_BUILD_STRUCTURE quest may ask for, and its draw group.
struct StructureRule {
    int building;  ///< ObjectDefs index
    int group;     ///< InfraGroup of the weighted draw
};

/// The ten structures a build quest may ask for. Adding a building here is all
/// the generator needs: the resource check and the naming come from ObjectDefs.
static constexpr StructureRule structure_rules[] = {
    { O_FARM,         INFRA_PRODUCTION },
    { O_RANCH,        INFRA_PRODUCTION },
    { O_MINE,         INFRA_PRODUCTION },
    { O_QUARRY,       INFRA_PRODUCTION },
    { O_TIMBERYARD,   INFRA_PRODUCTION },
    { O_TRAPPINGHUT,  INFRA_PRODUCTION },
    { O_STABLE,       INFRA_MOUNTS },
    { O_OASIS,        INFRA_MOUNTS },
    { O_TEMPLE,       INFRA_SPECIAL },
    { O_CARAVANSERAI, INFRA_SPECIAL },
};

static_assert(QuestGenerationRules{}.infra_group_weights.size() == static_cast<size_t>(NINFRA_GROUPS),
              "infra_group_weights needs one weight per infrastructure group");

/// Draw group of a structure building; the production group when it is not listed.
static int structure_group_of(int building) {
    for (const StructureRule& rule : structure_rules)
        if (rule.building == building) return rule.group;
    return INFRA_PRODUCTION;
}

/// True when the region already holds an object of this type, finished or not.
static bool has_object_of_type(ARegion *r, int type) {
    for (const auto o : r->objects)
        if (o->type == type) return true;
    return false;
}

/// Number of active LOCAL_BUILD_STRUCTURE quests of one mayor for one building type.
static int active_structure_of_building(int mayor_num, int building) {
    int count = 0;
    for (const auto& q : quests) {
        if (q->scope != Quest::SCOPE_LOCAL || q->issuer_unit != mayor_num) continue;
        if (q->subtype != Quest::LOCAL_BUILD_STRUCTURE) continue;
        if (q->building == building) count++;
    }
    return count;
}

/// True when the mayor already asks for a structure in this region (fresh-hex rule).
static bool has_active_structure_in_region(int mayor_num, int regionnum) {
    for (const auto& q : quests) {
        if (q->scope != Quest::SCOPE_LOCAL || q->issuer_unit != mayor_num) continue;
        if (q->subtype != Quest::LOCAL_BUILD_STRUCTURE) continue;
        if (q->regionnum == regionnum) return true;
    }
    return false;
}

// ---------------------------------------------------------------------------
// Closest-mayor arbitration — one target belongs to one mayor.
// ---------------------------------------------------------------------------

/// One quest candidate offered by a mayor (see collect_quest_candidates).
struct QuestCandidate {
    Quest::Subtype  subtype;
    ARegion        *region;              // issuer region (surface for dungeons; city for roads)
    Unit           *target     = nullptr; // unit to kill (nullptr for build quests)
    int             tokens;
    int             lair_type      = -1; // kill: lair object type or dungeon type index
                                         // build: object type (a road, O_TOWER, O_INN or a structure)
    int             target_region  = -1; // region num where target lives or the site rises
    int             dungeon_expires =  0; // dungeon quests: turn the entrance is sealed on DYING
    bool            is_ocean       = false; // candidate is in a water region
    bool            is_dungeon     = false; // true for LOCAL_LAIR_CLEAR pointing at a dungeon boss
    std::string     dest_name;             // LOCAL_BUILD_ROAD: destination settlement name
    int             delivery_item   = -1;
    int             delivery_amount =  0;
};

/**
 * @brief Identity of a target that only one mayor may post.
 *
 * Kill targets are unique by unit number, which also covers dungeon bosses.
 * Build targets are unique by region and object type; a road type encodes the
 * direction, so two mayors may ask for different directions in one hex but
 * never for the same segment. Deliveries are unique by issuing region and item.
 */
struct QuestTargetKey {
    enum Kind { KILL, BUILD, DELIVERY };
    int region = -1;
    Kind kind  = KILL;
    int value  = -1; ///< unit number, object type or item ID

    bool operator<(const QuestTargetKey& other) const {
        if (region != other.region) return region < other.region;
        if (kind   != other.kind)   return kind   < other.kind;
        return value < other.value;
    }
};

/// Target identity of one candidate.
static QuestTargetKey target_key(const QuestCandidate& c) {
    if (c.subtype == Quest::LOCAL_DELIVER)
        return { c.target_region, QuestTargetKey::DELIVERY, c.delivery_item };
    if (c.target) return { c.target_region, QuestTargetKey::KILL, c.target->num };
    return { c.target_region, QuestTargetKey::BUILD, c.lair_type };
}

static bool has_active_delivery_target(int region, int item) {
    return std::any_of(quests.begin(), quests.end(), [&](const auto& q) {
        return q->scope == Quest::SCOPE_LOCAL && q->subtype == Quest::LOCAL_DELIVER &&
               q->issuer_region == region && q->delivery_item == item;
    });
}

/// True when an active quest already carries this target.
static bool is_claimed_target(const QuestTargetKey& key) {
    switch (key.kind) {
        case QuestTargetKey::KILL: return is_active_kill_target(key.value);
        case QuestTargetKey::BUILD: return has_active_build_target(key.region, key.value);
        case QuestTargetKey::DELIVERY: return has_active_delivery_target(key.region, key.value);
    }
    return false;
}

/// One mayor taking part in a generation pass.
struct QuestMayorEntry {
    ARegion *city       = nullptr;
    Unit    *mayor      = nullptr;
    int      tier       = TOWN_VILLAGE; ///< settlement tier at the end of this turn
    BoardUsage usage;
    bool     eligible   = false;        ///< may issue this pass (key held, board has room)
    set<int> domain;
    unordered_map<int,int> dist;        ///< city -> region distance, same map level
    vector<QuestCandidate> pool;        ///< candidates this mayor can actually post

    // Per-turn booking shared by the fill pass and the handoff waves, so the same
    // quotas bound all of them: no second set of counters, nothing re-read.
    int new_this_run = 0;                                     ///< ordinary quests issued this turn
    std::array<int, Quest::NCATEGORIES> new_by_category = {}; ///< this turn, per category
    int new_dungeons = 0;                                     ///< dungeon bounties issued this turn
    int ocean_active = 0;                                     ///< active water bounties
};

/// One mayor's offer of one unique target.
struct TargetOffer {
    size_t         mayor;      ///< index into the pass's mayor vector
    QuestCandidate candidate;  ///< that mayor's own copy (road destination differs)
};

/// Every proposer of one target, closest first; the first is also the arbitrator's owner.
struct TargetProposal {
    std::vector<TargetOffer> offers;
};

/**
 * @brief Leaves every contested target with the closest eligible proposer.
 *
 * Candidates are compared per target, not per hex: a mayor whose combat board
 * is full loses a monster in a shared region but still competes for a building
 * site there. Eligibility is already reflected in the pools — a target the
 * mayor cannot accept was filtered out by capacity — so only actual proposers
 * take part. The winner is the smallest BFS distance from the proposer's city
 * to the target region; ties go to the lower city region number. Both rules
 * are deterministic and independent of the order in which mayors are visited.
 *
 * The pass also removes duplicate identities inside a single pool, so one
 * physical target can never carry two bounties.
 *
 * @param mayors Mayors taking part in the pass; their pools are pruned in place.
 */
static void arbitrate_targets(vector<QuestMayorEntry>& mayors) {
    map<QuestTargetKey, pair<int,int>> winners;  // target -> {distance, city region num}

    const auto distance_to = [](const QuestMayorEntry& e, const int region) {
        const auto it = e.dist.find(region);
        return it == e.dist.end() ? INT_MAX : it->second;
    };

    for (const auto& e : mayors) {
        if (!e.eligible) continue;
        for (const auto& c : e.pool) {
            const QuestTargetKey key = target_key(c);
            const pair<int,int> contender{ distance_to(e, c.target_region), e.city->num };
            auto [it, inserted] = winners.try_emplace(key, contender);
            if (!inserted && contender < it->second) it->second = contender;
        }
    }

    for (auto& e : mayors) {
        if (!e.eligible) continue;
        set<QuestTargetKey> seen;
        vector<QuestCandidate> kept;
        kept.reserve(e.pool.size());
        for (auto& c : e.pool) {
            const QuestTargetKey key = target_key(c);
            if (!seen.insert(key).second) continue;   // duplicate inside one pool
            const auto it = winners.find(key);
            if (it == winners.end() || it->second.second != e.city->num) continue;
            kept.push_back(std::move(c));
        }
        e.pool = std::move(kept);
    }
}

// ---------------------------------------------------------------------------
// UpdateQuestAwareness
// Any non-NPC unit physically in a LOCAL quest's issuer region learns about
// the quest.  Awareness is additive-only; removal happens in erase_with_cleanup
// when a mayor dies.  HOSTILE factions gain awareness — "anyone can read the notice board".
// ---------------------------------------------------------------------------
void Game::UpdateQuestAwareness() {
    for (const auto& q : quests) {
        if (q->scope != Quest::SCOPE_LOCAL) continue;

        ARegion *r = regions.GetRegion(q->issuer_region);
        if (!r) continue;

        for (const auto o : r->objects) {
            for (const auto u : o->units) {
                if (u->faction->is_npc) continue;
                if (u->GetSoldiers() == 0) continue;  // skip dead units
                u->faction->known_local_quests.insert(q->num);
            }
        }
    }
}

// ---------------------------------------------------------------------------
// ComputeMayorDomain — adaptive BFS radius, see plan §4.18.
// Starts at quests.generation.start_depth and expands to the settlement tier's
// domain_max_depth while the land count is below the tier's domain_min_land.
// ---------------------------------------------------------------------------

// Collect all unique region->name values reachable from city within `depth` hops
// on the same map level, using BFS.
static void collect_names_bfs(ARegion *city, int mayor_level, int depth,
                               set<string>& names)
{
    unordered_map<int,int> visited;
    queue<ARegion*> q;
    visited[city->num] = 0;
    q.push(city);
    while (!q.empty()) {
        ARegion *cur = q.front(); q.pop();
        int dist = visited[cur->num];
        names.insert(cur->name);
        if (dist >= depth) continue;
        for (int d = 0; d < NDIRS; d++) {
            ARegion *nb = cur->neighbors[d];
            if (!nb || nb->level->levelType != mayor_level) continue;
            if (!visited.count(nb->num)) {
                visited[nb->num] = dist + 1;
                q.push(nb);
            }
        }
    }
}

/**
 * @brief Region set a mayor can post quests in.
 *
 * The domain keeps whole named provinces reachable within the tier's radius:
 * a settlement shares its name with the surrounding area, so the domain covers
 * the full cultural territory rather than a ragged circle. The radius grows
 * one step at a time, from the shared starting depth up to the tier maximum,
 * until the domain holds enough land. Water hexes are capped separately and
 * kept closest-first.
 *
 * @param city Mayor's settlement (its tier selects the limits).
 * @return Region numbers on the mayor's own map level.
 * @note The tier is read from the current settlement state; existing quests are
 *       never rewritten when a settlement grows and changes tier.
 */
set<int> Game::ComputeMayorDomain(ARegion *city) {
    const QuestGenerationRules& gen = ruleset_config().quests.generation;
    const QuestTierRules& tier = gen.tier[quest_tier(city)];
    int mayor_level = city->level->levelType;

    set<int>       domain;
    vector<ARegion*> water_cands;
    int            land_count = 0;

    for (int depth = gen.start_depth; depth <= tier.domain_max_depth; depth++) {
        domain.clear();
        water_cands.clear();
        land_count = 0;
        domain.insert(city->num);

        set<string> names;
        collect_names_bfs(city, mayor_level, depth, names);

        for (const auto r : regions) {
            if (r->level->levelType != mayor_level) continue;
            if (!names.count(r->name)) continue;
            if (is_water_region(r)) { water_cands.push_back(r); continue; }
            domain.insert(r->num);
            land_count++;
        }

        if (land_count >= tier.domain_min_land) break;
        // Too few land regions — expand and try again.
    }

    // Water cap — keep the closest domain_water_limit hexes by BFS distance.
    if (!water_cands.empty()) {
        auto dist = region_bfs_dist(city);
        sort(water_cands.begin(), water_cands.end(),
            [&dist](ARegion *a, ARegion *b) {
                return dist[a->num] < dist[b->num];
            });
        int taken = 0;
        for (auto *wr : water_cands) {
            if (taken >= tier.domain_water_limit) break;
            domain.insert(wr->num);
            taken++;
        }
    }

    return domain;
}

// ---------------------------------------------------------------------------
// ExpireLocalQuests — remove LOCAL quests past their TTL or left without a mayor.
// ---------------------------------------------------------------------------

/**
 * @brief True when region r holds a living mayor with unit number mayor_num.
 *
 * Searches every object of the region, not only the Town Hall: a mayor without
 * a hall stands in the dummy object. A mayor reduced to zero men counts as dead
 * even while his unit is still listed, because DeleteEmptyUnits has not swept it yet.
 *
 * @param r          Region to search; nullptr yields false.
 * @param mayor_num  Unit number the quest recorded as its issuer.
 */
static bool has_living_mayor(const ARegion *r, int mayor_num) {
    if (!r) return false;
    for (const auto o : r->objects) {
        for (const auto u : o->units) {
            if (u->type == U_MAYOR && u->num == mayor_num && u->GetMen() > 0)
                return true;
        }
    }
    return false;
}

/**
 * @brief Removes LOCAL quests that ran out their TTL or whose issuing mayor is gone.
 *
 * Runs from PostProcessTurn, after every player action and after AdjustCityMons,
 * so a quest completed in the turn its mayor died has already been paid out (debt
 * credited to the faction) before this sweep erases it. A replacement mayor is a
 * new unit with a new number and does not inherit his predecessor's quests.
 *
 * Only the quests are erased. Faction quest_debts are never touched: the debt is
 * owed per region and a later mayor of the same hall honours it.
 *
 * The per-quest removal lines are gone: the turn's single [quest] summary line
 * (LogLocalQuestSummary) reports these counts instead.
 *
 * @return How many quests were removed for each reason this sweep.
 * @note Quests without an issuer unit (issuer_unit < 0) are left to the TTL rule.
 * @see QUEST_SYSTEM_ALGORITHM.md section 11, Game::LogLocalQuestSummary
 */
Game::LocalQuestSweep Game::ExpireLocalQuests() {
    LocalQuestSweep sweep;
    int turn = TurnNumber();
    // The issuer's region, or nullptr when the recorded number is out of range.
    const auto issuer_region_of = [this](const Quest& q) -> ARegion * {
        if (q.issuer_region < 0 || static_cast<size_t>(q.issuer_region) >= regions.size())
            return nullptr;
        return regions.GetRegion(q.issuer_region);
    };

    vector<pair<shared_ptr<Quest>, bool>> to_erase;   // {quest, orphaned}
    for (const auto& q : quests) {
        if (q->scope != Quest::SCOPE_LOCAL) continue;
        if (q->expires_turn > 0 && turn >= q->expires_turn) {
            to_erase.emplace_back(q, false);
            continue;
        }
        if (q->issuer_unit < 0) continue;
        if (!has_living_mayor(issuer_region_of(*q), q->issuer_unit))
            to_erase.emplace_back(q, true);
    }
    for (auto& [q, orphaned] : to_erase) {
        if (orphaned) {
            sweep.orphaned++;
        } else {
            sweep.expired++;
            if (q->subtype == Quest::LOCAL_DELIVER && q->delivery_item >= 0)
                delivery_closed_this_turn.emplace(q->issuer_region, q->delivery_item);
        }
        quests.erase_with_cleanup(q, &factions);
    }
    return sweep;
}

/**
 * @brief Writes the one aggregate [quest] line for this turn.
 *
 * New quests are counted from `created_turn`, which every creation path stamps
 * (fill pass, starter Town Hall pass and the handoff waves), so nothing has to
 * be accumulated across calls and no counter is kept between turns. Dungeon
 * bounties, a subset of LOCAL_LAIR_CLEAR, are reported apart from lairs. The
 * sweep counts come from this turn's ExpireLocalQuests result; `active` is the
 * LOCAL board as it stands after the starter pass.
 *
 * @param sweep Counts returned by the turn's ExpireLocalQuests call.
 * @param turn  Current turn number.
 */
void Game::LogLocalQuestSummary(const LocalQuestSweep& sweep, int turn) const {
    int new_by_subtype[Quest::LOCAL_BUILD_STRUCTURE + 1] = {};
    int new_dungeons = 0;
    int active = 0;
    for (const auto& q : quests) {
        if (q->scope != Quest::SCOPE_LOCAL) continue;
        active++;
        if (q->created_turn != turn) continue;
        if (q->subtype >= 0 && q->subtype <= Quest::LOCAL_BUILD_STRUCTURE)
            new_by_subtype[q->subtype]++;
        if (q->subtype == Quest::LOCAL_LAIR_CLEAR && q->building < 0)
            new_dungeons++;
    }
    // Dungeons are a subset of LOCAL_LAIR_CLEAR; report them apart from lairs.
    const int new_lairs =
        new_by_subtype[Quest::LOCAL_LAIR_CLEAR] - new_dungeons;

    logger::write("[quest] turn=" + to_string(turn) +
                  " new[hunt=" + to_string(new_by_subtype[Quest::LOCAL_HUNT]) +
                  " lair=" + to_string(new_lairs) +
                  " dungeon=" + to_string(new_dungeons) +
                  " road=" + to_string(new_by_subtype[Quest::LOCAL_BUILD_ROAD]) +
                  " tower=" + to_string(new_by_subtype[Quest::LOCAL_BUILD_TOWER]) +
                  " inn=" + to_string(new_by_subtype[Quest::LOCAL_BUILD_INN]) +
                  " structure=" + to_string(new_by_subtype[Quest::LOCAL_BUILD_STRUCTURE]) +
                  " hall=" + to_string(new_by_subtype[Quest::LOCAL_BUILD_TOWN_HALL]) + "]" +
                  " expired=" + to_string(sweep.expired) +
                  " orphaned=" + to_string(sweep.orphaned) +
                  " active=" + to_string(active));
}

// ---------------------------------------------------------------------------
// GenerateTownHallQuestForMayor — starter Town Hall construction bounty.
// ---------------------------------------------------------------------------

/**
 * @brief Issues the standalone "build the Town Hall" quest for a settlement that has none.
 *
 * A settlement without any O_TOWN_HALL object (completed or still under
 * construction) offers exactly one indefinite construction bounty. The mayor
 * stands outdoors in that case, so the normal city-key (I_CORNUCOPIA) gate of
 * the regular quest board does not apply: this quest is issued without it.
 *
 * The quest is standalone — it does not count against the board's active cap,
 * category quotas or the per-turn limit — and has no TTL (expires_turn == 0).
 * It persists while the hall is under construction, is paid exactly once to the
 * builder who finishes it, and is otherwise removed by the orphan sweep when the
 * issuing mayor dies. A fully demolished hall therefore allows a fresh quest
 * next turn.
 *
 * @param city  Settlement region the quest belongs to (must have a town).
 * @param mayor Living U_MAYOR standing in @p city.
 * @note Consumes no RNG, so the rest of turn processing keeps its RNG stream.
 * @see Game::GenerateLocalQuestsForMayor, QuestList::check_town_hall_quest
 */
void Game::GenerateTownHallQuestForMayor(ARegion *city, Unit *mayor) {
    if (!city->town) return;
    if (!mayor || mayor->type != U_MAYOR || mayor->GetMen() <= 0) return;
    // The issuer must stand outdoors: with no hall object present, the dummy
    // object is the only place a mayor can be.
    Object *outdoor = city->GetDummy();
    if (!outdoor || mayor->object != outdoor) return;

    // Any hall object blocks the offer, including one still under construction.
    for (const auto o : city->objects)
        if (o->type == O_TOWN_HALL) return;

    // One quest per settlement: never duplicate while it is still active.
    for (const auto& q : quests) {
        if (q->scope == Quest::SCOPE_LOCAL &&
            q->subtype == Quest::LOCAL_BUILD_TOWN_HALL &&
            q->issuer_region == city->num)
            return;
    }

    auto q           = make_shared<Quest>();
    q->num           = questseq++;
    q->scope         = Quest::SCOPE_LOCAL;
    q->subtype       = Quest::LOCAL_BUILD_TOWN_HALL;
    q->tokens        = ruleset_config().quests.generation.town_hall_tokens;
    q->issuer_unit   = mayor->num;
    q->issuer_region = city->num;
    q->created_turn  = TurnNumber();
    q->expires_turn  = 0;            // indefinite: completion or mayor death ends it
    q->target        = -1;
    q->regionnum     = city->num;    // the hall must rise in the issuer's settlement
    q->building      = O_TOWN_HALL;
    q->regionname    = city->town->name;
    quests.push_back(q);
}

// ---------------------------------------------------------------------------
// GenerateLocalQuestsForMayor — fill the ordinary board of one mayor.
// ---------------------------------------------------------------------------

// Returns the race item with the highest token value in the unit, or -1.
static int best_hunt_tokens_race(Unit *u) {
    int best_tok  = 0;
    int best_race = -1;
    for (const auto& ht : hunt_targets) {
        if (u->items.GetNum(ht.race_item) > 0 && ht.tokens > best_tok) {
            best_tok  = ht.tokens;
            best_race = ht.race_item;
        }
    }
    return best_race;
}

// Removes and returns a random element among the given indices of the pool.
static QuestCandidate take_candidate(vector<QuestCandidate>& pool,
                                     const vector<size_t>& indices) {
    const size_t which = indices[rng::get_random(static_cast<int>(indices.size()))];
    QuestCandidate c = pool[which];
    pool.erase(pool.begin() + static_cast<std::ptrdiff_t>(which));
    return c;
}

/// The active tool limit belongs to the settlement, not to an individual mayor.
static bool has_active_tool_delivery(const int region) {
    return std::any_of(quests.begin(), quests.end(), [region](const auto& q) {
        return q->scope == Quest::SCOPE_LOCAL && q->subtype == Quest::LOCAL_DELIVER &&
               q->issuer_region == region && IsDeliveryTool(q->delivery_item);
    });
}

static void collect_delivery_candidates(const Game& game, ARegion *city,
                                        const QuestDeliveryRules& rules, vector<QuestCandidate>& pool) {
    if (!city->town || rules.world.empty() || game.worldId == "none" ||
        std::string_view(game.worldId) != rules.world) return;

    const bool allow_tools = rules.tool_chance_pct > 0 && !has_active_tool_delivery(city->num);
    constexpr int excluded = ItemType::DISABLED | ItemType::NOMARKET |
                             ItemType::CANTGIVE | ItemType::NOTRANSPORT;
    for (int item = 0; item < NITEMS; ++item) {
        const auto& def = ItemDefs[item];
        if (!IsDeliveryItem(item) || (def.flags & excluded) || def.baseprice <= 0 ||
            (IsDeliveryTool(item) && !allow_tools) ||
            game.delivery_closed_this_turn.contains({city->num, item}) ||
            has_active_delivery_target(city->num, item)) continue;
        // M_BUY is the player's BUY: amount -1 means unlimited, not zero supply.
        if (std::any_of(city->markets.begin(), city->markets.end(), [item](const Market *market) {
            return market->item == item && market->type == Market::MarketType::M_BUY && market->amount != 0;
        })) continue;

        // SetupTradeMarkets' minimum starting BUY price is baseprice, not the current price.
        QuestCandidate c{ Quest::LOCAL_DELIVER, city, nullptr, rules.tokens };
        c.target_region = city->num;
        c.delivery_item = item;
        c.delivery_amount = IsDeliveryTool(item) ? rules.tool_batch :
            rules.batch_value / def.baseprice + (rules.batch_value % def.baseprice != 0);
        pool.push_back(c);
    }
}

static QuestCandidate take_delivery_candidate(const Game& game, int issuer_region,
                                              vector<QuestCandidate>& offers, const QuestDeliveryRules& rules) {
    // Pick the family first, then weight only its members by city history.
    // A single available family preserves the original RNG sequence.
    vector<size_t> goods, tools;
    for (size_t i = 0; i < offers.size(); ++i)
        (IsDeliveryTool(offers[i].delivery_item) ? tools : goods).push_back(i);
    const bool choose_tool = !tools.empty() && (goods.empty() || rng::get_random(100) < rules.tool_chance_pct);
    const auto& eligible = choose_tool ? tools : goods;
    size_t chosen = eligible.front();
    if (eligible.size() > 1) {
        const auto history = game.delivery_offer_history.find(issuer_region);
        const auto weight = [&](const QuestCandidate& c) {
            return history != game.delivery_offer_history.end() &&
                   std::find(history->second.begin(), history->second.end(), c.delivery_item) != history->second.end()
                   ? rules.recent_weight : rules.fresh_weight;
        };
        int total = 0;
        for (const size_t index : eligible) total += weight(offers[index]);
        int roll = rng::get_random(total);
        for (const size_t index : eligible) {
            roll -= weight(offers[index]);
            if (roll < 0) {
                chosen = index;
                break;
            }
        }
    }
    QuestCandidate c = offers[chosen];
    offers.erase(offers.begin() + static_cast<std::ptrdiff_t>(chosen));
    return c;
}

/**
 * @brief Collects every candidate the mayor's domain can offer.
 *
 * One pass over the domain gathers wandering monsters (LOCAL_HUNT), ordinary
 * lairs and dungeon bosses (LOCAL_LAIR_CLEAR), then the separate road, tower,
 * inn and structure-build searches. A candidate is dropped when an active quest
 * already targets it: kill targets are unique by unit number, build targets by
 * region and object type. Contests between mayors are resolved later, per
 * actual target, by arbitrate_targets().
 *
 * @param game   Game holding the regions and dungeon list.
 * @param city   Mayor's settlement.
 * @param domain Regions the mayor may draw from.
 * @param gen    Quest generation settings.
 * @return Candidate pool in deterministic collection order.
 */
static vector<QuestCandidate> collect_quest_candidates(Game& game, ARegion *city,
                                                       const set<int>& domain,
                                                       const QuestGenerationRules& gen) {
    vector<QuestCandidate> pool;

    for (int rnum : domain) {
        ARegion *r = game.regions.GetRegion(rnum);
        if (!r) continue;
        bool r_is_water = is_water_region(r);

        for (const auto o : r->objects) {
            if (o->type == O_DUNGEON_ENTRANCE) continue; // handled below

            if (o->type == O_DUMMY) {
                // Wandering monsters — each unit is a separate candidate.
                for (const auto u : o->units) {
                    if (u->faction->num != game.monfaction || u->GetSoldiers() == 0) continue;
                    if (is_active_kill_target(u->num)) continue;
                    int tok = best_hunt_tokens(u);
                    if (tok > 0)
                        pool.push_back({ Quest::LOCAL_HUNT, city, u, tok, -1, r->num,
                                         0, r_is_water });
                }
            } else {
                // Skip ships/fleets — their units can sail away, quest becomes unsatisfiable.
                if (ObjectDefs[o->type].flags & ObjectType::TRANSPORT) continue;
                if (o->IsFleet()) continue;
                // Lairs and other stationary objects — best unit per object.
                Unit *best_unit = nullptr;
                int   best_tok  = 0;
                for (const auto u : o->units) {
                    if (u->faction->num != game.monfaction || u->GetSoldiers() == 0) continue;
                    if (is_active_kill_target(u->num)) continue;
                    int tok = best_hunt_tokens(u);
                    if (tok > best_tok) { best_tok = tok; best_unit = u; }
                }
                if (best_unit)
                    pool.push_back({ Quest::LOCAL_LAIR_CLEAR, city, best_unit, best_tok,
                                     o->type, r->num, 0, r_is_water });
            }
        }

        // LOCAL_LAIR_CLEAR — dungeon entrance (boss in dungeon level).
        for (const auto o : r->objects) {
            if (o->type != O_DUNGEON_ENTRANCE || o->incomplete > 0) continue;

            for (const auto& d : game.activeDungeons) {
                if (d.entrance_object_num != o->num) continue;
                if (d.surface_region_num  != r->num)  continue;

                const auto& td = DungeonTypeDefs[(int)d.type];
                int turns_to_close = (d.spawn_turn + td.max_lifetime_turns) - game.TurnNumber();
                if (turns_to_close < gen.dungeon_min_turns_left) break;

                int dtok = 0;
                for (const auto& lt : lair_targets) {
                    if (lt.object_type  != O_DUNGEON_ENTRANCE) continue;
                    if (lt.dungeon_type != static_cast<int>(d.type)) continue;
                    dtok = lt.tokens;
                    break;
                }
                if (dtok == 0) continue;

                Unit *boss = nullptr;
                for (int dn : d.room_nums) {
                    ARegion *dr = game.regions.GetRegion(dn);
                    if (!dr) continue;
                    for (const auto dobj : dr->objects) {
                        for (const auto du : dobj->units) {
                            if (du->items.GetNum(td.boss_kill_item) > 0 &&
                                !is_active_kill_target(du->num)) {
                                boss = du; break;
                            }
                        }
                        if (boss) break;
                    }
                    if (boss) break;
                }
                if (boss) {
                    // The entrance is sealed and deleted when the dungeon enters
                    // DYING, so a new bounty cannot outlive its target.
                    int dungeon_expires = d.spawn_turn + td.max_lifetime_turns;
                    // Encode dungeon type as -(type+1) to distinguish from ObjectDefs indices.
                    pool.push_back({ Quest::LOCAL_LAIR_CLEAR, city, boss, dtok,
                                     -(static_cast<int>(d.type) + 1), r->num, dungeon_expires,
                                     false, true /* is_dungeon */ });
                }
                break;
            }
        }
    }

    // LOCAL_DELIVER asks for goods in this settlement, not elsewhere in its domain.
    collect_delivery_candidates(game, city, gen.delivery, pool);

    // LOCAL_BUILD_ROAD candidates.
    // BFS finds all settlements at radius road_search_min..road_search_max.
    // For each, the full path is reconstructed via parent links. We walk from city and
    // find the FIRST MISSING road segment. Quest: build that specific segment.
    // If all segments are already built toward a settlement, no quest for that direction.
    {
        int mayor_level = city->level->levelType;
        auto bfs = bfs_with_first_dir(city, mayor_level, gen.road_search_max);

        // Collect (dist, settlement) pairs, nearest first; region number breaks
        // distance ties so the collection order is reproducible across runs.
        vector<pair<int, ARegion *>> settlement_cands;
        for (auto& [rnum, entry] : bfs) {
            if (entry.dist < gen.road_search_min) continue;
            ARegion *r = game.regions.GetRegion(rnum);
            if (r && r->town) settlement_cands.push_back({entry.dist, r});
        }
        sort(settlement_cands.begin(), settlement_cands.end(),
             [](const pair<int, ARegion *>& a, const pair<int, ARegion *>& b) {
                 if (a.first != b.first) return a.first < b.first;
                 return a.second->num < b.second->num;
             });

        set<int> dirs_proposed;  // one quest per outgoing direction from city
        for (auto& [dist, dest] : settlement_cands) {
            int first_dir = bfs[dest->num].first_dir;
            if (first_dir < 0) continue;
            if (dirs_proposed.count(first_dir)) continue;

            // Reconstruct path: list of (region_arrived_at, direction_used_from_previous).
            vector<pair<ARegion *, int>> path;
            {
                int cur_num = dest->num;
                while (cur_num != city->num) {
                    auto it = bfs.find(cur_num);
                    if (it == bfs.end() || it->second.parent_num < 0) break;
                    ARegion *cr = game.regions.GetRegion(cur_num);
                    path.push_back({cr, it->second.dir_from_parent});
                    cur_num = it->second.parent_num;
                }
                reverse(path.begin(), path.end());
            }
            if (path.empty()) continue;

            // Walk path from city: find first missing road segment.
            // Each hex-to-hex connection requires TWO road objects: the departure
            // road (O_ROADSE in build_r) AND the arrival road (O_ROADNW in step_r).
            // Check both sides in order so we propose the logically earlier segment.
            ARegion *build_r = city;
            int      build_d = -1;
            for (auto& [step_r, step_d] : path) {
                // Departure side: does build_r have a road toward step_r?
                int rt_dep = build_r->GetRoadDirection(step_d);
                bool dep_has = false;
                for (const auto o : build_r->objects)
                    if (o->type == rt_dep) { dep_has = true; break; }
                if (!dep_has) { build_d = step_d; break; }

                // Arrival side: does step_r have the complementary road back?
                int opp_d   = (step_d + 3) % NDIRS;
                int rt_arr  = step_r->GetRoadDirection(opp_d);
                bool arr_has = false;
                for (const auto o : step_r->objects)
                    if (o->type == rt_arr) { arr_has = true; break; }
                if (!arr_has) { build_r = step_r; build_d = opp_d; break; }

                build_r = step_r;
            }
            if (build_d < 0) continue;  // road fully built to this settlement

            int road_type = build_r->GetRoadDirection(build_d);
            // One quest per segment: region plus direction (encoded in the type).
            if (has_active_build_target(build_r->num, road_type)) continue;

            dirs_proposed.insert(first_dir);
            std::string dname = dest->town ? dest->town->name : dest->name;
            QuestCandidate cand;
            cand.subtype       = Quest::LOCAL_BUILD_ROAD;
            cand.region        = city;
            cand.target        = nullptr;
            cand.tokens        = gen.road_tokens;
            cand.lair_type     = road_type;     // road object type (O_ROADN etc.)
            cand.target_region = build_r->num;  // region where road needs to be built
            cand.dest_name     = dname;         // destination settlement name for description
            pool.push_back(cand);
        }
    }

    // LOCAL_BUILD_TOWER candidates — land regions in domain without any tower (O_TOWER or O_MTOWER),
    // complete or incomplete. One candidate per eligible region.
    for (int rnum : domain) {
        ARegion *r = game.regions.GetRegion(rnum);
        if (!r || is_water_region(r)) continue;
        if (has_active_build_target(rnum, O_TOWER)) continue;
        bool has_tower = false;
        for (const auto o : r->objects) {
            if (o->type == O_TOWER || o->type == O_MTOWER) { has_tower = true; break; }
        }
        if (has_tower) continue;
        pool.push_back({ Quest::LOCAL_BUILD_TOWER, city, nullptr, gen.tower_tokens,
                         O_TOWER, rnum, 0, false, false });
    }

    // LOCAL_BUILD_INN candidates — land regions in domain without any inn,
    // complete or incomplete. Water regions (ocean/lake) are skipped because
    // BUILD is forbidden in ocean and inns are not allowed in lakes.
    // One candidate per eligible region.
    for (int rnum : domain) {
        ARegion *r = game.regions.GetRegion(rnum);
        if (!r || is_water_region(r)) continue;
        if (has_active_build_target(rnum, O_INN)) continue;
        bool has_inn = false;
        for (const auto o : r->objects) {
            if (o->type == O_INN) { has_inn = true; break; }
        }
        if (has_inn) continue;
        pool.push_back({ Quest::LOCAL_BUILD_INN, city, nullptr, gen.inn_tokens,
                         O_INN, rnum, 0, false, false });
    }

    // LOCAL_BUILD_STRUCTURE candidates — one per listed building and land region.
    // A production building is offered only where the hex itself produces the
    // resource it aids (ObjectDefs[building].productionAided); a settlement-only
    // building (Caravanserai) only inside a settlement. A finished or unfinished
    // object of the same type closes the region, and a site that already carries
    // a bounty for the same type is never offered a second one.
    for (int rnum : domain) {
        ARegion *r = game.regions.GetRegion(rnum);
        if (!r || is_water_region(r)) continue;
        for (const StructureRule& rule : structure_rules) {
            const int building = rule.building;
            if (ObjectDefs[building].flags & ObjectType::DISABLED) continue;
            // BUILD itself requires an enterable object with a construction item.
            if (!(ObjectDefs[building].flags & ObjectType::CANENTER)) continue;
            // The item id is the construction material. I_WOOD_OR_STONE (-2) is
            // the shared "wood or stone" pseudo-item and is valid; any other
            // negative value means the building has no construction item.
            const int material = ObjectDefs[building].item;
            if (material < 0 && material != I_WOOD_OR_STONE) continue;
            if ((ObjectDefs[building].flags & ObjectType::SETTLEMENT_ONLY) && !r->town) continue;
            const int aided = ObjectDefs[building].productionAided;
            if (aided >= 0 && r->produces_item(aided) <= 0) continue;
            if (has_object_of_type(r, building)) continue;
            if (has_active_build_target(rnum, building)) continue;
            pool.push_back({ Quest::LOCAL_BUILD_STRUCTURE, city, nullptr,
                             gen.structure_tokens, building, rnum, 0, false, false });
        }
    }

    return pool;
}

/**
 * @brief Creates one ordinary LOCAL quest from a candidate and appends it.
 *
 * Shared by the fill pass and the handoff pass so every quest gets its fields,
 * TTL and dungeon-expiry clamp from one place. The candidate carries everything
 * target-specific; the issuing mayor supplies his unit number and settlement.
 *
 * @param game Game owning the quest id sequence.
 * @param e    Issuing mayor's entry (settlement and mayor pointer).
 * @param c    Candidate to turn into a quest.
 * @param turn Current turn, used for created_turn and the TTL base.
 */
static void create_local_quest(Game& game, const QuestMayorEntry& e,
                               const QuestCandidate& c, int turn) {
    const QuestGenerationRules& gen = ruleset_config().quests.generation;
    ARegion *city  = e.city;
    Unit    *mayor = e.mayor;

    int ttl = gen.build_ttl;
    if (c.subtype == Quest::LOCAL_HUNT)
        ttl = gen.hunt_ttl;
    else if (c.subtype == Quest::LOCAL_LAIR_CLEAR)
        ttl = c.is_dungeon ? gen.dungeon_ttl : gen.lair_ttl;
    else if (c.subtype == Quest::LOCAL_BUILD_STRUCTURE)
        ttl = gen.structure_ttl;
    else if (c.subtype == Quest::LOCAL_DELIVER)
        ttl = gen.delivery.ttl;

    auto q           = make_shared<Quest>();
    q->num           = game.questseq++;
    q->scope         = Quest::SCOPE_LOCAL;
    q->subtype       = c.subtype;
    q->tokens        = c.tokens;
    q->issuer_unit   = mayor->num;
    q->issuer_region = c.region->num;
    q->created_turn  = turn;
    q->building      = c.lair_type;      // road/lair type (>=0), or -(dungeon_type+1) (<0)
    q->regionnum     = c.target_region;  // destination or region where target lives
    q->expires_turn  = turn + ttl;

    // Mayor's settlement name — used in completion event messages.
    std::string mayor_settlement = city->town ? city->town->name : city->name;

    if (c.subtype == Quest::LOCAL_DELIVER) {
        q->regionnum       = -1; // The delivery objective has no separate site.
        q->delivery_item   = c.delivery_item;
        q->delivery_amount = c.delivery_amount;
        q->regionname      = mayor_settlement;
    } else if (c.subtype == Quest::LOCAL_BUILD_ROAD) {
        q->target     = -1;
        q->regionname = c.dest_name;  // destination settlement (for description)
    } else if (c.subtype == Quest::LOCAL_BUILD_TOWER ||
               c.subtype == Quest::LOCAL_BUILD_INN ||
               c.subtype == Quest::LOCAL_BUILD_STRUCTURE) {
        q->target     = -1;
        q->regionname = mayor_settlement;  // issuer settlement (for event)
    } else if (c.subtype == Quest::LOCAL_HUNT) {
        q->target         = c.target->num;
        q->target_monster = best_hunt_tokens_race(c.target);
        q->regionname     = mayor_settlement;
    } else {
        // LOCAL_LAIR_CLEAR (dungeon or simple lair).
        q->target     = c.target->num;
        q->regionname = mayor_settlement;
        if (c.dungeon_expires > 0)
            q->expires_turn = min(q->expires_turn, c.dungeon_expires);
    }

    quests.push_back(q);
    if (c.subtype == Quest::LOCAL_DELIVER) {
        auto& history = game.delivery_offer_history[city->num];
        std::erase(history, c.delivery_item);
        history.push_back(c.delivery_item);
        if (history.size() > MAX_DELIVERY_OFFER_HISTORY) history.erase(history.begin());
    }
}

/**
 * @brief Chooses the infrastructure group and the candidate set for the next pick.
 *
 * The five groups are drawn by weight (quests.generation.infra_group_weights).
 * A group with no candidate in this pass hands its weight to the others: the
 * roll is taken over the weights of the available groups only, so the relative
 * shares of the rest are unchanged. Inside the chosen group the least-used type
 * goes next — tower or inn by subtype count, a structure by building-type count —
 * and equal counts are broken randomly rather than by list position.
 *
 * A structure pick additionally prefers a hex without another structure bounty
 * of the same mayor, because two identical bounties per hex are never useful;
 * when every candidate hex is already used, the full set stays available.
 *
 * @param candidates Infrastructure candidates of the mayor.
 * @param mayor_num  Issuing mayor, used to count his active quests.
 * @param gen        Generation settings holding the group weights.
 * @return Indices into @p candidates to choose from; empty when the pool cannot
 *         offer an infrastructure quest at all.
 */
static vector<size_t> pick_infrastructure(const vector<QuestCandidate>& candidates,
                                          int mayor_num,
                                          const QuestGenerationRules& gen) {
    const auto group_of = [](const QuestCandidate& c) -> int {
        if (c.subtype == Quest::LOCAL_BUILD_STRUCTURE) return structure_group_of(c.lair_type);
        if (c.subtype == Quest::LOCAL_BUILD_ROAD) return INFRA_ROADS;
        return INFRA_TOWER_INN;  // watchtower and inn
    };

    std::array<vector<size_t>, NINFRA_GROUPS> groups;
    for (size_t i = 0; i < candidates.size(); i++)
        groups[group_of(candidates[i])].push_back(i);

    // Weighted draw over the available groups; missing groups pass their weight on.
    vector<int> available;
    for (int g = 0; g < NINFRA_GROUPS; g++)
        if (!groups[g].empty()) available.push_back(g);
    if (available.empty()) return {};

    int total_weight = 0;
    for (const int g : available) total_weight += max(0, gen.infra_group_weights[g]);

    int group = -1;
    if (available.size() == 1) {
        group = available[0];  // nothing to draw between
    } else if (total_weight > 0) {
        int roll = rng::get_random(total_weight);
        for (const int g : available) {
            if (gen.infra_group_weights[g] <= 0) continue;
            if (roll < gen.infra_group_weights[g]) { group = g; break; }
            roll -= gen.infra_group_weights[g];
        }
    }
    if (group < 0) {
        // Every available weight is zero: fall back to a uniform draw.
        group = available[rng::get_random(static_cast<int>(available.size()))];
    }

    if (group == INFRA_ROADS) return groups[INFRA_ROADS];

    if (group == INFRA_TOWER_INN) {
        // Least-used subtype first; equal counts are broken randomly.
        int best_count = INT_MAX;
        vector<int> ties;
        for (const int st : { static_cast<int>(Quest::LOCAL_BUILD_TOWER),
                              static_cast<int>(Quest::LOCAL_BUILD_INN) }) {
            bool present = false;
            for (const size_t i : groups[group])
                if (candidates[i].subtype == st) { present = true; break; }
            if (!present) continue;
            const int count = active_infra_of_subtype(mayor_num, st);
            if (count < best_count) {
                best_count = count;
                ties.assign(1, st);
            } else if (count == best_count) {
                ties.push_back(st);
            }
        }
        if (ties.empty()) return {};
        const int subtype = ties.size() == 1
            ? ties[0]
            : ties[rng::get_random(static_cast<int>(ties.size()))];
        vector<size_t> idx;
        for (const size_t i : groups[group])
            if (candidates[i].subtype == subtype) idx.push_back(i);
        return idx;
    }

    // Structure group: least-used building type first, then a fresh hex.
    map<int,int> active_by_type;  // building -> active quests of the mayor
    for (const size_t i : groups[group])
        active_by_type.emplace(candidates[i].lair_type,
                               active_structure_of_building(mayor_num,
                                                            candidates[i].lair_type));
    int best_count = INT_MAX;
    for (const auto& entry : active_by_type)
        best_count = min(best_count, entry.second);
    vector<int> ties;
    for (const auto& [building, count] : active_by_type)
        if (count == best_count) ties.push_back(building);
    if (ties.empty()) return {};
    const int building = ties.size() == 1
        ? ties[0]
        : ties[rng::get_random(static_cast<int>(ties.size()))];

    vector<size_t> all, fresh;
    for (const size_t i : groups[group]) {
        if (candidates[i].lair_type != building) continue;
        all.push_back(i);
        if (!has_active_structure_in_region(mayor_num, candidates[i].target_region))
            fresh.push_back(i);
    }
    return fresh.empty() ? all : fresh;
}

/**
 * @brief Fills one mayor's ordinary board for this turn.
 *
 * The settlement tier sets the active cap (4/6/8), the per-turn limit (2/2/3),
 * the hard combat ceiling and the soft quota of every other category. Economy
 * can offer deliveries where enabled; Missions has no objective yet. The same
 * board selection and overflow rules apply to every eligible category.
 *
 * Each category prefers the lowest active/quota ratio. The first round adds at
 * most one quest to every available category; once each has one, later picks
 * may add a second (max_new_per_category). Combat is the only hard ceiling.
 * A dungeon is offered on at most one dungeon_draw_pct draw per eligible combat
 * pick: a failed draw with no ordinary target ends combat for the pass rather
 * than re-rolling or forcing the dungeon, and it never blocks infrastructure.
 * Ineligible water targets are removed before the draw. Infrastructure draws
 * its group by weight (pick_infrastructure): roads, watchtower/inn, the six
 * production buildings, stables/oasis and temple/caravanserai. Inside the group
 * the least-used type goes next, and a structure build prefers a fresh hex.
 *
 * Existing quests are left untouched: their expiry and target survive a tier
 * change, and they keep blocking duplicate targets.
 *
 * The per-turn bookings live on @p e, so the handoff waves that run afterwards
 * continue under the same caps instead of starting a fresh allowance.
 *
 * The dungeon roll has one extra effect: a failed draw records its dungeon
 * targets in @p failed_dungeon_draws, so no later proposer re-rolls or force-
 * posts them this turn. A dungeon the pass never got to roll stays unmarked and
 * may still be offered to another mayor, whose own draw then applies.
 *
 * @param game                Game owning regions, dungeons and the quest id sequence.
 * @param e                   Mayor's pass entry; its pool is consumed by the picks.
 * @param failed_dungeon_draws Dungeon targets whose 25% draw already failed this
 *                             turn, or nullptr when no handoff follows.
 */
static void issue_quests(Game& game, QuestMayorEntry& e,
                         set<QuestTargetKey> *failed_dungeon_draws = nullptr) {
    Unit *mayor = e.mayor;
    const QuestGenerationRules& gen = ruleset_config().quests.generation;
    const int tier_index = e.tier;
    const QuestTierRules& tier = gen.tier[tier_index];
    BoardUsage& usage = e.usage;

    // Only an invested mayor speaks for the town. The cornucopia is his seal of
    // office, handed over by AdjustCityMon the turn after he takes the hall, so a
    // mayor who has just replaced a killed predecessor issues nothing until the
    // town has formally installed him.
    if (mayor->items.GetNum(I_CORNUCOPIA) == 0) return;

    if (usage.active >= tier.active_cap || tier.new_per_turn <= 0) return;

    vector<QuestCandidate>& pool = e.pool;
    if (pool.empty()) return;

    // One indexed pool per category: every category uses the same quota and
    // round rules, and a future subtype only needs a candidate in its pool.
    vector<QuestCandidate> by_cat[Quest::NCATEGORIES];
    for (auto& c : pool) {
        const Quest::Category cat = Quest::category_of(c.subtype);
        if (cat == Quest::CATEGORY_STANDALONE) continue;
        by_cat[cat].push_back(std::move(c));
    }
    pool.clear();

    // One call consumes this candidate set under the turn's shared allowance.
    // Turn processing calls it once for the mayor's own pool and once per
    // handoff wave for the incoming set; tests and tools call it once per
    // simulated turn.
    const int turn = game.TurnNumber();
    bool combat_blocked = false;  // a dungeon draw found nothing acceptable

    const auto quota_of = [&tier](const Quest::Category cat) -> int {
        switch (cat) {
            case Quest::CATEGORY_COMBAT:         return tier.combat_cap;
            case Quest::CATEGORY_INFRASTRUCTURE: return tier.infra_cap;
            case Quest::CATEGORY_ECONOMY:        return tier.economy_cap;
            case Quest::CATEGORY_MISSIONS:       return tier.missions_cap;
            default:                             return 0;
        }
    };
    const auto dungeon_available = [&]() {
        return usage.dungeon < tier.dungeon_cap
            && e.new_dungeons < gen.max_new_dungeons;
    };
    const auto category_available = [&](const Quest::Category cat) {
        if (cat == Quest::CATEGORY_STANDALONE) return false;
        if (by_cat[cat].empty()) return false;
        if (cat == Quest::CATEGORY_COMBAT) {
            if (combat_blocked) return false;
            if (usage.category(cat) >= tier.combat_cap) return false;
            if (!dungeon_available()) {
                // With the dungeon subset closed only ordinary targets remain.
                for (const auto& c : by_cat[cat])
                    if (!c.is_dungeon) return true;
                return false;
            }
        }
        return true;
    };

    constexpr Quest::Category cat_order[] = {
        Quest::CATEGORY_COMBAT, Quest::CATEGORY_INFRASTRUCTURE,
        Quest::CATEGORY_ECONOMY, Quest::CATEGORY_MISSIONS,
    };

    while (usage.active < tier.active_cap && e.new_this_run < tier.new_per_turn) {
        // First round: one new quest per available category with targets. Once
        // every available category has one, later picks may add a second.
        bool unstarted = false;
        for (const Quest::Category cat : cat_order)
            if (category_available(cat) && e.new_by_category[cat] == 0)
                unstarted = true;
        const int per_category_limit = unstarted ? 1 : gen.max_new_per_category;

        // Lowest active/quota ratio wins; ties keep the fixed category order.
        Quest::Category chosen = Quest::CATEGORY_STANDALONE;
        bool have_choice = false;
        int  best_ratio  = INT_MAX;

        for (const Quest::Category cat : cat_order) {
            if (!category_available(cat)) continue;
            if (e.new_by_category[cat] >= per_category_limit) continue;

            const int quota = quota_of(cat);
            const int ratio = quota > 0 ? usage.category(cat) * 1000 / quota : INT_MAX;
            if (!have_choice || ratio < best_ratio) {
                chosen      = cat;
                best_ratio  = ratio;
                have_choice = true;
            }
        }

        if (!have_choice) break;

        QuestCandidate c{ Quest::LOCAL_HUNT, e.city, nullptr, 0 };
        if (chosen == Quest::CATEGORY_COMBAT) {
            vector<size_t> ordinary_idx, dungeon_idx;
            const bool dungeon_ok = dungeon_available();
            for (size_t i = 0; i < by_cat[chosen].size(); i++) {
                if (!by_cat[chosen][i].is_dungeon) { ordinary_idx.push_back(i); continue; }
                if (dungeon_ok) dungeon_idx.push_back(i);
            }

            bool take_dungeon = false;
            if (!dungeon_idx.empty()) {
                // One dungeon_draw_pct draw per eligible combat pick. A failed
                // draw with no ordinary target ends combat for this pass: no
                // retry, no forced dungeon, and infrastructure keeps its turn.
                take_dungeon = rng::get_random(100) < gen.dungeon_draw_pct;
                if (!take_dungeon && failed_dungeon_draws) {
                    // A failed roll is final for these targets this turn: no
                    // later proposer may re-roll them or force a post.
                    for (const size_t i : dungeon_idx)
                        failed_dungeon_draws->insert(target_key(by_cat[chosen][i]));
                }
            }
            const vector<size_t>& from = take_dungeon ? dungeon_idx : ordinary_idx;
            if (from.empty()) {
                // Nothing acceptable behind this draw. Do not roll again this
                // pass: repeated rolls would be a disguised forced fill.
                combat_blocked = true;
                continue;
            }
            c = take_candidate(by_cat[chosen], from);
        } else if (chosen == Quest::CATEGORY_INFRASTRUCTURE) {
            // Weighted group draw, then the least-used type inside the group.
            // The picker reads the quest list, so a quest issued earlier in this
            // pass already counts toward its type.
            vector<size_t> idx = pick_infrastructure(by_cat[chosen], mayor->num, gen);
            if (idx.empty()) break;
            c = take_candidate(by_cat[chosen], idx);
        } else if (chosen == Quest::CATEGORY_ECONOMY) {
            auto& offers = by_cat[chosen];
            // Other mayors and earlier picks can claim a good or fill the city's tool slot.
            const bool tool_taken = has_active_tool_delivery(e.city->num);
            std::erase_if(offers, [tool_taken](const QuestCandidate& offer) {
                return (tool_taken && IsDeliveryTool(offer.delivery_item)) ||
                       is_claimed_target(target_key(offer));
            });
            if (offers.empty()) continue;
            c = take_delivery_candidate(game, e.city->num, offers, gen.delivery);
        } else {
            vector<size_t> idx;
            for (size_t i = 0; i < by_cat[chosen].size(); i++) idx.push_back(i);
            c = take_candidate(by_cat[chosen], idx);
        }

        // Re-check targets that may have been claimed earlier in this pass.
        if (is_claimed_target(target_key(c))) continue;
        // Ocean quest cap: at most 1 per mayor. Ineligible water candidates are
        // filtered before the draw; this is the belt-and-braces check.
        if (c.target && c.is_ocean && e.ocean_active >= 1) continue;

        create_local_quest(game, e, c, turn);

        // Update the counters so the next pick sees the new state. The new
        // quest is already in the quest list, so the type rotation reads it
        // there and must not count it again.
        usage.count(chosen, c.is_dungeon);
        e.new_this_run++;
        e.new_by_category[chosen]++;
        if (c.is_dungeon) e.new_dungeons++;

        if (c.target && c.is_ocean) {
            // One water bounty per mayor: remaining water targets are no longer
            // eligible for this pass and must not consume later draws.
            e.ocean_active++;
            std::erase_if(by_cat[Quest::CATEGORY_COMBAT],
                          [](const QuestCandidate& x) { return x.is_ocean; });
        }
        if (c.is_dungeon &&
            (e.new_dungeons >= gen.max_new_dungeons ||
             usage.dungeon >= tier.dungeon_cap)) {
            // The dungeon allowance for this pass is spent; ordinary combat and
            // every other category stay available.
            std::erase_if(by_cat[Quest::CATEGORY_COMBAT],
                          [](const QuestCandidate& x) { return x.is_dungeon; });
        }
    }
}

/**
 * @brief Removes candidates the mayor cannot accept in this pass.
 *
 * Capacity is checked per category, not per hex: a mayor whose combat board is
 * full loses his monsters but keeps competing for building sites, so a full
 * neighbour never blocks a target another mayor can still post. The dungeon
 * subset and the water cap are filtered here as well; this keeps ineligible
 * water targets away from the dungeon draw instead of wasting a roll on them.
 *
 * @param pool         Candidate pool of the mayor (modified in place).
 * @param tier         Limits of the mayor's settlement tier.
 * @param usage        Current active board of the mayor.
 * @param ocean_active Active water quests already issued by the mayor.
 */
static void filter_pool_by_capacity(vector<QuestCandidate>& pool,
                                    const QuestTierRules& tier,
                                    const BoardUsage& usage,
                                    const int ocean_active) {
    const bool combat_full  =
        usage.category(Quest::CATEGORY_COMBAT) >= tier.combat_cap;
    const bool dungeon_full = usage.dungeon >= tier.dungeon_cap;

    std::erase_if(pool, [&](const QuestCandidate& c) {
        if (Quest::category_of(c.subtype) == Quest::CATEGORY_COMBAT && combat_full)
            return true;
        if (c.is_dungeon && dungeon_full)
            return true;
        if (c.target && c.is_ocean && ocean_active >= 1)
            return true;
        return false;
    });
}

/**
 * @brief Builds the generation record of one mayor.
 *
 * "Eligible" means the mayor may post new quests this pass: he holds the city
 * key, his board is below the active cap of his tier and his tier allows at
 * least one new quest. Only eligible mayors build a pool, so a full or
 * uninvested mayor never blocks a target from a neighbour; the pool itself is
 * filtered by per-category capacity before any arbitration.
 *
 * @param game  Game owning the regions.
 * @param city  Mayor's settlement.
 * @param mayor Living U_MAYOR of @p city.
 * @return Entry with a domain, distance map and filtered pool when eligible,
 *         an empty entry otherwise.
 */
static QuestMayorEntry make_mayor_entry(Game& game, ARegion *city, Unit *mayor) {
    const QuestGenerationRules& gen = ruleset_config().quests.generation;
    QuestMayorEntry e;
    e.city  = city;
    e.mayor = mayor;
    e.tier  = quest_tier(city);
    e.usage = board_usage(mayor->num);
    const QuestTierRules& tier = gen.tier[e.tier];
    e.eligible = mayor->items.GetNum(I_CORNUCOPIA) > 0
              && e.usage.active < tier.active_cap
              && tier.new_per_turn > 0;
    if (e.eligible) {
        e.domain = game.ComputeMayorDomain(city);
        e.dist   = region_bfs_dist(city);
        e.pool   = collect_quest_candidates(game, city, e.domain, gen);
        e.ocean_active = active_ocean_quests(game, mayor->num);
        filter_pool_by_capacity(e.pool, tier, e.usage, e.ocean_active);
    }
    return e;
}

/// Mayors standing in a completed Town Hall, gathered in region order.
static vector<QuestMayorEntry> gather_quest_mayors(Game& game) {
    vector<QuestMayorEntry> mayors;
    for (const auto r : game.regions) {
        for (const auto o : r->objects) {
            if (o->type != O_TOWN_HALL || o->incomplete > 0) continue;
            for (const auto u : o->units) {
                if (u->type != U_MAYOR || u->GetMen() <= 0) continue;
                mayors.push_back(make_mayor_entry(game, r, u));
                break;  // one mayor per hall
            }
        }
    }
    return mayors;
}

/**
 * @brief Records every eligible mayor's offer of each unique target.
 *
 * Built before arbitration prunes the pools: each target keeps the ordered list
 * of mayors whose own pool proposed it, closest first with ties going to the
 * lower city region number — the same order the arbitrator uses to name the
 * owner. The handoff pass reads that list to offer a target its owner left
 * unposted to the next eligible proposer, without re-collecting candidates.
 *
 * Each offer keeps its proposer's own candidate copy: a road segment shared by
 * two cities may be described toward a different destination from each side.
 *
 * @param mayors Pass entries; only eligible mayors contribute.
 * @return Target key -> ordered offers, iterated in deterministic key order.
 */
static map<QuestTargetKey, TargetProposal>
snapshot_target_proposals(const vector<QuestMayorEntry>& mayors) {
    map<QuestTargetKey, TargetProposal> proposals;
    for (size_t i = 0; i < mayors.size(); i++) {
        const QuestMayorEntry& e = mayors[i];
        if (!e.eligible) continue;
        set<QuestTargetKey> seen;  // one offer per mayor per target
        for (const auto& c : e.pool) {
            const QuestTargetKey key = target_key(c);
            if (!seen.insert(key).second) continue;
            proposals[key].offers.push_back({ i, c });
        }
    }

    const auto distance_to = [&mayors](const size_t i, const int region) {
        const auto it = mayors[i].dist.find(region);
        return it == mayors[i].dist.end() ? INT_MAX : it->second;
    };
    for (auto& [key, proposal] : proposals) {
        const int region = key.region;
        sort(proposal.offers.begin(), proposal.offers.end(),
             [&mayors, &distance_to, region](const TargetOffer& a, const TargetOffer& b) {
                 const int da = distance_to(a.mayor, region);
                 const int db = distance_to(b.mayor, region);
                 if (da != db) return da < db;
                 return mayors[a.mayor].city->num < mayors[b.mayor].city->num;
             });
    }
    return proposals;
}

/**
 * @brief Offers targets their owner did not post to the next ranked proposer.
 *
 * The fill pass can end with a target still free: its owner's per-turn
 * allowance, a category allowance or the active cap can run out before the
 * target is drawn. The target is then offered to its next proposer in the same
 * closest-first order (BFS distance, ties to the lower city region number),
 * during the same turn.
 *
 * The handoff runs in waves. Each wave gives every unclaimed target one chance
 * at its next untried proposer, then calls the ordinary issue_quests() for each
 * receiving mayor with that wave's incoming candidates. The allocator therefore
 * keeps its own two-round and least-filled category selection, its 25% dungeon
 * draw, and the per-turn bookings left by the fill pass — no allocation logic is
 * duplicated here. A target posted by the wave is dropped; any other advances to
 * the next proposer on the next wave, so every (target, proposer) pair is tried
 * at most once, rank 0 being the fill pass itself.
 *
 * A dungeon whose 25% draw failed is in @p failed_dungeon_draws and is never
 * offered again this turn. A dungeon the owner never got to roll (his board was
 * full) stays eligible: the receiving mayor makes his own draw under his own
 * caps. Every wave strictly increases the rank of at least one target, so the
 * loop terminates even when domains overlap in a ring.
 *
 * @param game                Game owning the quest id sequence.
 * @param mayors              Pass entries; their bookings are updated in place.
 * @param proposals           Ranked offers snapshotted before arbitration pruned them.
 * @param failed_dungeon_draws Dungeon targets already rejected by a failed draw.
 */
static void handoff_unclaimed_targets(Game& game, vector<QuestMayorEntry>& mayors,
                                      const map<QuestTargetKey, TargetProposal>& proposals,
                                      set<QuestTargetKey>& failed_dungeon_draws) {
    // Rank 0 was the fill pass's own attempt (the arbitrator's owner); the
    // handoff starts at rank 1 and advances one proposer per wave.
    map<QuestTargetKey, size_t> next_rank;
    for (const auto& entry : proposals)
        next_rank[entry.first] = 1;

    for (;;) {
        map<size_t, vector<QuestCandidate>> wave;  // mayor index -> incoming candidates
        for (const auto& [key, proposal] : proposals) {
            size_t& rank = next_rank[key];
            if (rank >= proposal.offers.size()) continue;   // no proposer left
            if (is_claimed_target(key)) continue;           // already posted
            if (failed_dungeon_draws.count(key)) continue;  // a failed roll is final
            const TargetOffer& offer = proposal.offers[rank++];
            wave[offer.mayor].push_back(offer.candidate);
        }
        if (wave.empty()) break;

        for (auto& [index, pool] : wave) {
            QuestMayorEntry& e = mayors[index];
            e.pool = std::move(pool);
            issue_quests(game, e, &failed_dungeon_draws);
            // issue_quests may return before consuming the pool (board full);
            // the leftovers move to the next proposer on the next wave.
            e.pool.clear();
        }
    }
}

/**
 * @brief Fills one mayor's ordinary board (standalone entry point).
 *
 * Kept as the API used by tests and tools. It builds the same candidate pools
 * and runs the same closest-mayor arbitration as the batch pass, so a repeated
 * call is order-independent: the closest eligible proposer wins a contested
 * target whichever mayor is visited first. No handoff runs here — a target this
 * mayor cannot post stays free rather than moving to a neighbour.
 *
 * @param city  Mayor's settlement.
 * @param mayor Living U_MAYOR with the city key.
 * @see Game::GenerateLocalQuestsForAllMayors
 */
void Game::GenerateLocalQuestsForMayor(ARegion *city, Unit *mayor) {
    if (!city || !mayor) return;

    vector<QuestMayorEntry> mayors = gather_quest_mayors(*this);
    auto self = find_if(mayors.begin(), mayors.end(),
                        [mayor](const QuestMayorEntry& e) { return e.mayor == mayor; });
    if (self == mayors.end()) {
        // A caller may pass a mayor who is not inside a completed hall.
        mayors.push_back(make_mayor_entry(*this, city, mayor));
        self = mayors.end() - 1;
    }

    arbitrate_targets(mayors);
    issue_quests(*this, *self);
}

/**
 * @brief Fills the ordinary board of every invested mayor in a completed Town Hall.
 *
 * Gathers the mayors first and builds every candidate pool once, then
 * arbitrates per actual target, so a monster, dungeon boss or building site
 * reachable from two cities is posted by the closest eligible mayor only. Ties
 * go to the lower city region number. The visit order therefore cannot change
 * the outcome.
 *
 * A target its owner cannot fit into this turn's board is offered to its next
 * ranked proposer (handoff_unclaimed_targets), including a dungeon the owner
 * was too full to roll. A dungeon whose 25% draw failed is never re-offered, so
 * no draw is repeated and no dungeon is forced.
 *
 * @note The starter Town Hall quest is issued by a separate pass and never
 *       competes for these targets.
 */
void Game::GenerateLocalQuestsForAllMayors() {
    vector<QuestMayorEntry> mayors = gather_quest_mayors(*this);
    if (mayors.empty()) return;

    // Snapshot before arbitration prunes the pools and the fill pass consumes
    // them: the handoff needs every proposer, not only the winner.
    const map<QuestTargetKey, TargetProposal> proposals =
        snapshot_target_proposals(mayors);

    arbitrate_targets(mayors);
    // Shared across the fill pass and every handoff wave: once a dungeon draw
    // fails for a target this turn, no proposer may take it.
    set<QuestTargetKey> failed_dungeon_draws;
    for (auto& e : mayors) {
        if (!e.eligible) continue;
        issue_quests(*this, e, &failed_dungeon_draws);
    }

    handoff_unclaimed_targets(*this, mayors, proposals, failed_dungeon_draws);
}
