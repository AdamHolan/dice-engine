#include "game_internal.h"

#include <stdio.h>
#include <string.h>

// One active PC per save. Never adopt a scenario NPC by matching its name or ID.


typedef struct {
    bool bound, following;
    TdNpc npc;
} Bond;

static bool load(sqlite3 *db, const TdPlayState *state, Bond *bond, TdError *error)
{
    sqlite3_stmt *q = NULL;
    if (!td_prepare(db, &q, "SELECT following FROM familiar_bond WHERE owner=?1 AND spirit='" TD_SPIRIT_ID "'", error))
        return false;
    td_bind_text(q, 1, state->actor.id);
    int rc = sqlite3_step(q);
    bond->bound = rc == SQLITE_ROW;
    bond->following = bond->bound && sqlite3_column_int(q, 0);
    sqlite3_finalize(q);
    if (!bond->bound) return rc == SQLITE_DONE || td_fail(error, "Cannot read familiar bond.");
    bool found;
    return td_npc_load(db, TD_SPIRIT_ID, &bond->npc, &found, error)
        && (found || td_fail(error, "Missing bonded spirit."));
}

static bool bind_spirit(sqlite3 *db, const TdPlayState *state, TdError *error)
{
    const TdCasterProfile *p = state->profile;
    TdNpc npc = {.id=TD_SPIRIT_ID, .hp=p->familiar_hp, .max_hp=p->familiar_hp, .base_ac=p->familiar_ac,
                 .dexterity=p->familiar_dex, .side=TD_SIDE_PARTY};
    strcpy(npc.name, p->familiar);
    strcpy(npc.location_id, state->location_id);
    if (!strcmp(state->actor.id, TD_SPIRIT_ID)) return td_fail(error, "Spirit ID already in use.");
    if (!td_insert_npc(db, &npc, error)
        || !td_execute(db, "INSERT INTO world_record(id,kind,title,gm_only,body) VALUES("
                           "'" TD_SPIRIT_AWAY "','offstage','Absent spirit',1,'{}')", error)) return false;
    sqlite3_stmt *q = NULL;
    if (!td_prepare(db, &q, "INSERT INTO familiar_bond(owner,spirit,walk,following) VALUES(?1,'" TD_SPIRIT_ID "',?2,1)", error))
        return false;
    td_bind_text(q, 1, state->actor.id);
    sqlite3_bind_int(q, 2, p->familiar_walk);
    bool ok = td_step_done(db, q, error);
    sqlite3_finalize(q);
    return ok;
}

bool td_familiar_view(sqlite3 *db, const TdPlayState *state, TdGameView *view, TdError *error)
{
    if (!state->profile || !state->profile->familiar) return true;
    Bond b = {0};
    if (!load(db, state, &b, error)) return false;
    bool together = true;
    if (b.bound && !td_scout_together(db, TD_SPIRIT_ID, &together, error)) return false;
    const char *status = !b.bound ? "unbound" : !b.npc.hp ? "defeated" :
        !strcmp(b.npc.location_id, TD_SPIRIT_AWAY) ? "dismissed" :
        !together || strcmp(b.npc.location_id, state->location_id) ? "away" : NULL;
    if (status) strcpy(view->familiar, status);
    else snprintf(view->familiar, sizeof view->familiar, TD_SPIRIT_ID " %s %d/%d",
                  b.following ? "following" : "staying", b.npc.hp, b.npc.max_hp);
    if (!status && b.npc.invisible) strcat(view->familiar, " invisible");
    return true;
}

bool td_familiar_follow(sqlite3 *db, const TdPlayState *before, const TdPlayState *after, TdError *error)
{
    if (!after->profile || !after->profile->familiar || after->pocket.until || before->pocket.until
        || !strcmp(before->location_id, after->location_id)) return true;
    Bond b = {0};
    if (!load(db, after, &b, error)) return false;
    if (!b.following || !b.npc.hp || b.npc.petrified || strcmp(b.npc.location_id, before->location_id)) return true;
    bool together;
    if (!td_scout_together(db, TD_SPIRIT_ID, &together, error)) return false;
    if (!together) return true;
    strcpy(b.npc.location_id, after->location_id);
    return td_npc_update(db, &b.npc, error);
}

bool td_familiar_apply(sqlite3 *db, TdPlayState *state, TdPlayDice *dice, TdError *error)
{
    if (!state->profile || !state->profile->familiar) return td_fail(error, "No familiar feature.");
    const char *action = dice->command->action, *target = dice->command->target;
    Bond b = {0};
    if (!load(db, state, &b, error)) return false;
    bool ritual = !strcmp(action, "ritual");
    const char *message;
    if (!strcmp(action, "familiar-vanish")) {
        bool together;
        if (!td_scout_together(db, TD_SPIRIT_ID, &together, error)) return false;
        if (*target || !state->profile->familiar_invisibility || !b.bound || !b.npc.hp
            || b.npc.invisible || b.npc.petrified || !together || strcmp(b.npc.location_id, state->location_id))
            return td_fail(error, "A present visible familiar with Invisibility is required.");
        b.npc.invisible = true;
        if (!td_npc_update(db, &b.npc, error)) return false;
        state->seconds += 6;
        dice->familiar_event = "vanish";
        message = "The familiar turns invisible.";
    } else if (ritual || !strcmp(action, "cast")) {
        int duration = ritual ? 4200 : 3600;
        int *slots = &state->spell_slots[state->profile->slot_level - 1];
        if (strcmp(target, "find-familiar")) return td_fail(error, "Use ritual find-familiar.");
        if (b.npc.hp) return td_fail(error, "Your spirit still lives. Recall it if dismissed.");
        if (!ritual && !*slots) return td_fail(error, "No pact slot remaining.");
        if (state->seconds > INT32_MAX - duration) return td_fail(error, "Casting exceeds clock limit.");
        TdInventoryItem brazier = {0};
        if (!td_inventory_find(db, "Brass brazier", &brazier, error)) return false;
        if (!brazier.quantity) return td_fail(error, "Find Familiar requires a brass brazier.");
        int units = 0, copper = 0;
        if (!td_spend_component(db, state, "Familiar incense", 1000, false, &units, &copper, error)) return false;
        td_end_concentration(state);
        state->seconds += duration;
        if (!ritual) --*slots;
        if (!b.bound) {
            if (!bind_spirit(db, state, error)) return false;
        } else {
            b.npc.hp = b.npc.max_hp;
            b.npc.caltrops_wound = b.npc.petrified = false;
            strcpy(b.npc.location_id, state->location_id);
            if (!td_npc_update(db, &b.npc, error)) return false;
        }
        dice->familiar_event = ritual ? "ritual" : "cast";
        message = "The familiar appears. One 10 gp offering burns away.";
    } else {
        if (!b.npc.hp) return td_fail(error, "Cast Find Familiar first.");
        bool dismissed = !strcmp(b.npc.location_id, TD_SPIRIT_AWAY);
        if (!strcmp(action, "order-familiar")) {
            bool stay = !strcmp(target, "stay");
            bool together;
            if (!td_scout_together(db, TD_SPIRIT_ID, &together, error)) return false;
            if (!together || (!stay && strcmp(target, "follow")) || strcmp(state->location_id, b.npc.location_id))
                return td_fail(error, "Order a present familiar to stay or follow.");
            if (!td_execute(db, stay ? "UPDATE familiar_bond SET following=0 WHERE spirit='" TD_SPIRIT_ID "'"
                                     : "UPDATE familiar_bond SET following=1 WHERE spirit='" TD_SPIRIT_ID "'", error)) return false;
            dice->familiar_event = stay ? "stay" : "follow";
            message = stay ? "Your familiar stays here." : "Your familiar follows you.";
        } else {
            bool recall = !strcmp(action, "recall-familiar");
            if (*target || recall != dismissed) return td_fail(error, "Invalid familiar transition or target.");
            b.npc.invisible = false;
            strcpy(b.npc.location_id, recall ? state->location_id : TD_SPIRIT_AWAY);
            if (!td_npc_update(db, &b.npc, error)) return false;
            state->seconds += 6;
            dice->familiar_event = recall ? "recall" : "dismiss";
            message = recall ? "Your familiar returns beside you." : "Your familiar disappears.";
        }
    }
    if (strcmp(action, "dismiss-familiar")) {
        bool pin = !strcmp(action, "order-familiar") ? !strcmp(target, "stay") : b.bound && !b.following;
        if (!td_scout_pin(db, TD_SPIRIT_ID, pin, error)) return false;
    }
    snprintf(dice->result->message, sizeof dice->result->message, "%s", message);
    return true;
}

// The owner gives up the one attack in this level-three loadout. The spirit
// attacks from its own square with its own senses and reaction.
bool td_chain_attack(sqlite3 *db, TdPlayState *state, TdEncounter *e, TdPlayDice *dice, TdError *error)
{
    if (!state->profile || !state->profile->chain_attack.piercing_die || e->fighters[0].form.kind)
        return td_fail(error, "This actor cannot substitute a familiar attack.");
    Bond bond = {0};
    if (!load(db, state, &bond, error)) return false;
    int seat = td_explicit_combat_target(state, e, "npc:" TD_SPIRIT_ID);
    if (!bond.bound || seat <= 0 || !e->fighters[seat].npc.familiar_walk || td_opposing_sides(e, 0, seat)
        || e->fighters[seat].form.kind || td_incapacitated(e, seat) || !td_reaction_available(e, seat))
        return td_fail(error, "Your bonded familiar must be present and able to react.");
    int target = td_explicit_combat_target(state, e, dice->command->target);
    if (target <= 0) return td_fail(error, "Name an opposing creature for the familiar.");
    TdActorRef source = td_combatant_ref(state, e, seat), victim = td_combatant_ref(state, e, target);
    TdTargetCheck check;
    if (!td_target_check(db, state, e, source, (TdTargetRef){.kind=TD_TARGET_ACTOR, .actor=victim},
        (TdTargetPolicy){.range_cells=1, .require_opposing=true, .require_line_of_effect=true},
        &check, error)) return false;
    if (!check.eligible) return td_fail(error, "The familiar needs a located opponent within five feet and a clear path.");

    const TdChainAttack *rule = &state->profile->chain_attack;
    TdFighter *spirit = &e->fighters[seat];
    spirit->reaction = false;
    dice->chain_used = true;
    bool paralyzed = td_paralyzed(e, target);
    TdEdge edge;
    TdMeleeResult attack;
    int ac = td_combatant_ac(state, e, target) + td_board_cover(e, seat, target);
    if (!td_condition_attack_edge(state, e, dice, seat, target, TD_DEX, paralyzed, false, &edge, error)
        || !td_combat_attack_dice(state, e, seat, dice,
            rule->to_hit, ac, 1, rule->piercing_die, rule->bonus, 0,
            NULL, edge, paralyzed, &attack, error)) return false;
    // The opening strike can become observable as the spirit appears.
    dice->chain_observed = td_actor_visible(e, e->fighters, spirit)
        && td_actor_visible(e, e->fighters, &e->fighters[target]);
    if (attack.hit) {
        TdDamagePart parts[2] = {{attack.damage, TD_PIERCING}, {0, TD_POISON}};
        if (rule->poison_d6) {
            int total;
            if (!td_combat_save(state, e, target, dice,
                td_fighter_save_modifier(state, e, target, TD_CON), rule->con_dc,
                td_condition_save_edge(e, target, TD_CON), &total, &dice->chain_saved, error)) return false;
            for (int i = 0; i < rule->poison_d6; ++i) {
                int roll = td_play_die(dice, 6, error);
                if (!roll) return false;
                parts[1].amount += roll;
            }
            if (dice->chain_saved) parts[1].amount /= 2;
        }
        int resolved[2] = {0};
        if (!td_resolve_damage_event(state, e, dice, target, parts, rule->poison_d6 ? 2 : 1,
                false, 1, 1, attack.critical, resolved, &attack.damage, NULL, 0, error)) return false;
        dice->chain_piercing = resolved[0];
        dice->chain_poison = resolved[1];
    }
    dice->melee = (TdMeleeReceipt){source, victim, attack.attack_total, attack.damage, attack.hit, attack.critical};
    snprintf(dice->result->message, sizeof dice->result->message, "Your familiar spent its reaction to attack.");
    return true;
}
