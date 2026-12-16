#include "quests.h"
#include "events.h"
#include "gamedata.h"
#include "game.h"
#include "object.h"
#include "aregion.h"
#include "quest_data.h"
#include "rng.hpp"
#include "logger.hpp"
#include <iterator>
#include <limits>
#include <memory>

QuestList quests;

Quest::Quest()
{
    type = -1;
    target = -1;
    objective.type = -1;
    objective.num = 0;
    building = -1;
    regionnum = -1;
    regionname = "-";
}

Quest::~Quest()
{
    rewards.clear();
}

std::string Quest::get_rewards()
{
    std::string quest_rewards;
    bool first = true;

    quest_rewards = "Quest rewards: ";

    if (rewards.size() == 0) {
        return quest_rewards + "none.";
    }

    for(auto i: rewards) {
        if (!first) quest_rewards += ", ";
        first = false;
        quest_rewards += item_string(i.type, i.num);
    }
    quest_rewards += ".";

    return quest_rewards;
}

// Quest save format v5.2.7: flat list of ints per quest, fixed field order.
// Legacy formats (< 5.2.7) are no longer supported — server migrated 2026-05-14.

static int read_quests_v527(QuestList& list, std::istream& f, ATL_VER engine_version);

int QuestList::read_quests(std::istream& f, ATL_VER engine_version)
{
    quests.clear();
    return read_quests_v527(*this, f, engine_version);
}

static int read_quests_v527(QuestList& list, std::istream& f, ATL_VER engine_version)
{
    int count;
    f >> count;
    logger::write("  Quest count: " + std::to_string(count));
    if (count < 0) return 0;

    while (count-- > 0) {
        auto q = std::make_shared<Quest>();
        f >> q->type;
        f >> q->num;
        f >> q->scope;
        f >> q->subtype;
        f >> q->tokens;
        f >> q->issuer_unit;
        f >> q->issuer_region;
        f >> q->created_turn;
        f >> q->expires_turn;
        f >> q->target_monster;
        f >> q->kills_so_far;
        f >> q->amount_so_far;
        f >> q->target;
        f >> q->regionnum;
        f >> q->building;
        // Do NOT add a building-encoding migration here. Dungeon LOCAL_LAIR_CLEAR
        // quests always use the -(index+1) encoding, so a positive `building` is
        // never a dungeon index — it's an ObjectDefs index (e.g. O_FLEET=1). A past
        // migration that flipped positive values mis-fired on pirate-fleet lair quests.
        // regionname persisted since 5.2.8; older saves leave the constructor default "-",
        // which Game::ReadGame migrates from issuer_region after both regions and quests load.
        if (engine_version >= MAKE_ATL_VER(5, 2, 8))
            std::getline(f >> std::ws, q->regionname);
        list.push_back(q);
    }

    int trailing;
    f >> trailing;  // sentinel
    return 1;
}

void QuestList::write_quests(std::ostream& f)
{
    f << quests.size() << '\n';
    for (auto q : quests) {
        f << q->type           << '\n';
        f << q->num            << '\n';
        f << q->scope          << '\n';
        f << q->subtype        << '\n';
        f << q->tokens         << '\n';
        f << q->issuer_unit    << '\n';
        f << q->issuer_region  << '\n';
        f << q->created_turn   << '\n';
        f << q->expires_turn   << '\n';
        f << q->target_monster << '\n';
        f << q->kills_so_far   << '\n';
        f << q->amount_so_far  << '\n';
        f << q->target         << '\n';
        f << q->regionnum      << '\n';
        f << q->building       << '\n';
        f << q->regionname     << '\n';
    }
    f << 0 << '\n';  // sentinel
}

std::string QuestList::distribute_rewards(Unit *u, std::shared_ptr<Quest> q)
{
    for(auto i: q->rewards) {
        u->items.SetNum(i.type, u->items.GetNum(i.type) + i.num);
        u->faction->DiscoverItem(i.type, 0, 1);
    }
    return q->get_rewards();
}

int QuestList::check_kill_target(Unit *u, ItemList& spoils, std::string *quest_rewards,
                                 int *out_issuer_region, Events *events,
                                 int *out_quest_num, std::string *out_unaware_msg,
                                 bool *out_global, int *out_tokens)
{
    for (auto q : quests) {
        bool match = false;
        if (q->subtype == Quest::LOCAL_HUNT ||
            q->subtype == Quest::LOCAL_LAIR_CLEAR ||
            q->subtype == Quest::GLOBAL_BOSS_HUNT) {
            match = (q->target == u->num);
        }
        if (!match) continue;

        // Inject I_BOUNTY tokens into battle spoils; Army::Win distributes them
        // among winners and credits quest_debts proportionally.
        spoils.SetNum(I_BOUNTY, spoils.GetNum(I_BOUNTY) + q->tokens);
        // q->regionname holds the mayor's settlement name (set at quest creation).
        // Pre-5.2.8 saves resurfaced as constructor default "-" before migration ran;
        // treat that sentinel the same as empty so the text never reads "of -".
        bool is_global = (q->subtype == Quest::GLOBAL_BOSS_HUNT);
        bool name_known = !q->regionname.empty() && q->regionname != "-";
        std::string settlement = name_known ? ("the mayor of " + q->regionname) : "the mayor";
        std::string token_str  = std::to_string(q->tokens) + " Bounty Token" +
                                 (q->tokens != 1 ? "s" : "");
        if (is_global) {
            *quest_rewards = "Global bounty completed: +" + token_str
                + ". Tokens may be redeemed at any Town Hall.";
        } else {
            *quest_rewards = "Bounty quest for " + settlement + " completed: +" + token_str + ".";
        }
        if (out_unaware_msg) {
            // Surprise-discovery wording for factions that never read the notice board.
            *out_unaware_msg = "Found a bounty notice on the slain creature - " +
                               (is_global ? std::string("any mayor")
                                          : settlement)
                               + " will pay " + token_str + " for this deed.";
        }
        if (out_issuer_region) *out_issuer_region = q->issuer_region;
        if (out_quest_num)     *out_quest_num     = q->num;
        if (out_global)        *out_global        = is_global;
        if (out_tokens)        *out_tokens        = q->tokens;

        // Gazette event — skip dungeon LOCAL_LAIR_CLEAR (BOSS_KILLED DungeonFact fires instead).
        bool is_dungeon = (q->subtype == Quest::LOCAL_LAIR_CLEAR && q->building < 0);
        if (events && !is_dungeon) {
            auto *f = new QuestCompletedFact();
            f->subtype     = q->subtype;
            f->target_name = u->name;
            f->settlement  = q->regionname;
            events->AddFact(f);
        }

        erase_with_cleanup(q);
        return 1;
    }
    return 0;
}

int QuestList::check_harvest_target(ARegion *r, int item, int harvested, int max, Unit *u, std::string *quest_rewards)
{
    for(auto q: quests) {
        if (q->type == Quest::HARVEST && q->regionnum == r->num && q->objective.type == item) {
            if (rng::get_random(max) < harvested) {
                *quest_rewards = distribute_rewards(u, q);
                erase(q); // this is safe since we immediately return and don't use the iterator again
                return 1;
            }
        }
    }
    return 0;
}

int QuestList::check_build_target(ARegion *r, int building, Unit *u, std::string *quest_rewards)
{
    for(auto q: quests) {
        if (q->type == Quest::BUILD && q->building == building && q->regionname == r->name) {
            *quest_rewards = distribute_rewards(u, q);
            erase(q); // this is safe since we immediately return and don't use the iterator again
            return 1;
        }
    }
    return 0;
}

int QuestList::check_road_quest(ARegion *r, int road_type, Unit *u, std::string *quest_rewards, ARegionList& regions, Events *events)
{
    std::shared_ptr<Quest> found;
    for (const auto& q : quests) {
        if (q->subtype != Quest::LOCAL_BUILD_ROAD) continue;
        if (q->regionnum != r->num) continue;
        if (q->building != road_type) continue;
        found = q;
        break;
    }
    if (!found) return 0;

    int tok = found->tokens;
    u->items.SetNum(I_BOUNTY, u->items.GetNum(I_BOUNTY) + tok);
    u->faction->DiscoverItem(I_BOUNTY, 0, 1);
    u->faction->quest_debts[found->issuer_region] += tok;

    // Find the mayor's settlement name from the issuer region.
    ARegion *ir = regions.GetRegion(found->issuer_region);
    std::string settlement = ir && ir->town ? ir->town->name : (ir ? ir->name : "unknown");

    if (quest_rewards) {
        if (!quest_rewards->empty()) *quest_rewards += " ";
        *quest_rewards += "Road quest for the mayor of " + settlement + " completed: +" +
                          std::to_string(tok) + " Bounty Token" + (tok != 1 ? "s" : "") + ".";
    }

    if (events) {
        auto *f = new QuestCompletedFact();
        f->subtype    = Quest::LOCAL_BUILD_ROAD;
        f->settlement = settlement;
        events->AddFact(f);
    }

    erase_with_cleanup(found);
    return 1;
}

int QuestList::check_tower_quest(ARegion *r, Unit *u, std::string *quest_rewards, ARegionList& regions, Events *events)
{
    std::shared_ptr<Quest> found;
    for (const auto& q : quests) {
        if (q->subtype != Quest::LOCAL_BUILD_TOWER) continue;
        if (q->regionnum != r->num) continue;
        found = q;
        break;
    }
    if (!found) return 0;

    int tok = found->tokens;
    u->items.SetNum(I_BOUNTY, u->items.GetNum(I_BOUNTY) + tok);
    u->faction->DiscoverItem(I_BOUNTY, 0, 1);
    u->faction->quest_debts[found->issuer_region] += tok;

    // q->regionname holds the mayor's settlement name (set at quest creation).
    // Pre-5.2.8 saves resurfaced as constructor default "-" before migration ran;
    // treat that sentinel the same as empty.
    std::string settlement = (found->regionname.empty() || found->regionname == "-")
                             ? "unknown" : found->regionname;

    if (quest_rewards) {
        if (!quest_rewards->empty()) *quest_rewards += " ";
        *quest_rewards += "Tower quest for the mayor of " + settlement + " completed: +" +
                          std::to_string(tok) + " Bounty Token" + (tok != 1 ? "s" : "") + ".";
    }

    if (events) {
        auto *f = new QuestCompletedFact();
        f->subtype    = Quest::LOCAL_BUILD_TOWER;
        f->settlement = settlement;
        events->AddFact(f);
    }

    erase_with_cleanup(found);
    return 1;
}

int QuestList::check_inn_quest(ARegion *r, Unit *u, std::string *quest_rewards, ARegionList& regions, Events *events)
{
    std::shared_ptr<Quest> found;
    for (const auto& q : quests) {
        if (q->subtype != Quest::LOCAL_BUILD_INN) continue;
        if (q->regionnum != r->num) continue;
        found = q;
        break;
    }
    if (!found) return 0;

    int tok = found->tokens;
    u->items.SetNum(I_BOUNTY, u->items.GetNum(I_BOUNTY) + tok);
    u->faction->DiscoverItem(I_BOUNTY, 0, 1);
    u->faction->quest_debts[found->issuer_region] += tok;

    // q->regionname holds the mayor's settlement name (set at quest creation).
    // Pre-5.2.8 saves resurfaced as constructor default "-" before migration ran;
    // treat that sentinel the same as empty.
    std::string settlement = (found->regionname.empty() || found->regionname == "-")
                             ? "unknown" : found->regionname;

    if (quest_rewards) {
        if (!quest_rewards->empty()) *quest_rewards += " ";
        *quest_rewards += "Inn quest for the mayor of " + settlement + " completed: +" +
                          std::to_string(tok) + " Bounty Token" + (tok != 1 ? "s" : "") + ".";
    }

    if (events) {
        auto *f = new QuestCompletedFact();
        f->subtype    = Quest::LOCAL_BUILD_INN;
        f->settlement = settlement;
        events->AddFact(f);
    }

    erase_with_cleanup(found);
    return 1;
}

int QuestList::check_town_hall_quest(ARegion *r, Unit *u, std::string *quest_rewards, ARegionList& regions, Events *events)
{
    std::shared_ptr<Quest> found;
    for (const auto& q : quests) {
        if (q->subtype != Quest::LOCAL_BUILD_TOWN_HALL) continue;
        if (q->regionnum != r->num) continue;
        found = q;
        break;
    }
    if (!found) return 0;

    // The starter quest pays the builder who finishes the hall. Awareness is not
    // required: the reward is for the deed, not for having read the notice board.
    int tok = found->tokens;
    u->items.SetNum(I_BOUNTY, u->items.GetNum(I_BOUNTY) + tok);
    u->faction->DiscoverItem(I_BOUNTY, 0, 1);
    u->faction->quest_debts[found->issuer_region] += tok;

    // q->regionname holds the settlement name (set at quest creation).
    std::string settlement = (found->regionname.empty() || found->regionname == "-")
                             ? "unknown" : found->regionname;

    if (quest_rewards) {
        if (!quest_rewards->empty()) *quest_rewards += " ";
        *quest_rewards += "Town Hall quest for the mayor of " + settlement + " completed: +" +
                          std::to_string(tok) + " Bounty Token" + (tok != 1 ? "s" : "") + ".";
    }

    if (events) {
        auto *f = new QuestCompletedFact();
        f->subtype    = Quest::LOCAL_BUILD_TOWN_HALL;
        f->quest_num  = found->num;
        f->settlement = settlement;
        events->AddFact(f);
    }

    erase_with_cleanup(found);
    return 1;
}

/**
 * @brief Pays a LOCAL_BUILD_STRUCTURE bounty when its building is finished.
 *
 * A structure quest names one site and one object type: the match is
 * `regionnum == r->num && building == building`, so the same structure raised in
 * another hex never claims the bounty. The hook is reached only when an object
 * goes from under construction to complete; maintenance of an already finished
 * building never gets here, so repair pays nothing.
 *
 * Payout follows the other build quests: tokens go straight to the completing
 * builder and become a debt of the issuing mayor's settlement. Awareness is not
 * required - the bounty is for the deed.
 *
 * @param r             Region where the structure was completed.
 * @param building      ObjectDefs index of the completed structure.
 * @param u             Unit that performed the final construction.
 * @param quest_rewards Appends the completion sentence to the builder's report.
 * @param regions       Region list, used to name the issuer settlement when the
 *                      stored regionname is missing (pre-5.2.8 saves).
 * @param events        Gazette sink; a QuestCompletedFact is added when non-null.
 * @return 1 when a quest was paid and removed, 0 when none matched.
 * @note The first faction to finish the structure wins the bounty; later
 *       completers in the same turn find no quest, as with the other builds.
 * @see check_road_quest, check_tower_quest, check_inn_quest, check_town_hall_quest
 */
int QuestList::check_structure_quest(ARegion *r, int building, Unit *u, std::string *quest_rewards, ARegionList& regions, Events *events)
{
    std::shared_ptr<Quest> found;
    for (const auto& q : quests) {
        if (q->subtype != Quest::LOCAL_BUILD_STRUCTURE) continue;
        if (q->regionnum != r->num) continue;
        if (q->building != building) continue;
        found = q;
        break;
    }
    if (!found) return 0;

    int tok = found->tokens;
    u->items.SetNum(I_BOUNTY, u->items.GetNum(I_BOUNTY) + tok);
    u->faction->DiscoverItem(I_BOUNTY, 0, 1);
    u->faction->quest_debts[found->issuer_region] += tok;

    // q->regionname holds the issuer settlement name; fall back to the issuer
    // region when it is missing (the "-" sentinel of pre-5.2.8 saves).
    ARegion *ir = regions.GetRegion(found->issuer_region);
    std::string settlement = (found->regionname.empty() || found->regionname == "-")
                             ? (ir && ir->town ? ir->town->name : (ir ? ir->name : "unknown"))
                             : found->regionname;

    if (quest_rewards) {
        if (!quest_rewards->empty()) *quest_rewards += " ";
        *quest_rewards += "Construction quest for the mayor of " + settlement + " completed: +" +
                          std::to_string(tok) + " Bounty Token" + (tok != 1 ? "s" : "") + ".";
    }

    if (events) {
        auto *f = new QuestCompletedFact();
        f->subtype       = Quest::LOCAL_BUILD_STRUCTURE;
        f->settlement    = settlement;
        f->building_name = (building >= 0 && building < NOBJECTS)
                           ? ObjectDefs[building].name : std::string("building");
        events->AddFact(f);
    }

    erase_with_cleanup(found);
    return 1;
}

int QuestList::check_visit_target(ARegion *r, Unit *u, std::string *quest_rewards)
{
    std::set<std::string> intersection;

    for(auto q: quests) {
        if (q->type != Quest::VISIT) continue;
        if (!q->destinations.count(r->name)) continue;
        for(const auto o : r->objects) {
            if (o->type == q->building) {
                u->visited.insert(r->name);
                intersection.clear();
                set_intersection(
                    q->destinations.begin(),
                    q->destinations.end(),
                    u->visited.begin(),
                    u->visited.end(),
                    inserter(intersection, intersection.begin()),
                    std::less<std::string>()
                );
                if (intersection.size() == q->destinations.size()) {
                    // This unit has visited the required buildings in all those regions, so they completed a quest
                    *quest_rewards = distribute_rewards(u, q);
                    erase(q); // this is safe since we immediately return and don't use the iterator again
                    return 1;
                }
            }
        }
    }
    return 0;
}

int QuestList::check_demolish_target(ARegion *r, int building, Unit *u, std::string *quest_rewards)
{
    for(auto q: quests) {
        if (q->type == Quest::DEMOLISH && q->regionnum == r->num && q->target == building) {
            *quest_rewards = distribute_rewards(u, q);
            erase(q); // this is safe since we immediately return and don't use the iterator again
            return 1;
        }
    }
    return 0;
}

std::vector<QuestList::CompletedDelivery> QuestList::resolve_delivery_attempts(
    ARegion& region, int turn, std::vector<DeliveryAttempt> attempts,
    std::list<Faction*>& factions)
{
    if (attempts.empty()) return {};

    std::set<Unit*> local_units;
    std::map<int, Unit*> mayors;
    for (const auto* object : region.objects) {
        for (auto* unit : object->units) {
            local_units.insert(unit);
            if (unit->type == U_MAYOR && unit->GetMen() > 0) {
                mayors.emplace(unit->num, unit);
            }
        }
    }

    std::erase_if(attempts, [&](const DeliveryAttempt& attempt) {
        return !local_units.contains(attempt.unit);
    });
    std::stable_sort(attempts.begin(), attempts.end(),
        [](const DeliveryAttempt& left, const DeliveryAttempt& right) {
            return left.unit->num < right.unit->num;
        });

    std::map<int, std::shared_ptr<Quest>> active_by_item;
    for (const auto& quest : quests) {
        if (quest->scope != Quest::SCOPE_LOCAL || quest->subtype != Quest::LOCAL_DELIVER ||
            quest->issuer_region != region.num || quest->created_turn >= turn ||
            quest->expires_turn <= 0 || quest->expires_turn < turn ||
            quest->delivery_item < 0 || quest->delivery_item >= NITEMS ||
            !(ItemDefs[quest->delivery_item].type & IT_TRADE) ||
            quest->delivery_amount <= 0 || quest->tokens <= 0) continue;

        // A malformed duplicate cannot be resolved by the item-only order.
        const auto [match, inserted] = active_by_item.emplace(quest->delivery_item, quest);
        if (!inserted) match->second.reset();
    }

    std::set<std::pair<int, int>> paid;
    std::map<int, std::shared_ptr<Quest>> successful;
    for (const auto& attempt : attempts) {
        Unit& unit = *attempt.unit;
        if (!unit.IsAlive() || !unit.faction) continue;

        const auto active = active_by_item.find(attempt.request.item);
        if (active == active_by_item.end() || !active->second) {
            unit.error("DELIVER: No active delivery quest for that item here.");
            continue;
        }
        const auto& quest = active->second;

        const auto mayor = mayors.find(quest->issuer_unit);
        if (mayor == mayors.end() || !mayor->second->faction) {
            unit.error("DELIVER: The issuing mayor is not available here.");
            continue;
        }
        Faction& faction = *unit.faction;
        if (mayor->second->faction->get_attitude(faction.num) < AttitudeType::NEUTRAL) {
            unit.error("DELIVER: The mayor refuses to deal with you.");
            continue;
        }
        const auto payment = std::make_pair(quest->num, faction.num);
        if (paid.contains(payment)) {
            unit.error("DELIVER: Your faction has already completed this delivery.");
            continue;
        }

        const int stock = unit.items.GetNum(quest->delivery_item);
        const int debit = GetDeliveryDebit(quest->delivery_amount, attempt.request.amount, stock);
        if (debit == 0) {
            unit.error("DELIVER: The full batch must be ordered and carried by this unit.");
            continue;
        }

        const int token_stock = unit.items.GetNum(I_BOUNTY);
        const auto debt = faction.quest_debts.find(quest->issuer_region);
        const int old_debt = debt == faction.quest_debts.end() ? 0 : debt->second;
        if (token_stock > std::numeric_limits<int>::max() - quest->tokens ||
            old_debt > std::numeric_limits<int>::max() - quest->tokens) {
            unit.error("DELIVER: The reward cannot be credited.");
            continue;
        }

        unit.items.SetNum(quest->delivery_item, stock - debit);
        unit.items.SetNum(I_BOUNTY, token_stock + quest->tokens);
        faction.DiscoverItem(I_BOUNTY, 0, 1);
        faction.quest_debts[quest->issuer_region] = old_debt + quest->tokens;
        unit.event("Delivers " + item_string(quest->delivery_item, debit) +
                   " to the mayor and receives " + item_string(I_BOUNTY, quest->tokens) + ".", "quest");

        paid.insert(payment);
        successful.emplace(quest->num, quest);
    }

    // Keep every successful quest open for other eligible factions in this phase.
    std::vector<CompletedDelivery> completed;
    completed.reserve(successful.size());
    for (const auto& [quest_num, quest] : successful) {
        completed.push_back({quest_num, quest->issuer_region,
                             quest->delivery_item, quest->delivery_amount});
        erase_with_cleanup(quest, &factions);
    }
    return completed;
}
