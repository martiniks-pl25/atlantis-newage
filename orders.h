#pragma once
#ifndef ORDERS_H
#define ORDERS_H

#include "astring.h"
#include "gamedefs.h"
#include <list>
#include <optional>
#include "string_parser.hpp"

class UnitId;

enum {
    O_ATLANTIS,
    O_END,
    O_UNIT,
    O_ADDRESS,
    O_ADVANCE,
    O_ANNIHILATE,
    O_ARMOR,
    O_ASSASSINATE,
    O_ATTACK,
    O_AUTOTAX,
    O_AVOID,
    O_BEHIND,
    O_BUILD,
    O_BUY,
    O_CAST,
    O_CLAIM,
    O_COMBAT,
    O_CONSUME,
    O_DECLARE,
    O_DESCRIBE,
    O_DESTROY,
    O_DISTRIBUTE,
    O_ENDFORM,
    O_ENDTURN,
    O_ENTER,
    O_ENTERTAIN,
    O_EVICT,
    O_EXCHANGE,
    O_FACTION,
    O_FIND,
    O_FORGET,
    O_FORM,
    O_GIVE,
    O_GUARD,
    O_HOLD,
    O_IDLE,
    O_JOIN,
    O_LEAVE,
    O_MOVE,
    O_NAME,
    O_NOAID,
    O_NOCROSS,
    O_NOSPOILS,
    O_OPTION,
    O_PASSWORD,
    O_PILLAGE,
    O_PREPARE,
    O_PRODUCE,
    O_PROMOTE,
    O_QUIT,
    O_RESTART,
    O_REVEAL,
    O_SACRIFICE,
    O_SAIL,
    O_SELL,
    O_SHARE,
    O_SHOW,
    O_SPOILS,
    O_STEAL,
    O_STUDY,
    O_TAKE,
    O_TAX,
    O_TEACH,
    O_TRANSPORT,
    O_TURN,
    O_WEAPON,
    O_WITHDRAW,
    O_WORK,
    O_CREATE,
    O_QUEST,    // redeem I_BOUNTY tokens at a Town Hall
    O_EXPLORE,  // use a map item (RMAP/TMAP) in current region
    O_CAPITAL,  // designate the city you own a Palace in as your faction capital (Trident)
    O_DELIVER,  // submit one batch to a local mayor
    NORDERS
};

enum {
    M_NONE,
    M_WALK,
    M_RIDE,
    M_FLY,
    M_SWIM,
    M_SAIL
};

#define MOVE_PAUSE 97
#define MOVE_IN 98
#define MOVE_OUT 99
/* Enter is MOVE_ENTER + num of object */
#define MOVE_ENTER 100

extern const std::vector<std::string> OrderStrs;

int Parse1Order(const parser::token& token);

/** A single item and declared amount from a DELIVER order. */
struct DeliverRequest {
    int amount;
    int item;
};

/// True only for the eight tool types eligible for tool delivery bounties.
[[nodiscard]] bool IsDeliveryTool(int item) noexcept;

/// Stable delivery item domain, independent of current markets and posting settings.
[[nodiscard]] bool IsDeliveryItem(int item) noexcept;

/**
 * @brief Parses exactly one positive amount and one eligible trade good or tool.
 * @param args Parser positioned at the arguments after the order keyword.
 * @return The request, or nullopt for invalid or extra arguments.
 * @note This helper does not register an order or check game state.
 */
[[nodiscard]] std::optional<DeliverRequest> ParseDeliverArgs(parser::string_parser& args);

/**
 * @brief Determines how many items to debit for one complete delivery.
 * @param required Published batch size.
 * @param ordered Amount declared in the order.
 * @param own_stock Number of items carried by the submitting unit.
 * @return The published batch size on success, or zero without a complete batch.
 * @note A declaration above the required size does not raise the stock requirement.
 */
[[nodiscard]] int GetDeliveryDebit(int required, int ordered, int own_stock) noexcept;

class Order {
  public:
    Order();
    virtual ~Order();

    int type;
    int quiet;
};

class MoveDir {
  public:
    int dir;
};

class MoveOrder : public Order {
  public:
    MoveOrder();
    ~MoveOrder() override;

    int advancing;
    std::list<MoveDir *> dirs;
};

class WithdrawOrder : public Order {
  public:
    WithdrawOrder();
    ~WithdrawOrder() override;

    int item;
    int amount;
};

class GiveOrder : public Order {
  public:
    GiveOrder();
    ~GiveOrder() override;

    int item;
    /* if amount == -1, transfer whole unit, -2 means all of item */
    int amount;
    int except;
    int unfinished;
    int merge;

    UnitId *target;
};

class StudyOrder : public Order {
  public:
    StudyOrder();
    ~StudyOrder() override;

    int skill;
    int days;
    int level;
};

class TeachOrder : public Order {
  public:
    TeachOrder();
    ~TeachOrder() override;

    std::list<UnitId *> targets;
};

class ProduceOrder : public Order {
  public:
    ProduceOrder();
    ~ProduceOrder() override;

    int item;
    int skill; /* -1 for none */
    int productivity;
    int target;
};

class BuyOrder : public Order {
  public:
    BuyOrder();
    ~BuyOrder() override;

    int item;
    int num;
    bool repeating;
};

class SellOrder : public Order {
  public:
    SellOrder();
    ~SellOrder() override;

    int item;
    int num;
    bool repeating;
};

class AttackOrder : public Order {
  public:
    AttackOrder();
    ~AttackOrder() override;

    std::list<UnitId *> targets;
};

class BuildOrder : public Order {
  public:
    BuildOrder();
    ~BuildOrder() override;

    UnitId *target;
    int new_building;
    int needtocomplete;
    bool until_complete;
    std::string initial_name; // Name requested for new construction
    int preferred_material; // -1 = any, I_WOOD or I_STONE for I_WOOD_OR_STONE buildings
};

class SailOrder : public Order {
  public:
    SailOrder();
    ~SailOrder() override;

    std::list<MoveDir *> dirs;
    // Trivial-portage waiver, applied once at the first real step of the turn and
    // never serialized: a fleet that only paused keeps its heading.
    bool portage_waived = false;
    // Direction of a summons' dropped final step (RunCallPirates truncates a
    // fleet with a captain one hex short of the caster): it points at the caster from
    // the hex where the fleet halts. Once the order is exhausted, Do1SailOrder
    // stores it as prevdir to face the fleet away. -1 = unset; never serialized.
    int summon_halt_dir = -1;
};

class FindOrder : public Order {
  public:
    FindOrder();
    ~FindOrder() override;

    int find;
};

class StealthOrder : public Order {
  public:
    StealthOrder();
    ~StealthOrder() override;

    UnitId *target;
};

class StealOrder : public StealthOrder {
  public:
    StealOrder();
    ~StealOrder() override;

    int item;
};

class AssassinateOrder : public StealthOrder {
  public:
    AssassinateOrder();
    ~AssassinateOrder() override;
};

class ForgetOrder : public Order {
  public:
    ForgetOrder();
    ~ForgetOrder() override;

    int skill;
};

// Add class for exchange
class ExchangeOrder : public Order {
  public:
    ExchangeOrder();
    ~ExchangeOrder() override;

    int giveItem;
    int giveAmount;
    int expectItem;
    int expectAmount;

    int exchangeStatus;

    UnitId *target;
};

class TurnOrder : public Order {
  public:
    TurnOrder();
    ~TurnOrder() override;
    bool repeating;
    std::vector<std::string> turnOrders;
};

class CastOrder : public Order {
  public:
    CastOrder();
    ~CastOrder() override;

    int spell;
    int level;
};

class CastMindOrder : public CastOrder {
  public:
    CastMindOrder();
    ~CastMindOrder() override;

    UnitId *id;
};

class CastRegionOrder : public CastOrder {
  public:
    CastRegionOrder();
    ~CastRegionOrder() override;

    int xloc, yloc, zloc;
};

class TeleportOrder : public CastRegionOrder {
  public:
    TeleportOrder();
    ~TeleportOrder() override;

    int gate;
    std::list<UnitId *> units;
};

class CastIntOrder : public CastOrder {
  public:
    CastIntOrder();
    ~CastIntOrder() override;

    int target;
};

class CastUnitsOrder : public CastOrder {
  public:
    CastUnitsOrder();
    ~CastUnitsOrder() override;

    std::list<UnitId *> units;
};

class CastTransmuteOrder : public CastOrder {
  public:
    CastTransmuteOrder();
    ~CastTransmuteOrder() override;

    int item;
    int number;
};

class EvictOrder : public Order {
  public:
    EvictOrder();
    ~EvictOrder() override;

    std::list<UnitId *> targets;
};

class IdleOrder : public Order {
  public:
    IdleOrder();
    ~IdleOrder() override;
};

class TransportOrder : public Order {
  public:
    TransportOrder();
    ~TransportOrder() override;

    int item;
    // amount == -1 means all available at transport time
    // any other amount is also checked at transport time
    int amount;
    int except;
    int distance;

    enum class TransportPhase {
        SHIP_TO_QM,
        INTER_QM_TRANSPORT,
        DISTRIBUTE_FROM_QM
    };
    TransportPhase phase;

    UnitId *target;
};

class JoinOrder : public Order {
  public:
    JoinOrder();
    ~JoinOrder() override;

    UnitId *target;
    int overload;
    int merge;
};

class AnnihilateOrder : public Order {
  public:
    AnnihilateOrder();
    ~AnnihilateOrder() override;

    int xloc, yloc, zloc;
};

class SacrificeOrder : public Order {
  public:
    SacrificeOrder();
    ~SacrificeOrder() override;

    int item;
    int amount;
};

class CreateOrder : public Order {
  public:
    CreateOrder();
    ~CreateOrder() override;

    int settlementType; // TOWN_VILLAGE / TOWN_TOWN / TOWN_CITY
    std::string name;   // settlement name
};

class QuestOrder : public Order {
  public:
    QuestOrder();
    ~QuestOrder() override;

    int amount = 1;  // tokens to turn in; default 1 (never "all")

    enum Category {
        CAT_ANY       = 0,  // full pool: 1/3 magic, 2/3 advanced
        CAT_RESOURCE  = 1,  // resource sub-pool only
        CAT_EQUIPMENT = 2,  // weapon/armor sub-pool only
    };
    Category category = CAT_ANY;
    bool discount = false;  // DISCOUNT: tokens not covered by debt are paid at discount_pct
};

class ExploreOrder : public Order {
  public:
    ExploreOrder();
    ~ExploreOrder() override;

    int mapitem = -1;  // I_RESOURCE_MAP or I_TREASURE_MAP
};

#endif // ORDERS_H
