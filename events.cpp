#include "logger.hpp"
#include "events.h"
#include "dungeon.h"
#include "quests.h"
#include "gamedata.h"
#include "graphs.h"
#include "object.h"
#include "rng.hpp"

#include "external/nlohmann/json.hpp"
using json = nlohmann::json;

#include <map>
#include <queue>
#include <algorithm>

std::string townType(const int type) {
    switch (type) {
        case TOWN_VILLAGE: return "village";
        case TOWN_TOWN:    return "town";
        case TOWN_CITY:    return "city";
        default:           return "unknown";
    }
}

FactBase::~FactBase() {

}

void BattleSide::AssignUnit(Unit* unit) {
    this->factionName = unit->faction->name;
    this->factionNum = unit->faction->num;
    this->unitName = unit->name;
    this->unitNum = unit->num;
}

void BattleSide::AssignArmy(Army* army) {
    this->total = army->count;

    for (int i = 0; i < army->count; i++) {
        auto soldier = army->soldiers[i];

        bool lost = soldier->hits == 0;
        if (lost) this->lost++;

        ItemType& item = ItemDefs[soldier->race];

        if (item.flags & ItemType::MANPRODUCE) {
            this->fmi++;
            if (lost) this->fmiLost++;
            continue;
        }

        if (item.type & IT_UNDEAD) {
            this->undead++;
            if (lost) this->undeadLost++;
            continue;
        }

        if (item.type & IT_MONSTER && !(item.type & IT_UNDEAD)) {
            this->monsters++;
            if (lost) this->monstersLost++;
            continue;
        }

        auto unit = soldier->unit;
        if (unit == NULL) {
            continue;
        }

        auto type = unit->type;
        if (type == U_MAGE || type == U_GUARDMAGE || type == U_APPRENTICE) {
            this->mages++;
            if (lost) this->magesLost++;
        }
    }
}

const std::string EventLocation::GetTerrainName(const bool plural) {
    TerrainType &terrain = TerrainDefs[this->terrainType];
    auto terrainName = plural ? terrain.plural : terrain.name;
    return terrainName;
}

void populateSettlementLandmark(std::vector<Landmark> &landmarks, ARegion *reg, const int distance) {
    if (!reg->town) {
        return;
    }

    std::string name = reg->town->name;
    std::string title = townType(reg->town->TownType()) + " of " + name;

    landmarks.push_back({
        .type = events::LandmarkType::SETTLEMENT,
        .name = name,
        .title = title,
        .distance = distance,
        .weight = 10,
        .x = reg->xloc,
        .y = reg->yloc,
        .z = reg->zloc
    });
}

void populateRegionLandmark(std::vector<Landmark> &landmarks, ARegion *source, ARegion *reg, const int distance) {
    TerrainType& terrain = TerrainDefs[reg->type];
    int alias = terrain.similar_type;

    std::string name = reg->name;
    std::string sourceName = source->name;
    if (name == sourceName) {
        return;
    }

    std::string title = std::string(terrain.plural) + " of " + name;
    int weight = 1;

    events::LandmarkType type = events::LandmarkType::UNKNOWN;
    if (alias == R_MOUNTAIN) {
        type = events::LandmarkType::MOUNTAIN;
    }
    else if (alias == R_FOREST || alias == R_JUNGLE) {
        type = events::LandmarkType::FOREST;
    }
    else if (alias == R_VOLCANO) {
        type = events::LandmarkType::VOLCANO;
        weight = 2;
    }
    else if (alias == R_OCEAN) {
        type = name.ends_with("River") ? events::LandmarkType::RIVER : events::LandmarkType::OCEAN;
    }
    else if (name.ends_with("River")) {
        type = events::LandmarkType::FORD;
        weight = 2;
    }

    if (type == events::LandmarkType::UNKNOWN) {
        return;
    }

    landmarks.push_back({
        .type = type,
        .name = name,
        .title = title,
        .distance = distance,
        .weight = weight,
        .x = reg->xloc,
        .y = reg->yloc,
        .z = reg->zloc
    });
}

void populateForitifcationLandmark(std::vector<Landmark> &landmarks, ARegion *reg, const int distance) {
    int protect = 0;
    Object *building = NULL;

    for(const auto obj : reg->objects) {
        ObjectType& type = ObjectDefs[obj->type];

        if (type.flags & ObjectType::GROUP) {
            continue;
        }

        if (obj->IsFleet()) {
            continue;
        }

        if (protect >= type.protect) {
            continue;
        }

        protect = type.protect;
        building = obj;
    }

    if (!building) {
        return;
    }

    std::string name = building->name;
    std::string title = std::string(ObjectDefs[building->type].name) + " " + name;

    landmarks.push_back({
        .type = events::LandmarkType::FORTIFICATION,
        .name = name,
        .title = title,
        .distance = distance,
        .weight = 5,
        .x = reg->xloc,
        .y = reg->yloc,
        .z = reg->zloc
    });
}

bool compareLandmarks(const Landmark &first, const Landmark &second) {
    // Making this a bit more explicit since if you end up with 2 equidistant, equal weight landmarks, then
    // it will be arbitary which landmark is chosen based on the initial ordering in the vector being sorted,
    // which is based solely on an *unordered* map, which means the ordering is not guaranteed to be the same
    // across runs even with identical input since it's based on memory layout on the executing machine.

    // prefer shorter distances.
    if (first.distance != second.distance) {
        return first.distance < second.distance;
    }
    // prefer more weighty locales (citys > fortifications > volcano/river > other terrains)
    if (first.weight != second.weight) {
        return first.weight > second.weight;
    }
    // if everything else is equal, prefer one with the lower x coordinate
    if (first.x != second.x) {
        return first.x < second.x;
    }
    // If they are *still* equal, prefer the smaller y coordinate
    if (first.y != second.y) {
        return first.y < second.y;
    }
    // Finally, prefer the smaller z coordinate. Two landmarks at the same (x, y)
    // on different levels would otherwise compare equal, and since std::sort is
    // not stable, GetSignificantLandmark() could pick a different one from run to
    // run. Appending the level as the last key makes the ordering total.
    return first.z < second.z;
}

const EventLocation EventLocation::Create(ARegion* region) {
    EventLocation loc;

    loc.x = region->xloc;
    loc.y = region->yloc;
    loc.z = region->zloc;
    loc.terrainType = region->type;
    loc.province = region->name;

    if (region->town) {
        loc.settlement = region->town->name;
        loc.settlementType = region->town->TownType();
    }

    loc.landmarks = { };

    auto items = breadthFirstSearch(region, 4);
    for (auto &kv : items) {
        auto reg = kv.second.key;
        auto distance = kv.second.distance;

        populateSettlementLandmark(loc.landmarks, reg, distance);
        populateRegionLandmark(loc.landmarks, region, reg, distance);
        populateForitifcationLandmark(loc.landmarks, reg, distance);
    }

    std::sort(std::begin(loc.landmarks), std::end(loc.landmarks), compareLandmarks);

    return loc;
}

const Landmark* EventLocation::GetSignificantLandmark() {
    if (this->landmarks.empty()) {
        return NULL;
    }

    return &(this->landmarks.at(0));
}

std::string nearest_settlement_title(ARegion *r, const int radius) {
    // Mirrors EventLocation::Create's landmark pass so the chosen settlement (and
    // the way ties break) matches battle reports exactly. Only settlement
    // landmarks are kept; sorting the full set first is unnecessary because
    // compareLandmarks is a total order and non-settlement entries never change
    // the relative order of the settlements. Deterministic: breadthFirstSearch,
    // populateSettlementLandmark and compareLandmarks use no RNG.
    std::vector<Landmark> settlements;
    auto items = breadthFirstSearch(r, radius);
    for (auto &kv : items) {
        auto reg = kv.second.key;
        auto distance = kv.second.distance;
        populateSettlementLandmark(settlements, reg, distance);
    }

    if (settlements.empty()) {
        return "";
    }

    std::sort(std::begin(settlements), std::end(settlements), compareLandmarks);
    return settlements.front().title;
}


/////-----


Events::Events() {
}

Events::~Events() {
    for (auto &fact : this->facts) {
        delete fact;
    }

    this->facts.clear();
}

void Events::AddFact(FactBase *fact) {
    this->facts.push_back(fact);
}

bool compareEvents(const Event &first, const Event &second) {
    // return true if first should go before second
    return first.score > second.score;
}

std::list<std::string> wrapText(std::string input, std::size_t width) {
    std::size_t curpos = 0;
    std::size_t nextpos = 0;

    std::list<std::string> lines;
    std::string substr = input.substr(curpos, width + 1);

    while (substr.length() == width + 1 && (nextpos = substr.rfind(' ')) != input.npos) {
        lines.push_back(input.substr(curpos, nextpos));

        curpos += nextpos + 1;
        substr = input.substr(curpos, width + 1);
    }

    if (curpos != input.length()) {
        lines.push_back(input.substr(curpos, input.npos));
    }

    return lines;
}

std::string makeLine(std::size_t width, bool odd, std::string text)  {
    std::string line = (odd ? "( " : " )");

    std::size_t left = (width - text.size()) / 2;

    while (line.size() < left) line += ' ';
    line += text;
    while (line.size() < (width - 2)) line += ' ';

    line += (odd ? " )" : "(");
    line += "\n";

    return line;
}

std::string Events::Write(std::string worldName, std::string month, int year) {
    std::list<Event> events;

    for (auto &fact : this->facts) {
        fact->GetEvents(events);
    }

    std::map<EventCategory, std::vector<Event>> categories;
    for (auto &event : events) {
        if (categories.find(event.category) == categories.end()) {
            std::vector<Event> list = {};
            categories.insert(std::pair<EventCategory, std::vector<Event>>(event.category, list));
        }

        categories[event.category].push_back(event);
    }

    std::string text =  "   _.-=-._.-=-._.-=-._.-=-._.-=-._.-=-._.-=-._.-=-._.-=-._.-=-._.-=-._.-=-._\n";
                text += ".----      - ---     --     ---   -----   - --       ----  ----   -     ----.\n";
                text += " )                                                                         (\n";

    std::list<std::string> lines;
    for (auto &cat : categories) {
        auto list = cat.second;

        std::sort(list.begin(), list.end(), compareEvents);
        list.resize(std::min((int) list.size(), 10));

        int n = std::min((int) list.size(), rng::get_random(3) + 3);
        while (n-- > 0) {
            int i = rng::get_random(list.size());

            if (lines.size() > 0) {
                lines.push_back("");
                lines.push_back(".:*~*:._.:*~*:._.:*~*:.");
                lines.push_back("");
            }

            auto tmp = wrapText(list[i].text, 65);
            for (auto &line : tmp) {
                lines.push_back(line);
            }

            list.erase(list.begin() + i);
        }
    }

    bool noNews = lines.size() == 0;

    lines.push_front("");
    lines.push_front(month + ", Year " + std::to_string(year));
    lines.push_front(worldName + " Events");

    if (noNews) {
        lines.push_back("--== Nothing mentionable happened in the world this month ==--");
    }

    if (lines.size() % 2) {
        lines.push_back("");
    }

    int n = 3;
    for (auto &line : lines) {
        text += makeLine(77, (n++) % 2, line);
    }

    text += "(__       _       _       _       _       _       _       _       _       __)\n";
    text += "    '-._.-' (___ _) '-._.-' '-._.-' )     ( '-._.-' '-._.-' (__ _ ) '-._.-'\n";
    text += "            ( _ __)                (_     _)                (_ ___)\n";
    text += "            (__  _)                 '-._.-'                 (___ _)\n";
    text += "            '-._.-'                                         '-._.-'\n";

    return text;
}

AnnihilationFact::AnnihilationFact() {
    this->message = "";
}

AnnihilationFact::~AnnihilationFact() {
}

void AnnihilationFact::GetEvents(std::list<Event> &events) {
    events.push_back({
        .category = EventCategory::EVENT_ANNIHILATION,
        .score = 1000,
        .text = this->message
    });
}

AnomalyFact::AnomalyFact() {
    this->location = nullptr;
}

AnomalyFact::~AnomalyFact() {
}

void AnomalyFact::GetEvents(std::list<Event> &events) {
    events.push_back({
        .category = EventCategory::EVENT_ANOMALY,
        .score = 100,
        .text = "A strange anomaly was detected in region " + location->print() + "."
    });
}

// --- GuardAttitudeFact ---

static const std::vector<std::string> unfriendly_templates = {
    "By official decree of the City Guard, the faction known as {NAME} is henceforth "
    "declared persona non grata. Their protection within guarded settlements is revoked.",

    "Notice is hereby given: {NAME} has been placed on the City Guard's watch-list. "
    "Guard patrols will no longer answer their calls for aid.",

    "The gates of our cities grow cold. The City Guard has withdrawn its protection "
    "from {NAME}, who must now seek shelter at their own risk.",

    "Hear ye, hear ye! The City Guard announces that {NAME} is no longer under its "
    "protection. They walk the streets of our towns as strangers, not as guests.",

    "From this day forth, {NAME} shall receive no aid from the City Guard. "
    "Their conduct has earned them the status of unwelcome wanderers in our realm.",

    "The City Guard's ledger marks {NAME} as suspect. Citizens are advised: "
    "their protection at the city gates has been suspended."
};

static const std::vector<std::string> hostile_templates = {
    "WANTED: By order of the City Guard, {NAME} is declared an enemy of the realm! "
    "Their units may be attacked without consequence in any settlement under our "
    "protection. No mercy shall be shown.",

    "OUTLAWED! The City Guard has issued a warrant of aggression against {NAME}. "
    "All guard units are ordered to attack them on sight. Citizens in protected "
    "settlements are granted the right to defend themselves against their forces.",

    "A dark proclamation echoes through the city: {NAME} stands condemned by the "
    "City Guard. Their presence in guarded settlements is forbidden -- by sword if "
    "necessary. Any who strike them within our walls commit no crime.",

    "The drums of justice beat for {NAME}! Declared enemies of all guarded cities, "
    "they have forfeited their right to safety within our walls. The City Guard "
    "commands: drive them out, or cut them down.",

    "By solemn decree: {NAME} is branded outlaw. City guards are authorized -- nay, "
    "commanded -- to engage their forces within any settlement they patrol. "
    "Let no gate offer them shelter.",

    "The realm speaks with one voice: {NAME} is exiled and condemned. They shall "
    "find no sanctuary in our cities. Every sword arm in every guarded town "
    "is raised against them."
};

static std::string applyTemplate(const std::string &tmpl, const std::string &faction_name) {
    std::string text = tmpl;
    size_t pos;
    while ((pos = text.find("{NAME}")) != std::string::npos)
        text.replace(pos, 6, faction_name);
    return text;
}

GuardAttitudeFact::GuardAttitudeFact() : faction_num(0), new_attitude(AttitudeType::UNFRIENDLY) {}
GuardAttitudeFact::~GuardAttitudeFact() {}

void GuardAttitudeFact::GetEvents(std::list<Event> &events) {
    const auto &templates = (new_attitude == AttitudeType::HOSTILE)
        ? hostile_templates : unfriendly_templates;

    int idx = rng::get_random(templates.size());
    std::string text = applyTemplate(templates[idx], faction_name);

    events.push_back({
        .category = EVENT_GUARD_REPUTATION,
        .score = (new_attitude == AttitudeType::HOSTILE) ? 90 : 70,
        .text = text
    });
}

// --- JSON output ---

static std::string categoryToString(EventCategory cat) {
    switch (cat) {
        case EVENT_BATTLE:             return "battle";
        case EVENT_CITY_CAPTURE:       return "city_capture";
        case EVENT_MONSTER_HUNT:       return "monster_hunt";
        case EVENT_MONSTER_AGGRESSION: return "monster_aggression";
        case EVENT_ASSASSINATION:      return "assassination";
        case EVENT_ANNIHILATION:       return "annihilation";
        case EVENT_ANOMALY:            return "anomaly";
        case EVENT_GUARD_REPUTATION:   return "guard_reputation";
        case EVENT_SETTLEMENT_STATS:   return "settlement_stats";
        case EVENT_PIRATE_SIGHTING:    return "pirate_sighting";
        case EVENT_DUNGEON:            return "dungeon";
        case EVENT_VILLAGE_FOUNDED:    return "village_founded";
        case EVENT_QUEST_COMPLETED:    return "quest_completed";
        default:                       return "unknown";
    }
}

std::string Events::WriteJSON(std::string worldName, std::string month, int year,
                              std::vector<std::pair<int,std::string>> wanted,
                              std::vector<std::string> pirate_context,
                              std::vector<std::string> monster_raid_context) {
    std::list<Event> events;
    for (auto &fact : this->facts) {
        fact->GetEvents(events);
    }

    // Group by category, sort by score descending, cap at 10 per category
    std::map<EventCategory, std::vector<Event>> categories;
    for (auto &event : events) {
        categories[event.category].push_back(event);
    }

    json j;
    j["world"] = worldName;
    j["month"] = month;
    j["year"]  = year;

    json eventArray = json::array();
    for (auto &cat : categories) {
        auto list = cat.second;
        std::sort(list.begin(), list.end(), compareEvents);
        bool uncapped = (cat.first == EVENT_PIRATE_SIGHTING || cat.first == EVENT_DUNGEON);
        if (!uncapped && (int)list.size() > 10) list.resize(10);

        for (auto &e : list) {
            json item;
            item["category"] = categoryToString(e.category);
            item["text"]     = e.text;
            if (!e.subtype.empty())
                item["subtype"] = e.subtype;
            if (!e.highlight.empty())
                item["highlight"] = e.highlight;
            eventArray.push_back(item);
        }
    }
    j["events"] = eventArray;

    json wantedArray = json::array();
    for (auto &w : wanted) {
        json item;
        item["faction_num"]  = w.first;
        item["faction_name"] = w.second;
        wantedArray.push_back(item);
    }
    j["wanted"] = wantedArray;

    // Pirate activity context for AI gazette generation.
    // All elite events (named ships) + random fill from regular, capped at 15.
    // Empty array when no pirate activity occurred this turn.
    json pirateArray = json::array();
    for (const auto &s : pirate_context)
        pirateArray.push_back(s);
    j["pirate_context"] = pirateArray;

    // Building raids by monsters other than pirates (the behemoth trample), capped at 15.
    // Empty array when no such raid happened this turn.
    json raidArray = json::array();
    for (const auto &s : monster_raid_context)
        raidArray.push_back(s);
    j["monster_raid_context"] = raidArray;

    return j.dump(2);
}

// --- SettlementStatsFact ---

SettlementStatsFact::SettlementStatsFact() {}
SettlementStatsFact::~SettlementStatsFact() {}

void SettlementStatsFact::GetEvents(std::list<Event> &events) {
    std::string text = "World Census: The realm harbors ";
    text += std::to_string(total_settlements);
    text += " settlement";
    if (total_settlements != 1) text += "s";
    text += " (";
    text += std::to_string(surface_settlements);
    text += " on the surface).";

    if (!top_owners.empty()) {
        text += " Leading controllers:";
        int rank = 1;
        for (const auto& o : top_owners) {
            text += " ";
            text += std::to_string(rank++);
            text += ". ";
            text += o.faction_name;
            text += " (";
            text += std::to_string(o.total);
            text += ":";
            if (o.cities > 0) {
                text += " ";
                text += std::to_string(o.cities);
                text += (o.cities == 1 ? " city" : " cities");
            }
            if (o.towns > 0) {
                text += " ";
                text += std::to_string(o.towns);
                text += (o.towns == 1 ? " town" : " towns");
            }
            if (o.villages > 0) {
                text += " ";
                text += std::to_string(o.villages);
                text += (o.villages == 1 ? " village" : " villages");
            }
            text += ").";
        }
    }

    events.push_back({
        .category = EVENT_SETTLEMENT_STATS,
        .score = 2000,
        .text = text
    });
}

// --- PirateSightingFact ---

void PirateSightingFact::GetEvents(std::list<Event> &events) {
    std::string text = "The " + vessel_label + " ";
    text += ship_name;
    text += " under ";
    text += captain_name;
    text += " was last sighted in the ";
    text += terrain_name;
    text += " of ";
    text += region_name;
    if (!near_settlement.empty()) {
        text += ", near the ";
        text += near_settlement;
    }
    text += ".";
    events.push_back({
        .category = EVENT_PIRATE_SIGHTING,
        .score = 50,
        .text = text
    });
}

// --- VillageFoundedFact ---

static const std::vector<std::string> village_founded_templates = {
    "The settlement of {VILLAGE} has been founded in the {TERRAIN} of {REGION} by {FACTION}.",
    "A new village, {VILLAGE}, rises in the {TERRAIN} of {REGION} under the banner of {FACTION}.",
    "Pioneers of {FACTION} have established {VILLAGE} amidst the {TERRAIN} of {REGION}.",
    "Word reaches us that {FACTION} has founded {VILLAGE} in the {TERRAIN} of {REGION}.",
    "The {TERRAIN} of {REGION} welcomes a new settlement: {VILLAGE}, founded by {FACTION}.",
};

void VillageFoundedFact::GetEvents(std::list<Event> &events) {
    int idx = rng::get_random(village_founded_templates.size());
    std::string text = village_founded_templates[idx];
    auto replace = [&](const std::string &key, const std::string &val) {
        size_t pos;
        while ((pos = text.find(key)) != std::string::npos)
            text.replace(pos, key.size(), val);
    };
    replace("{VILLAGE}", village_name);
    replace("{FACTION}", faction_name);
    replace("{TERRAIN}", terrain_name);
    replace("{REGION}",  region_name);
    events.push_back({
        .category = EVENT_VILLAGE_FOUNDED,
        .score = 60,
        .text = text
    });
}

// --- DungeonFact ---

static const std::vector<std::string> dungeon_spawn_templates = {
    "An entrance to {DUNGEON} has opened near {REGION}. Strange creatures stir within.",
    "Travelers near {REGION} speak of a way into {DUNGEON} -- dark corridors, foul sounds, and the stench of death.",
    "An entrance to {DUNGEON} has been found near {REGION}. None who entered have returned to tell the tale.",
    "Adventurers near {REGION} report a way into {DUNGEON}. Proceed with caution.",
};

static const std::vector<std::string> dungeon_boss_killed_templates = {
    "The master of {DUNGEON} in {REGION} has fallen. The entrance from the surface is sealed.",
    "Distant tremors shake {REGION} as the guardian of {DUNGEON} falls. The entrance seals shut.",
    "The guardian of {DUNGEON} is dead. The entrance in {REGION} is sealed.",
    "The entrance to {DUNGEON} in {REGION} sealed when its guardian was slain.",
};

static const std::vector<std::string> dungeon_collapsing_templates = {
    "The last passages of {DUNGEON} in {REGION} have collapsed.",
    "Vast rumbling echoes near {REGION} as what remained of {DUNGEON} crumbles to dust.",
    "The earth swallows what remained of {DUNGEON} in {REGION}.",
    "With a final roar, the last passages of {DUNGEON} near {REGION} cave in forever.",
};

static const std::vector<std::string> dungeon_decaying_templates = {
    "The entrance to {DUNGEON} near {REGION} has stood unchallenged for too long and seals itself.",
    "The entrance to {DUNGEON} in {REGION} has sealed as its time ran out.",
    "The entrance to {DUNGEON} in {REGION} has sealed. Those still inside must leave through the Exit.",
    "Age claims {DUNGEON} near {REGION}. The entrance crumbles shut.",
};

static std::string applyDungeonTemplate(const std::string &tmpl,
                                        const std::string &dungeon,
                                        const std::string &region) {
    std::string text = tmpl;
    size_t pos;
    while ((pos = text.find("{DUNGEON}")) != std::string::npos)
        text.replace(pos, 9, dungeon);
    while ((pos = text.find("{REGION}")) != std::string::npos)
        text.replace(pos, 8, region);
    return text;
}

void DungeonFact::GetEvents(std::list<Event> &events) {
    const std::vector<std::string> *templates = nullptr;
    int score = 0;
    std::string subtype;

    switch (event_type) {
        case DungeonEventType::SPAWN:
            templates = &dungeon_spawn_templates;
            score = 40;
            subtype = "spawn";
            break;
        case DungeonEventType::BOSS_KILLED:
            templates = &dungeon_boss_killed_templates;
            score = 70;
            subtype = "boss_killed";
            break;
        case DungeonEventType::COLLAPSING:
            templates = &dungeon_collapsing_templates;
            score = 55;
            subtype = "collapsing";
            break;
        case DungeonEventType::DECAYING:
            templates = &dungeon_decaying_templates;
            score = 60;
            subtype = "decaying";
            break;
    }

    if (!templates) return;
    int idx = rng::get_random(templates->size());
    std::string text = applyDungeonTemplate((*templates)[idx], dungeon::phrase_name(dungeon_name), region_name);
    events.push_back({
        .category = EVENT_DUNGEON,
        .score = score,
        .text = text,
        .subtype = subtype,
        .highlight = { dungeon_name, region_name }
    });
}

namespace {

/// An authored Gazette line for one completed structure type.
struct StructureGazette {
    int object_type;   ///< ObjectDefs index (O_FARM, O_RANCH, ...).
    const char *text;  ///< Authored line; `{town}` is the issuing settlement.
};

/// Ten structure Gazette lines from the approved copy.
const StructureGazette kStructureGazette[] = {
    { O_FARM, "The millers of {town} have a new name to enter in their ledgers. A Farm has opened in the district." },
    { O_RANCH, "The first cattle bells ring out across the yards of a new Ranch in the district of {town}." },
    { O_MINE, "The smiths of {town} have raised a toast to the crew that opened the district's new Mine." },
    { O_QUARRY, "The masons of {town} have chosen the first block to be cut at the new Quarry." },
    { O_TIMBERYARD, "Freshly cut logs lie stacked by length at the new Timber Yard in the district of {town}." },
    { O_TRAPPINGHUT, "Trappers in the lands of {town} now have a roof over their drying racks. The new Trapping Hut is ready for use." },
    { O_STABLE, "The grooms of {town} have laid fresh straw in the district's new Stables." },
    { O_OASIS, "Caravans from {town} have a new watering stop. The troughs at the new Oasis are full." },
    { O_TEMPLE, "The scent of crushed herbs filled the air as the priests of {town} dedicated a new Temple." },
    { O_CARAVANSERAI, "The great gates of a new Caravanserai have opened to merchants in the lands of {town}." },
};

/// Five Town Hall Gazette lines from the approved copy.
const char *const kTownHallGazette[] = {
    "The doors of the new Town Hall in {town} opened this morning. The first petitioners were waiting outside.",
    "The clerk of {town} has carried the last ledger into the new Town Hall. For the first time in years, he can see the floor beneath his bed.",
    "The first meeting in the new Town Hall of {town} began with a long debate over who should have the honour of opening it.",
    "The council seal of {town} has a home at last. The mayor pressed it into warm wax on the deed to the new Town Hall.",
    "At dusk the builders hung the doors of the new Town Hall in {town}. By dawn the townsfolk had pinned seven petitions to them."
};

/**
 * @brief Expands the literal `{town}` token once, without recursion.
 *
 * The scan resumes after the inserted settlement name, so text that arrives
 * with the replacement is never expanded a second time.
 *
 * @param text Authored Gazette line containing zero or more `{town}` tokens.
 * @param town Issuing settlement name.
 * @return Text with each token replaced by `town`.
 */
std::string expand_town(const char *text, const std::string &town)
{
    static const std::string token = "{town}";
    std::string out(text);
    for (std::size_t pos = 0; (pos = out.find(token, pos)) != std::string::npos; ) {
        out.replace(pos, token.size(), town);
        pos += town.size();
    }
    return out;
}

/**
 * @brief Finds the authored Gazette line for a completed structure.
 *
 * The completed fact carries the ObjectDefs display name, so the lookup
 * compares that name against the ten structure entries from the approved copy.
 *
 * @param building_name ObjectDefs name carried by `QuestCompletedFact`.
 * @return Authored line, or nullptr when the type is not in the copy.
 */
const char *structure_gazette(const std::string &building_name)
{
    for (const auto &entry : kStructureGazette) {
        if (entry.object_type >= 0 && entry.object_type < NOBJECTS &&
            building_name == ObjectDefs[entry.object_type].name) {
            return entry.text;
        }
    }
    return nullptr;
}

/**
 * @brief Selects the authored Town Hall Gazette line for a completed quest.
 *
 * Uses zero-based `quest_num % 5`. The modulo is normalised so a negative id
 * still lands inside the table. No turn RNG is consumed, so the wording is
 * stable across reports and reruns.
 *
 * @param quest_num Completed quest id (`Quest::num`).
 * @return Authored line; `{town}` is not yet expanded.
 */
const char *town_hall_gazette(int quest_num)
{
    constexpr int count = sizeof(kTownHallGazette) / sizeof(kTownHallGazette[0]);
    const int index = ((quest_num % count) + count) % count;
    return kTownHallGazette[index];
}

/**
 * @brief Renders a delivery completion using the quest ID modulo three, without RNG.
 * @param quest_num ID of the completed quest.
 * @param town Issuing settlement's display name.
 * @param batch The required batch, not the sum of all accepted deliveries.
 * @return One anonymous Gazette line. Inserted values are never expanded as copy.
 */
std::string delivery_gazette(int quest_num, const std::string &town, const std::string &batch)
{
    static constexpr const char *copy[][3] = {
        { "The clerk of ", " has entered ", " in the ledger and struck the notice from the board." },
        { "On the notice board in ", ", the order for ", " has been marked fulfilled." },
        { "In ", ", the town stores have received ", ". The mayor's order is closed." },
    };
    constexpr int count = sizeof(copy) / sizeof(copy[0]);
    const auto &line = copy[((quest_num % count) + count) % count];
    return line[0] + town + line[1] + batch + line[2];
}

} // namespace

// --- QuestCompletedFact ---

void QuestCompletedFact::GetEvents(std::list<Event> &events) {
    std::string text;
    int score = 40;

    switch (subtype) {
        case Quest::LOCAL_HUNT:
            text = "The bounty on " + target_name
                 + " posted by the mayor of " + settlement + " has been collected.";
            score = 50;
            break;
        case Quest::LOCAL_LAIR_CLEAR: // non-dungeon only; dungeon handled by BOSS_KILLED
            text = "The lair of " + target_name + " near " + settlement + " has been cleared.";
            score = 55;
            break;
        case Quest::GLOBAL_BOSS_HUNT:
            text = "Justice is served -- " + target_name + " has been slain and their bounty claimed.";
            score = 75;
            break;
        case Quest::LOCAL_BUILD_ROAD:
            text = expand_town("The carters of {town} were first to try the newly finished stretch of road.", settlement);
            score = 30;
            break;
        case Quest::LOCAL_BUILD_TOWER:
            text = expand_town("The watch of {town} has posted the first pair of sentries at the new Tower.", settlement);
            score = 30;
            break;
        case Quest::LOCAL_BUILD_INN:
            text = expand_town("The sign of a new Inn swings above the door in the lands of {town}. The common room is already full of stories.", settlement);
            score = 30;
            break;
        case Quest::LOCAL_BUILD_TOWN_HALL:
            text = expand_town(town_hall_gazette(quest_num), settlement);
            score = 30;
            break;
        case Quest::LOCAL_DELIVER:
            text = delivery_gazette(quest_num, settlement, target_name);
            score = 30;
            break;
        case Quest::LOCAL_BUILD_STRUCTURE: {
            const char *line = structure_gazette(building_name);
            text = line ? expand_town(line, settlement)
                        : "A new " + building_name + " has been completed in the domain of " + settlement + ".";
            score = 30;
            break;
        }
        default:
            return;
    }

    if (!text.empty()) {
        events.push_back({ .category = EVENT_QUEST_COMPLETED, .score = score, .text = text });
    }
}
