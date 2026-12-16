// Private include for faction.cpp, inside its anonymous namespace after NoticeSet.
// This catalog controls wording only; it does not make an item eligible.

struct DeliveryNotice {
    int item;
    NoticeSet copy;
};

constexpr DeliveryNotice kDeliveryNotices[] = {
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
