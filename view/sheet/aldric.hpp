#pragma once
#include <string>
#include <string_view>

namespace sheet::aldric {
using Text=std::string_view;
// A single read-only example. Bonuses, saves and inventory are supplied
// observations. The viewer neither calculates rules nor equips anything.
inline constexpr Text hero="Aldric Vale", vocation="Fighter Lv 4";
inline constexpr int current=32, maximum=38;
inline const std::string health=std::to_string(current)+" / "+std::to_string(maximum);
struct Field {
    Text label,context,value,detail;
};
inline const Field profile[]={
    {"Strength",    "16   +3","+5 save","Trained in Strength saves."},
    {"Dexterity",   "12   +1","+1 save","Quick enough to catch a loose rein."},
    {"Constitution","14   +2","+4 save","Trained in Constitution saves."},
    {"Intelligence","10   +0","+0 save","Reads Common and Dwarvish."},
    {"Wisdom",      "13   +1","+1 save","Trained in Perception and Survival."},
    {"Charisma",    " 8   -1","-1 save","More at ease with the road patrol."},
    {"Hit points","Current",health,"Six points below maximum."},
    {"Armor class","Mail","17","Chain mail and Defence fighting style."},
    {"Initiative","DEX","+1","No other initiative bonuses."},
    {"Speed","Walking","30 ft","Walking speed on clear ground."},
    {"Proficiency","Level 4","+2","Included in trained skills and saves."},
    {"Perception","Passive","13","Active Perception is on the Skills tab."},
    {"Hit dice","d10","3 / 4","One hit die spent since the last rest."},
    {"Second Wind","Recovery","1 / 1","One use left before the next rest."},
    {"Action Surge","Burst","0 / 1","Spent on the way to Emberford."},
    {"Conditions","Current","None","No conditions recorded."},
    {"Background","Soldier","Scout","Former scout on the western road."},
    {"Languages","Spoken","2","Common and Dwarvish."}
};
inline constexpr Field skills[]={
    {"Acrobatics","DEX","+1","Balance and controlled movement."},
    {"Animal Handling","WIS","+1","Settle a nervous mount."},
    {"Arcana","INT","+0","Recognize traces of magic."},
    {"Athletics","STR  *","+5","Trained. Climbing, swimming, jumping."},
    {"Deception","CHA","-1","Conceal your intentions."},
    {"History","INT","+0","Recall people, places and events."},
    {"Insight","WIS","+1","Read a stranger's intentions."},
    {"Intimidation","CHA  *","+1","Trained. Project a credible threat."},
    {"Investigation","INT","+0","Reason from the evidence at hand."},
    {"Medicine","WIS","+1","Recognize a wound or illness."},
    {"Nature","INT","+0","Identify plants, terrain and weather."},
    {"Perception","WIS  *","+3","Trained. Passive Perception is 13."},
    {"Performance","CHA","-1","Hold an audience's attention."},
    {"Persuasion","CHA","-1","Win someone over in conversation."},
    {"Religion","INT","+0","Recognize rites and sacred symbols."},
    {"Sleight of Hand","DEX","+1","Handle small objects discreetly."},
    {"Stealth","DEX","+1","Chain mail makes quiet travel hard."},
    {"Survival","WIS  *","+3","Trained. Follow tracks or find food."}
};
inline constexpr Field pack[]={
    {"Longsword","At hip","+5 hit","1d8 + 3 slashing, one-handed."},
    {"Chain mail","Worn","16 AC","Heavy armor. Disadvantage on Stealth."},
    {"Shortbow","Slung","+3 hit","1d6 + 1 piercing. Range 80 / 320 ft."},
    {"Arrows","Quiver","17","Three empty slots in the quiver."},
    {"Dagger","Belt","+5 hit","A worn leather grip. 1d4 + 3 piercing."},
    {"Lantern","Pack","1","Hooded lantern. Currently unlit."},
    {"Oil","Pack","2 flasks","Wrapped in cloth to keep them quiet."},
    {"Hemp rope","Pack","50 ft","Coiled beneath the bedroll."},
    {"Waterskin","Belt","1","Filled at the last crossing."},
    {"Rations","Pack","4 days","Oatcakes, dried pears and salt pork."},
    {"Bedroll","Strapped","1","Smoke still clings to the wool."},
    {"Tinderbox","Pack","1","Flint, steel and dry tinder."},
    {"Chalk","Pouch","3 sticks","One stick has snapped in half."},
    {"Patrol badge","Pocket","1","A copper finch with a bent pin."},
    {"Coin purse","Belt","12 gp","Also holds 7 sp and 3 cp."}
};
// Each score and modifier comes from the same entry as the full sheet.
inline Text score(int i) { return profile[i].context.substr(0,2); }
inline Text modifier(int i) { return profile[i].context.substr(profile[i].context.size()-2); }

enum Trait { Health=6, Armor, Initiative, Speed, Proficiency, Passive, HitDice, Wind, Surge, Conditions };
inline constexpr Text shortName[]={"STR","DEX","CON","INT","WIS","CHA"};

} // namespace sheet::aldric
