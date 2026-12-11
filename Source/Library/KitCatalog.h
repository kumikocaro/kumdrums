#pragma once

#include <juce_core/juce_core.h>

#include <vector>

namespace kumdrums
{

/** A free kit KumDrums can download and install by itself. */
struct CatalogKit
{
    const char* id;            // install folder name inside the library
    const char* name;
    const char* description;
    const char* url;
    const char* md5;           // published by the kit's page
    juce::int64 downloadBytes;
    int microphones;
    const char* license;
    const char* page;          // the kit's web page
};

/** Free kits with an open licence and a stable download (drumgizmo.org checked on 2026-11-08,
    Naked Drums on 2026-11-09: a GitHub archive pinned to one commit, MD5 checked twice). */
inline const std::vector<CatalogKit>& getKitCatalog()
{
    static const std::vector<CatalogKit> kits {
        { "DRSKit", "DRSKit 2.1", "Rock kit, 13 mics, 35 articulations with whiskers",
          "https://drumgizmo.org/kits/DRSKit/DRSKit2_1.zip", "8c4d4b61ad9d354b3b845edd5da9c133",
          2803397710LL, 13, "CC BY 4.0", "https://drumgizmo.org/wiki/doku.php?id=kits:drskit" },
        { "MuldjordKit", "MuldjordKit 3", "Studio kit, 16 mics",
          "https://drumgizmo.org/kits/MuldjordKit/MuldjordKit3.zip", "8a66a3e90bbf15687b2d34fd355024f2",
          2536576789LL, 16, "CC BY 4.0", "https://drumgizmo.org/wiki/doku.php?id=kits:muldjordkit" },
        { "Aasimonster", "The Aasimonster 2.1", "Big metal kit, 16 tracks",
          "https://drumgizmo.org/kits/Aasimonster/aasimonster2_1.zip", "910aa5a789d34f85c2e7c4a5c5a6b2f9",
          2416291882LL, 16, "CC BY 4.0", "https://drumgizmo.org/wiki/doku.php?id=kits:the_aasimonster" },
        { "CrocellKit", "CrocellKit 1.1", "Large kit, 15 mics",
          "https://drumgizmo.org/kits/CrocellKit/CrocellKit1_1.zip", "fa2be0f847bcd8ddef3830c1523690d3",
          5646502341LL, 15, "CC BY 4.0", "https://drumgizmo.org/wiki/doku.php?id=kits:crocellkit" },
        { "ShittyKit", "ShittyKit 1.2", "Small multi-mic kit, quick to download",
          "https://drumgizmo.org/kits/ShittyKit/ShittyKit1_2.zip", "cbab008a3a4413c6e85b1439d36fe63f",
          369655148LL, 8, "CC BY 4.0", "https://drumgizmo.org/wiki/doku.php?id=kits:shittykit" },
        { "Naked Drums", "Naked Drums", "Yamaha kit (SFZ), 10 round-robins, close + OH + 3 rooms",
          "https://github.com/sfzinstruments/WilkinsonAudio.NakedDrums/archive/407732a548606ac715ad8f3fbac63d9f4df77c0d.zip",
          "5694f31d937eb8427cdf2fa91734cc1d", 1283095413LL, 16, "CC BY 4.0",
          "https://sfzinstruments.github.io/drums/naked_drums" },
        { "SommerhackKit", "Sommerhack 2016", "Percussion: claps, snaps, slapped chair. 2 mics",
          "https://drumgizmo.org/kits/sommerhack-kit.zip", "1b0378066e2b13c0572e08d583cbe813",
          12051095LL, 2, "CC BY 4.0", "https://drumgizmo.org/wiki/doku.php?id=kits:sommerhack-kit" },
    };
    return kits;
}

} // namespace kumdrums
