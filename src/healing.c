#include "game_internal.h"

#include <stdio.h>

int td_restore_hp(int *hp, int maximum, int amount)
{
    int missing = maximum - *hp;
    if (amount <= 0 || missing <= 0) return 0;
    int restored = amount < missing ? amount : missing;
    *hp += restored;
    return restored;
}

void td_apply_actor_healing(TdPlayState *state, TdNpc *npc, bool blocked, TdHealingResult *result)
{
    result->restored = 0;
    result->blocked = blocked;
    if (blocked) return;

    if (npc) {
        if (npc->hp > 0) result->restored = td_restore_hp(&npc->hp, npc->max_hp, result->amount);
        if (result->restored) npc->caltrops_wound = false;
    } else if (state->death_failures < 3) {
        result->restored = td_restore_hp(&state->hp, state->max_hp, result->amount);
        if (result->restored) {
            state->death_successes = state->death_failures = 0;
            state->caltrops_wound = false;
        }
    }
}

void td_apply_combat_healing(TdPlayState *state, TdEncounter *encounter, int target, TdHealingResult *result)
{
    TdCreatureForm *form = encounter ? &encounter->fighters[target].form : NULL;
    if (form && form->kind) {
        result->blocked = td_healing_blocked(encounter, target);
        result->restored = result->blocked ? 0
            : td_restore_hp(&form->hp, td_form_rule(form->kind)->hp, result->amount);
        if (result->restored) form->caltrops_wound = false;
        return;
    }
    TdNpc *npc = target ? &encounter->fighters[target].npc : NULL;
    td_apply_actor_healing(state, npc, encounter && td_healing_blocked(encounter, target), result);
    if (!target && encounter) encounter->player_caltrops_wound = state->caltrops_wound;
}

bool td_second_wind(TdCampaign *campaign, TdPlayState *state, TdEncounter *encounter,
                    TdPlayDice *dice, TdError *error)
{
    if (*dice->command->target || state->actor.character_class != TD_FIGHTER)
        return td_fail(error, "Second Wind is a Fighter action and takes no target.");
    if (state->second_wind_spent)
        return td_fail(error, "Second Wind requires a completed short or long rest.");
    TdFighter *player = encounter->count ? &encounter->fighters[0] : NULL;
    if (player && (player->form.kind || player->bonus != TD_BONUS_READY))
        return td_fail(error, "Second Wind needs your normal form and an available bonus action.");
    const TdRuleProgram *rule = td_rule_find(TD_RULE_HEALING_ABILITY, "second-wind");
    if (!rule) return td_fail(error, "Missing Second Wind rule.");
    TdHealingResult *healing = &dice->healing;
    healing->ability = rule->id;
    healing->caster.kind = TD_PLAYER_ACTOR;
    snprintf(healing->caster.id, sizeof healing->caster.id, "%s", state->actor.id);
    healing->target = healing->caster;
    healing->bonus_spent = player != NULL;
    TdRuleFrame frame = {
        .campaign = campaign, .state = state, .encounter = encounter, .dice = dice,
        .count = rule->pool.count, .sides = rule->pool.sides,
        .bonus = rule->pool.bonus + state->actor.level,
    };
    if (!td_rule_execute(rule, &frame, error)) return false;
    if (player) player->bonus = TD_BONUS_USED;
    state->second_wind_spent = true;
    snprintf(dice->result->message, sizeof dice->result->message,
             "You use Second Wind and regain %d HP.%s", healing->restored,
             healing->blocked ? " Healing is blocked." : "");
    return true;
}

bool td_drink_healing_potion(TdCampaign *campaign, TdPlayState *state, TdEncounter *encounter,
                             TdPlayDice *dice, TdError *error)
{
    const char *requested = dice->command->target;
    if (!*requested) requested = "Potion of Healing";
    TdInventoryItem item;
    if (!td_inventory_find(campaign->db, requested, &item, error)) return false;
    if (!item.id) return td_fail(error, "You do not carry '%s'.", requested);
    if (item.unidentified) return td_fail(error, "Identify %s before drinking it.", item.name);

    const char *identity = item.catalog_name[0] ? item.catalog_name : item.name;
    const TdRuleProgram *rule = td_rule_find(TD_RULE_DRINK, identity);
    if (!rule) return td_fail(error, "%s is not a supported healing potion.", item.name);

    TdHealingResult *healing = &dice->healing;
    healing->item = rule->item;
    healing->item_remaining = item.quantity - 1;
    healing->caster.kind = healing->target.kind = TD_PLAYER_ACTOR;
    snprintf(healing->caster.id, sizeof healing->caster.id, "%s", state->actor.id);
    snprintf(healing->target.id, sizeof healing->target.id, "%s", state->actor.id);
    TdRuleFrame frame = {
        .campaign = campaign, .state = state, .encounter = encounter, .dice = dice, .item = &item,
        .count = rule->pool.count, .sides = rule->pool.sides, .bonus = rule->pool.bonus,
    };
    if (!td_rule_execute(rule, &frame, error)) return false;
    if (encounter->count) {
        if (!td_load_read(campaign, state, &state->combat_load, &state->load_size, NULL, NULL, error)) return false;
        td_load_refresh_combat(state, encounter, false);
    }
    const char *blocked = healing->blocked ? " Chill Touch prevents the healing." : "";
    snprintf(dice->result->message, sizeof dice->result->message,
             "You drink %s and regain %d HP.%s %d left in the stack.",
             item.name, healing->restored, blocked, healing->item_remaining);
    return true;
}
