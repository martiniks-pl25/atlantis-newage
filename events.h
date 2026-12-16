#pragma once
#ifndef EVENTS_H
#define EVENTS_H

class Events;
class FactBase;
class BattleFact;
class AssassinationFact;
class GuardAttitudeFact;

#include "unit.h"
#include <string>
#include <list>
#include <vector>
#include <utility>

std::string townType(const int type);

enum EventCategory {
    EVENT_BATTLE,
    EVENT_CITY_CAPTURE,
    EVENT_MONSTER_HUNT,
    EVENT_MONSTER_AGGRESSION,
    EVENT_ASSASSINATION,
    EVENT_ANNIHILATION,
    EVENT_ANOMALY,
    EVENT_GUARD_REPUTATION,
    EVENT_SETTLEMENT_STATS,
    EVENT_PIRATE_SIGHTING,
    EVENT_DUNGEON,
    EVENT_VILLAGE_FOUNDED,
    EVENT_QUEST_COMPLETED,
};

struct Event {
    EventCategory category;
    int score;
    std::string text;
    std::string subtype;  // secondary discriminator; dungeon lifecycle phase for EVENT_DUNGEON
    std::vector<std::string> highlight;  // phrases the reader should notice (set in bold by the portal)
};


class FactBase {
public:
    virtual ~FactBase() = 0;
    virtual void GetEvents(std::list<Event> &events) = 0;
};

class Events {
public:
    Events();
    ~Events();

    std::string Write(std::string worldName, std::string month, int year);
    std::string WriteJSON(std::string worldName, std::string month, int year,
                          std::vector<std::pair<int,std::string>> wanted,
                          std::vector<std::string> pirate_context = {},
                          std::vector<std::string> monster_raid_context = {});

    void AddFact(FactBase *fact);

private:
    std::list<FactBase *> facts;
};

struct BattleSide {
    int factionNum;
    std::string factionName;

    int unitNum;
    std::string unitName;

    int total;

    int mages;
    int monsters;
    int undead;
    int fmi;

    int lost;

    int magesLost;
    int fmiLost;
    int undeadLost;
    int monstersLost;

    void AssignUnit(Unit* unit);
    void AssignArmy(Army* army);
};

namespace events {
    enum LandmarkType {
        UNKNOWN,
        SETTLEMENT,
        FORTIFICATION,
        MOUNTAIN,
        FOREST,
        VOLCANO,
        RIVER,
        FORD,
        OCEAN
    };
}

struct Landmark {
    events::LandmarkType type;
    std::string name;
    std::string title;
    int distance;
    int weight;
    int x;
    int y;
    int z;
};

bool compareLandmarks(const Landmark &a, const Landmark &b);

// Returns the title of the nearest settlement within `radius` regions of `r`
// ("town of X" / "city of X" / "village of X" — the same wording battles use),
// or "" when none is found. Reuses the battle-report landmark machinery
// (breadthFirstSearch + populateSettlementLandmark + compareLandmarks), so ties
// break exactly as in battle reports. No RNG is involved.
std::string nearest_settlement_title(ARegion *r, int radius = 4);

struct EventLocation {
    int x;
    int y;
    int z;
    int terrainType;
    std::string province;
    std::string settlement;
    int settlementType;

    std::vector<Landmark> landmarks;

    events::LandmarkType GetLandmarkType();
    const std::string GetTerrainName(const bool plural = false);
    static const EventLocation Create(ARegion* region);
    const Landmark *GetSignificantLandmark();
};

class BattleFact : public FactBase {
public:
    BattleFact();
    ~BattleFact();

    void GetEvents(std::list<Event> &events);

    EventLocation location;
    BattleSide attacker;
    BattleSide defender;

    std::string fortification;
    int fortificationType;

    bool in_dungeon = false;
    std::string dungeon_name;  // location as a phrase, or "the depths" for a hidden cove

    int outcome;    // BATTLE_LOST, BATTLE_WON, BATTLE_DRAW
};

class AssassinationFact : public FactBase {
    public:
        AssassinationFact();
        ~AssassinationFact();

        void GetEvents(std::list<Event> &events);

        EventLocation location;
        bool in_dungeon = false;
        // BattleSide victim;

        int outcome;    // BATTLE_LOST, BATTLE_WON, BATTLE_DRAW
};

class AnnihilationFact : public FactBase {
    public:
        AnnihilationFact();
        ~AnnihilationFact();

        void GetEvents(std::list<Event> &events);

        std::string message;
};

class AnomalyFact : public FactBase {
    public:
        AnomalyFact();
        ~AnomalyFact();

        void GetEvents(std::list<Event> &events);

        ARegion *location;
};

class GuardAttitudeFact : public FactBase {
    public:
        GuardAttitudeFact();
        ~GuardAttitudeFact();

        void GetEvents(std::list<Event> &events) override;

        std::string faction_name;
        int faction_num;
        AttitudeType new_attitude;  // UNFRIENDLY or HOSTILE
};

struct SettlementOwner {
    int faction_num;
    std::string faction_name;  // already stripped of number
    int villages = 0;
    int towns = 0;
    int cities = 0;
    int total = 0;
};

class PirateSightingFact : public FactBase {
public:
    PirateSightingFact() = default;
    ~PirateSightingFact() override = default;
    void GetEvents(std::list<Event> &events) override;

    std::string vessel_label = "pirate fleet";
    std::string ship_name;
    std::string captain_name;
    std::string terrain_name;
    std::string region_name;
    std::string near_settlement;  // "town of X"-style nearest settlement, or ""
};

class SettlementStatsFact : public FactBase {
    public:
        SettlementStatsFact();
        ~SettlementStatsFact() override;

        void GetEvents(std::list<Event> &events) override;

        int total_settlements = 0;
        int surface_settlements = 0;
        int contested_settlements = 0;
        std::vector<SettlementOwner> top_owners;  // up to top 5, sorted by total desc
};

class VillageFoundedFact : public FactBase {
public:
    VillageFoundedFact() = default;
    ~VillageFoundedFact() override = default;
    void GetEvents(std::list<Event> &events) override;

    std::string village_name;
    std::string faction_name;
    std::string terrain_name;
    std::string region_name;
};

enum class DungeonEventType { SPAWN, BOSS_KILLED, COLLAPSING, DECAYING };

class DungeonFact : public FactBase {
public:
    DungeonFact() = default;
    ~DungeonFact() override = default;
    void GetEvents(std::list<Event> &events) override;

    DungeonEventType event_type;
    std::string dungeon_name;       // name without its article
    std::string region_name;        // surface region name
};

class QuestCompletedFact : public FactBase {
public:
    QuestCompletedFact() = default;
    ~QuestCompletedFact() override = default;
    void GetEvents(std::list<Event> &events) override;

    int subtype = -1;          // Quest::Subtype value
    int quest_num = 0;         // Quest::num, selects the authored Gazette variant
    std::string target_name;   // monster name or formatted delivery batch
    std::string settlement;    // mayor's settlement name
    std::string building_name; // structure name (LOCAL_BUILD_STRUCTURE only)
};

#endif // EVENTS_H
