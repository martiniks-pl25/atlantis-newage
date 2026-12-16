// Private catalog. Included by faction.cpp after NoticeSet inside its anonymous namespace.

/// An authored notice set for one structure object type.
struct StructureNotice {
    int object_type;   ///< ObjectDefs index (O_FARM, O_RANCH, ...).
    NoticeSet copy;    ///< Three authored variants.
};

/// Authored notices for the ten production and civic structure types.
const StructureNotice kStructureNotices[] = {
    { O_FARM, {{
        "The miller of {town} has room for twice the grain and a long list of bakers waiting for flour. The mayor offers a bounty for a new Farm.",
        "A handful of grain lies on the council table in {town}. The growers say the land will yield a fine crop. The mayor seeks someone to establish a Farm.",
        "The people of {town} would like to lay by a little grain against a lean year. Whoever builds a Farm will earn the mayor's bounty."
    }} },
    { O_RANCH, {{
        "At market in {town}, a good calf draws a bigger crowd than the fiddlers. The mayor offers a bounty to whoever establishes a Ranch.",
        "The herders of {town} want a place to bring their scattered stock together for branding. The mayor seeks a builder for a Ranch.",
        "The butchers of {town} have asked the council for a steadier supply of cattle. The mayor will reward whoever builds a Ranch."
    }} },
    { O_MINE, {{
        "A prospector brought a lump of iron ore to the smiths of {town}. By dusk every forge had sent a man to ask the mayor for a Mine.",
        "The nail makers of {town} buy their iron a bar at a time. At their urging, the mayor now offers a bounty for opening a Mine.",
        "An old surveyor has marked a seam of iron on the mayor's map of {town} and its lands. The council seeks a crew to open a Mine."
    }} },
    { O_QUARRY, {{
        "The masons of {town} have found stone that splits cleanly along the grain. The mayor offers a bounty for opening a Quarry.",
        "Every cartload of stone that reaches {town} costs a little more in broken axles. The council wants a local Quarry and will pay a bounty to its builders.",
        "A stonecutter has laid a perfectly square block at the feet of the mayor in {town}. His point is well made. The mayor seeks a crew to open a Quarry."
    }} },
    { O_TIMBERYARD, {{
        "The carpenters of {town} have orders for doors, shutters and a dozen cradles. What they lack is seasoned wood. The mayor offers a bounty for a Timber Yard.",
        "The wheelwrights of {town} want first pick of the straightest timber. The mayor has promised a reward to whoever builds a Timber Yard.",
        "Too many fine logs end up as firewood for want of a dry place to stack them. The council of {town} seeks a builder for a Timber Yard."
    }} },
    { O_TRAPPINGHUT, {{
        "A single winter pelt fetched a handsome price at the market in {town}. The trappers have asked the mayor for a Trapping Hut where they can dry their catch.",
        "The furriers of {town} can tell at a glance which pelts have spent a night in the rain. The mayor offers a bounty for a sturdy Trapping Hut.",
        "A trapper who spends half the day walking home has little time to tend the lines. The council of {town} will reward whoever builds a Trapping Hut."
    }} },
    { O_STABLE, {{
        "The horse traders of {town} want a safe place to keep their best mares overnight. The mayor seeks someone to build Stables.",
        "A sound horse deserves a dry stall after a long ride. The couriers of {town} have persuaded the mayor to offer a bounty for new Stables.",
        "The breeders of {town} want stalls where a mare can foal in peace. Whoever builds the Stables will earn the mayor's bounty."
    }} },
    { O_OASIS, {{
        "The camel drivers of {town} measure a journey in waterskins. They have marked a promising spot for a well and ask for help establishing an Oasis.",
        "A caravan master has offered the council of {town} a simple bargain. Give his camels water and he will bring his trade. The mayor seeks someone to establish an Oasis.",
        "The well diggers of {town} have found signs of water beneath the ground. The mayor offers a bounty to whoever establishes an Oasis with troughs for the camels."
    }} },
    { O_TEMPLE, {{
        "The healers of {town} gather their herbs by the basketful. They ask for a quiet place to bless each harvest. The mayor offers a bounty for a Temple.",
        "Pilgrims from {town} carry bundles of fragrant herbs as offerings. The priests have asked the council to commission a Temple where the faithful can gather.",
        "The herbalists of {town} teach their apprentices a prayer for every medicinal leaf. They have petitioned the mayor for a Temple where the old rites can be kept."
    }} },
    { O_CARAVANSERAI, {{
        "Merchants on the routes out of {town} often sleep beneath their wagons. The mayor offers a bounty for a Caravanserai with room for both traders and beasts.",
        "The caravan masters of {town} have asked for a courtyard wide enough to turn a laden wagon and gates that close at dusk. The council seeks a builder for a Caravanserai.",
        "A trader needs a place to weigh goods, settle accounts and hear news from the road. The mayor of {town} will reward whoever builds a Caravanserai."
    }} },
};

/// Authored notices for road bounties.
const NoticeSet kRoadNotices = {{
    "The carters of {town} have brought a broken wheel to the council as evidence. The mayor offers a bounty for the next stretch of road.",
    "Couriers from {town} know every rut on this route by heart. The mayor has called for a crew to lay a new stretch of road.",
    "On market day the wagons bound for {town} must pass this way one at a time. The council will reward whoever completes the next stretch of road."
}};

/// Authored notices for watchtower bounties.
const NoticeSet kTowerNotices = {{
    "The watch of {town} wants a lookout high enough to spot riders while they are still a long way off. The mayor offers a bounty for a Tower.",
    "The bell ringers of {town} need a place to hang a warning bell where the sound will carry. The council seeks a builder for a Tower.",
    "After a long night on patrol, the watch captain of {town} has asked for a roof over the sentries and a clear view of the approaches. The mayor has commissioned a Tower."
}};

/// Authored notices for inn bounties.
const NoticeSet kInnNotices = {{
    "A traveller with a good tale can usually find a bed in {town}. Those who run out of stories on the road are less fortunate. The mayor offers a bounty for an Inn.",
    "The drovers of {town} ask for little more than a hot meal and a dry blanket at the end of the day. The mayor seeks a builder for an Inn.",
    "Every passing merchant brings news, but few stay long enough to share it. The council of {town} will reward whoever opens an Inn."
}};

/// Authored notices for the starter Town Hall bounty.
const NoticeSet kTownHallNotices = {{
    "The mayor of {town} has heard the last petition in the rain. The council offers a bounty to whoever builds a Town Hall.",
    "The clerk of {town} keeps the public records in a chest beneath his bed. His family would like the space back. The mayor offers a bounty for a Town Hall.",
    "At the last gathering in {town}, half the crowd could hear the mayor and the other half could hear only the geese. The council seeks a builder for a Town Hall.",
    "The mayor of {town} has taken to hearing petitions at the kitchen table. Yesterday a dispute over a boundary stone lasted through supper. The mayor now offers a bounty for a Town Hall.",
    "The merchants of {town} want a long table, a pair of witnesses and a door they can shut when a bargain is nearly struck. The mayor seeks a builder for a Town Hall.",
    "For as long as anyone in {town} can remember, the elders have met beneath the old oak. This year they voted to spare its roots the trampling of so many boots. The mayor has commissioned a Town Hall.",
    "The innkeeper of {town} keeps the council seal in a stout chest beside the good silver. Each time a deed needs sealing, the clerk must borrow the key. The mayor offers a bounty for a Town Hall.",
    "When the people of {town} gather to settle common affairs, every household brings a bench. The oldest bench gave way at the last meeting. Its owner has gathered enough signatures to petition the mayor for a Town Hall.",
    "The tax collector of {town} carries the public purse wherever he goes. He was a great favourite at weddings until the mayor found out why. A bounty awaits whoever builds a Town Hall.",
    "A visiting herald asked where to find the council chamber of {town}. When the mayor pointed to a bench, the fellow laughed. The mayor would like a Town Hall before the herald returns.",
    "The magistrate of {town} hears cases in the square. Last market day a fishmonger drowned out the chief witness. The mayor offers a bounty for a Town Hall where the court can sit in peace.",
    "The mayor of {town} has already chosen the words to carve above the entrance of a grand Town Hall. All that remains is to find someone to build it. The council offers a bounty."
}, 12};
