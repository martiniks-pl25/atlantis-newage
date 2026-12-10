#pragma once

#include <array>
#include <string_view>

namespace dungeon_names {
    struct Vocabulary {
        std::string_view kind;
        std::array<std::string_view, 32> prefixes;
        std::array<std::string_view, 32> endings;
    };

    inline constexpr Vocabulary warrens{
        "Warrens",
        { "Copper", "Flint", "Rust", "Moss", "Claw", "Briar", "Tin", "Mud",
          "Chalk", "Brindle", "Hollow", "Rattle", "Thimble", "Bramble", "Nettle", "Lichen",
          "Clay", "Soot", "Pebble", "Tangle", "Gravel", "Spindle", "Anvil", "Stump",
          "Crooked", "Willow", "Dusk", "Marsh", "Slate", "Mire", "Badger", "Whet" },
        { "root", "burrow", "stone", "run", "tooth", "vein", "den", "tunnel",
          "drift", "bank", "delve", "cut", "cliff", "shaft", "furrow", "scrape",
          "knoll", "ledge", "spike", "jaw", "brook", "snare", "forge", "heap",
          "mound", "nick", "path", "hatch", "cairn", "grove", "well", "bend" }
    };

    inline constexpr Vocabulary ruins{
        "Ruins",
        { "Bell", "Ash", "Thorn", "Ivory", "Moon", "Raven", "Gloom", "Hallow",
          "Mist", "Cypress", "Pale", "Yew", "Crow", "Grim", "Shroud", "Wraith",
          "Dusk", "Grey", "Obsidian", "Witch", "Candle", "Hush", "Hollow", "Ebon",
          "Frost", "Mourning", "Sable", "Dread", "Specter", "Old", "Silent", "Wither" },
        { "grave", "vault", "watch", "crypt", "gate", "ward", "rest", "tower",
          "tomb", "cross", "spire", "chapel", "manse", "court", "cloister", "keep",
          "shard", "arch", "fell", "bridge", "moor", "hymn", "march", "bell",
          "shade", "end", "wall", "nave", "haze", "font", "cairn", "hold" }
    };

    inline constexpr Vocabulary pit{
        "Pit",
        { "Cinder", "Black", "Ember", "Soot", "Scorch", "Char", "Sulfur", "Ash",
          "Brim", "Hell", "Coal", "Slag", "Pitch", "Tar", "Iron", "Basalt",
          "Demon", "Crimson", "Blood", "Dread", "Wrath", "Fume", "Blaze", "Pyre",
          "Smoke", "Flare", "Ruin", "Flint", "Red", "Molten", "Obsidian", "Night" },
        { "vein", "glass", "breach", "throat", "maw", "furnace", "rift", "chasm",
          "crack", "forge", "reach", "well", "fall", "flare", "mouth", "claw",
          "stone", "gash", "scar", "fang", "lash", "brand", "cauldron", "depth",
          "delve", "hook", "coil", "gate", "vent", "floor", "trench", "hollow" }
    };

    inline constexpr Vocabulary lair{
        "Lair",
        { "Ember", "Frost", "Thunder", "Auric", "Sable", "Storm", "Cloud", "Crown",
          "Sky", "Iron", "Rune", "Scale", "Sun", "Ash", "Flame", "Onyx",
          "Crag", "Glacier", "Jade", "Garnet", "Pearl", "Wolf", "Wind", "Ice",
          "Eagle", "Bronze", "Silver", "Star", "Amber", "Drake", "Snow", "Alpine" },
        { "crest", "fang", "wing", "talon", "peak", "spire", "ridge", "roost",
          "crag", "horn", "shard", "eye", "tooth", "perch", "mantle", "summit",
          "vault", "claw", "flight", "glint", "scree", "bluff", "step", "crown",
          "ledge", "watch", "veil", "hearth", "cache", "fangs", "helm", "reach" }
    };

    inline constexpr Vocabulary cove{
        "Cove",
        { "Salt", "Storm", "Gull", "Tide", "Brine", "Foam", "Sail", "Reef",
          "Black", "Drift", "Kelp", "Whale", "Squall", "Fog", "Mist", "Coral",
          "Pearl", "Anchor", "Wreck", "Rope", "Crab", "Shark", "Moon", "Wave",
          "Barnacle", "Smuggler", "Cask", "Gale", "Sabre", "Rust", "Flotsam", "Slate" },
        { "glass", "reach", "bank", "point", "pool", "watch", "hook", "strand",
          "mark", "water", "wick", "helm", "shoal", "bar", "reef", "breaker",
          "crag", "cliff", "run", "hollow", "harbor", "narrows", "rocks", "tide",
          "shelf", "wake", "ledge", "sound", "mouth", "fall", "port", "bay" }
    };
}
