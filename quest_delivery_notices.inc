// Private include for faction.cpp, inside its anonymous namespace after NoticeSet.
// This catalog controls wording only; it does not make an item eligible.

struct DeliveryNotice {
    int item;
    NoticeSet copy;
};

constexpr DeliveryNotice kDeliveryNotices[] = {
    { I_PICK, {{ // PICK
        "The well diggers of {town} have struck stone. The mayor would rather they struck water and has called for picks.",
        "A wagon has sunk to its axles in the square at {town}. The paving crew wants picks to lift the cobbles and see what lies beneath.",
        "The miners of {town} are taking on apprentices. There are names enough on the roll, but too few picks on the rack.",
        "In {town}, the cellarers have run out of room for casks. They want picks to make the cellars deeper, not the measures smaller.",
        "The old drain in {town} is full of gravel packed as hard as rock. The ditchers have sent back their shovels and asked for picks.",
    }, 5} },
    { I_HAMMER, {{ // HAMM
        "The smiths of {town} have given the apprentices a bench of their own. Hammers are still being passed across the room.",
        "The tinkers of {town} have a waiting list for dented pots. The guild wants more hammers before the cooks start bringing in pans as well.",
        "The roofers of {town} borrowed the coopers' hammers. Both guilds would like the council to settle the matter before it rains.",
        "The lockmakers of {town} have been asked to fit every guild chest with a new lock. Their request for hammers carries a seal from every guild.",
        "Every stallholder in {town} seems to have a loose board. The market warden is laying in hammers for the repair crews.",
    }, 5} },
    { I_AXE, {{ // AXE
        "The woodcutters of {town} have marked the trees for felling. Until they get more axes, the marks are all they can show for it.",
        "The bakers of {town} have plenty of firewood. Some of it is still the length of a tree, and the yard needs axes.",
        "A great timber has been chosen for the council table in {town}. The carpenters need axes before they can get it through the door.",
        "The wheelwrights of {town} need axes to split the timber for a new batch of wheels. The carriers have offered to wait, having little choice.",
        "An old fence is coming down in {town}. The householders have agreed to share the timber, provided the council supplies the axes.",
    }, 5} },
    { I_SPEAR, {{ // SPEA
        "The hunters of {town} have elected a new master. His first duty is to account for the missing spears; his second is to replace them.",
        "The furriers of {town} have more orders for pelts than the hunting guild can fill. The guild has sent the mayor a request for spears.",
        "A clerk in {town} mistook a list of worn spears for a list of spares. The hunters have asked him to read it again.",
        "The guilds of {town} are to carry their banners on spears in the procession. The herald would like to know when he can stop using broomsticks.",
        "The spear rack at the hunters' lodge in {town} has become a convenient place to hang cloaks. The lodge keeper means to put it to its proper use.",
    }, 5} },
    { I_SPINNING, {{ // SPIN
        "The spinners of {town} have taken on new hands. Without more spinning wheels, the apprentices can only watch the masters work.",
        "In {town}, the weavers have sent a spool of thread to the council. It is the last of their stock, and they want more spinning wheels at work.",
        "The guildhall in {town} has a bright new workroom with a window for every spinner. Only the spinning wheels are missing.",
        "The dyers of {town} are ready to try a new shade of blue. The spinners say there will be no yarn to dye until more spinning wheels arrive.",
        "The net makers of {town} have asked for more twine. The spinners have passed the request on to the mayor, with a note about spinning wheels.",
    }, 5} },
    { I_NET, {{ // NET
        "The fishmongers of {town} laid out a fine display of baskets this morning. They would rather display fish and have petitioned for nets.",
        "The net menders of {town} say they have tied a knot in every place a knot will go. The fishing guild wants fresh nets.",
        "A catch slipped through a net belonging to the fishers of {town}. By the time the tale reached the council, it was a whale.",
        "The cooks of {town} have put fish stew back on the menu. The fishing crews would like their request for nets considered just as promptly.",
        "In {town}, the fishing guild lends nets to crews just starting out. Every peg in the lending shed is bare.",
    }, 5} },
    { I_LASSO, {{ // LASS
        "The drovers of {town} have asked for fresh lassoes. The clerk has also been asked to stop counting cattle until they stand still.",
        "A mare has taken a liking to the cabbages in {town}. The gardeners have added their names to the herders' petition for lassoes.",
        "The horse fair in {town} drew a fine crowd. The horses drew a larger one when they got loose, and the stewards now want lassoes.",
        "The cattle hands of {town} have taken to borrowing rope from the bell ringer. He wants it back, and they want lassoes of their own.",
        "The young herders of {town} are learning their trade on fence posts. Their master asks for lassoes before the pupils try anything that moves.",
    }, 5} },
    { I_BAG, {{ // BAG
        "A trail of barley led the miller of {town} straight to the granary. He has asked the council to replace the old grain bags.",
        "The herb gatherers of {town} want separate bags for each plant. The apothecary is tired of sorting mint out of the feverfew.",
        "In {town}, the seed keepers have labelled every shelf and bin. Now they need bags to send the seed out to the farms.",
        "The flour merchants of {town} are short of bags. The clerk who counted the stock came back looking like a ghost.",
        "The market scales in {town} have passed inspection. The bags have not, as the pigeons beneath the grain stalls can attest.",
    }, 5} },
    { I_IVORY, {{ // IVOR
        "In {town}, the clerk pressed the council seal into warm wax. Not a mark. The engravers ask for ivory to carve a new one.",
        "At the counting house in {town}, the same four counters keep going missing. The treasurer has ordered enough ivory to cut a proper set.",
    }, 2} },
    { I_PEARL, {{ // PEAR
        "The jeweller of {town} has finished the silver clasps for the council's ceremonial robes. The settings are still empty; pearls are wanted.",
        "The lantern wardens of {town} are raising money for repairs with a raffle. Their promised prize, a string of pearls, is still only a line on the bill.",
    }, 2} },
    { I_JEWELRY, {{ // JEWE
        "The council of {town} has chosen its next delegation and discovered that every brooch in the strongbox bears the wrong crest. The mayor is buying jewellery for the occasion.",
        "The goldsmiths of {town} want pieces to copy for their apprentices' examination. This time the judges insist that the examples be better than the work.",
    }, 2} },
    { I_FIGURINES, {{ // FIGU
        "The children of {town} have been playing the old siege with pebbles. The schoolmaster has asked for figurines so they can tell which side is which.",
        "The tabletop in the common room at {town} has a game board carved into it. Three winters of play have left the set with neither a king nor a goose.",
    }, 2} },
    { I_CAVIAR, {{ // CAVI
        "A visiting envoy is due in {town}. The steward has silver spoons laid out for the caviar and would rather not serve them empty.",
        "The cooks' guild of {town} is settling an argument over how to serve caviar. Both sides have brought bread; neither has brought the fish roe.",
    }, 2} },
    { I_WINE, {{ // WINE
        "The guildmaster of {town} is to be married. The wedding list runs to three pages; the cellar holds one cask.",
        "The vintners of {town} tested the last cask and agreed it would do nicely for vinegar. The mayor has asked for wine fit for the table.",
        "The innkeepers of {town} counted their casks twice and got the same unhappy result. A notice for wine has gone up at the Town Hall.",
    }, 3} },
    { I_SPICES, {{ // SPIC
        "The cooks of {town} are holding a stew contest. Each swears by a secret spice. The mayor would like them all to start with a full spice chest.",
        "The bakers of {town} have agreed to supply spiced buns for the fair. Only afterwards did anyone think to open the spice chest.",
    }, 2} },
    { I_CHOCOLATE, {{ // CHOC
        "The confectioners of {town} have promised chocolate coins for the fair. The mint will lend the moulds, but not the chocolate.",
        "The cooks of {town} have offered a prize for the best chocolate cake. So far they have received six recipes and nothing to bake them with.",
    }, 2} },
    { I_TRUFFLES, {{ // TRUF
        "The innkeepers of {town} have put truffle pies on the fair menu. The pastry is ready, and the cooks would like the menu to remain an honest document.",
        "The guild of cooks in {town} has wagered that it can make a broth worth crossing a river for. They have the pot and the fire; they are still looking for truffles.",
    }, 2} },
    { I_VODKA, {{ // VODK
        "The glassblowers of {town} want to toast the opening of their new furnace. Their best glasses are ready, and the empty vodka bottles have been counted twice.",
        "The steward of {town} plans to serve a measure of vodka at the watch supper. The watch has volunteered to count the bottles but not to fetch them.",
    }, 2} },
    { I_ROSES, {{ // ROSE
        "The gardeners of {town} are dressing the square for a wedding, but half their roses bloomed while the couple was still arguing over the date.",
        "The candlemakers of {town} have begun a run of rose-scented wax. The apprentice in charge of petals has brought a basket of leaves.",
    }, 2} },
    { I_PERFUME, {{ // PERF
        "The hosts of the guild ball in {town} want a vial of perfume for each guest table. The dressmaker would prefer a scent that can stand up to wet wool.",
        "The soapmakers of {town} are trying a new line of scented cakes. The moulds are ready; the choice of perfume has already held up two meetings.",
    }, 2} },
    { I_SILK, {{ // SILK
        "The banner makers of {town} have redrawn the town crest so it can be seen across the square. They now need silk broad enough to carry it.",
        "The fiddlers of {town} have worn the lining out of their instrument cases. The tailors have offered to line the new ones with silk, if the town can provide it.",
    }, 2} },
    { I_VELVET, {{ // VELV
        "The players of {town} need a velvet curtain for their new stage. The last one was a bedsheet, which fell before the villain did.",
        "The council of {town} has ordered new cushions for the public benches. The upholsterer is waiting for velvet; the councillors are waiting rather less patiently.",
    }, 2} },
    { I_MINK, {{ // MINK
        "The watch in {town} has asked for fur linings on the night cloaks. The tailor says mink will do nicely and has set aside the old cloaks for measuring.",
        "The milliners of {town} are making a matching pair of hats for the judges' procession. One fur trim has gone missing, and no one is willing to wear the other by itself.",
    }, 2} },
    { I_COTTON, {{ // COTT
        "The herald of {town} has been waving a shirt in place of a pennant. The tailors ask for cotton before he needs it back.",
        "The printers of {town} are collecting cotton for banners that can be rolled up between fairs. Last year's painted boards are still blocking the stairs.",
    }, 2} },
    { I_DYES, {{ // DYE
        "The sign painters of {town} need fresh dyes for the market stalls. In the rain, the fishmonger and the apothecary acquired the same shop sign.",
        "The weavers of {town} are trying to match the colour of the old guild banners. They have agreed it was green and have disagreed on everything since.",
    }, 2} },
    { I_WOOL, {{ // WOOL
        "The shepherds of {town} came to the weavers' meeting with a fine yarn about missing wool. The weavers have asked for the sort they can put on a loom.",
        "The cot makers of {town} have finished the frames for the travellers' hall. The mattress maker needs wool before anybody tries sleeping on them.",
    }, 2} },
    { I_GEMS, {{ // GEM
        "The guild of jewellers in {town} has set an exam in judging gems by candlelight. The apprentices have practised on glass long enough.",
        "The goldsmith of {town} has laid out a dozen empty settings. The council will not choose a design until there are gems to hold up to the light.",
    }, 2} },
};

constexpr NoticeSet kDeliveryFallbackNotices = {{
    "A merchant laid an empty sample box on the council table in {town}. The mayor has posted a bounty for a full shipment.",
    "The market clerk of {town} has left a line open in the town's ledger. The mayor asks for a full shipment of the goods below.",
    "There is room on the shelves in {town} and no wagon expected this week. The mayor has offered a reward for filling the order.",
}, 3};

struct SeasonalDeliveryNotice {
    int item;
    int month;         ///< Zero-based deadline month: January = 0, July = 6.
    const char *text;
};

constexpr SeasonalDeliveryNotice kSeasonalDeliveryNotices[] = {
    { I_WINE, 0, "The steward of {town} is laying in wine for the winter feast. The guest list is already longer than the cellar tally." },
    { I_WINE, 6, "The innkeepers of {town} have written a toast for the summer fair. They ask for wine so they won't have to raise their cups to it with water." },
    { I_CHOCOLATE, 0, "The confectioners of {town} mean to make chocolate stars for the winter feast. The moulds are ready; the chocolate is not." },
    { I_ROSES, 6, "The guilds of {town} have promised a wreath of roses to the finest fiddler at the summer fair. The fiddlers have practised; the wreath makers have only ribbon." },
};

/**
 * @brief Looks up the player-facing story variants for a delivery item.
 * @param item ItemDefs index stored in Quest::delivery_item.
 * @return The authored set for the item, or the generic three-variant set.
 */
const NoticeSet &find_delivery_notice(int item)
{
    for (const auto &entry : kDeliveryNotices) {
        if (entry.item == item) return entry.copy;
    }
    return kDeliveryFallbackNotices;
}

/**
 * @brief Appends the optional story for the closing month to a copy of the base set.
 * @param item ItemDefs index stored in Quest::delivery_item.
 * @param expires_turn Inclusive deadline, using the one-based game turn number.
 * @return Notice set for select_notice; no expiry or no match leaves it unchanged.
 */
NoticeSet delivery_notice_for_deadline(int item, int expires_turn)
{
    NoticeSet copy = find_delivery_notice(item);
    if (expires_turn <= 0) return copy;
    const int month = (expires_turn - 1) % 12;
    const int capacity = static_cast<int>(sizeof(copy.variants) / sizeof(copy.variants[0]));
    for (const auto &entry : kSeasonalDeliveryNotices) {
        if (entry.item == item && entry.month == month) {
            if (copy.count < capacity) copy.variants[copy.count++] = entry.text;
            break;
        }
    }
    return copy;
}
