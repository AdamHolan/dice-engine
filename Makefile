CC ?= cc
AR ?= ar
SQLITE_HEADER_DIR ?= $(if $(wildcard /usr/include/sqlite3.h),/usr/include,vendor)
SQLITE_LIBS ?= $(shell pkg-config --libs sqlite3 2>/dev/null || printf '%s' '-l:libsqlite3.so.0')
CFLAGS ?= -O2 -g
CPPFLAGS += -Iinclude -I$(SQLITE_HEADER_DIR) -I$(BUILD)
WARNINGS = -std=c17 -Wall -Wextra -Wpedantic -Werror
BUILD ?= build
RECEIPT_OWNERSHIP_MAX ?= 128
CPPFLAGS += -DTD_RECEIPT_OWNERSHIP_MAX=$(RECEIPT_OWNERSHIP_MAX)
OWNERSHIP_TEST_BUILD = $(BUILD)-ownership-small
OBJECTS = $(BUILD)/admin_combat.o $(BUILD)/admin_edit.o $(BUILD)/engine.o $(BUILD)/catalog.o $(BUILD)/game.o $(BUILD)/expedition.o $(BUILD)/residents.o $(BUILD)/service.o $(BUILD)/lot.o $(BUILD)/water.o $(BUILD)/pressure.o $(BUILD)/willowbank.o $(BUILD)/combat.o $(BUILD)/encounter.o $(BUILD)/respite.o $(BUILD)/familiar.o $(BUILD)/illusion.o $(BUILD)/targeting.o $(BUILD)/creature_forms.o $(BUILD)/npc.o $(BUILD)/battlefield.o $(BUILD)/spatial.o $(BUILD)/simulation.o
OBJECTS += $(BUILD)/jobs.o $(BUILD)/zones.o $(BUILD)/rest.o $(BUILD)/festival.o $(BUILD)/market.o $(BUILD)/economy.o $(BUILD)/inventory.o $(BUILD)/ammo.o
OBJECTS += $(BUILD)/load.o $(BUILD)/gear.o $(BUILD)/actor_effects.o $(BUILD)/spell_slots.o $(BUILD)/conditions.o $(BUILD)/healing.o $(BUILD)/regeneration.o $(BUILD)/scene.o $(BUILD)/scene_map.o $(BUILD)/expansion.o $(BUILD)/board_areas.o $(BUILD)/rules.o
OBJECTS += $(BUILD)/character.o $(BUILD)/save_migrations.o $(BUILD)/encounter_store.o $(BUILD)/dm.o $(BUILD)/dm_act.o $(BUILD)/social.o $(BUILD)/dm_memory.o $(BUILD)/observation.o $(BUILD)/stealth.o

.PHONY: test-receipt-ownership-overflow
.PHONY: all clean test demo test-combat-areas test-ready
all: $(BUILD)/dice

$(BUILD)/dice: $(BUILD)/treedale
	cp $< $@

demo: all
	sh examples/demo.sh $(BUILD)/dice

test-combat-areas: $(BUILD)/dice
	env -u TREEDALE_TURN_MODE python3 -B tests/combat_areas.py $<

test-ready: $(BUILD)/dice
	env -u TREEDALE_TURN_MODE python3 -B tests/ready.py $<
	env -u TREEDALE_TURN_MODE python3 -B tests/ready_spells.py $<


$(BUILD):
	mkdir -p $@

SPELL_SLOTS = data/spell-slots.json
SPELL_MECH = data/spell-mech.json
SPELL_FACTS = data/spells.json

SPELL_INCLUDES = $(addprefix $(BUILD)/,spell-slots.inc area-spells.inc condition-spells.inc recurring-heals.inc healing-spells.inc direct-spells.inc registered-spells.inc)

$(SPELL_INCLUDES) &: tools/import_spell_data.py $(SPELL_SLOTS) $(SPELL_MECH) $(SPELL_FACTS) | $(BUILD)
	python3 $^ $(BUILD)

$(BUILD)/encounter.o: $(BUILD)/area-spells.inc $(BUILD)/healing-spells.inc $(BUILD)/direct-spells.inc
$(BUILD)/spell_slots.o: $(BUILD)/spell-slots.inc $(BUILD)/registered-spells.inc
$(BUILD)/conditions.o: $(BUILD)/condition-spells.inc
$(BUILD)/regeneration.o: $(BUILD)/recurring-heals.inc
$(BUILD)/respite.o: $(BUILD)/vessel-interior.inc
$(BUILD)/vessel-interior.inc: fixtures/vessel-interior.json | $(BUILD)
	python3 -c 'import json,sys; print(json.dumps(json.dumps(json.load(open(sys.argv[1])))))' $< > $@

SHIPPED_RULE_DEFINITIONS = data/rule-pilot.json
RULE_DEFINITIONS ?= $(SHIPPED_RULE_DEFINITIONS)

.PHONY: validate-rules test-rule-content test-save-compatibility
validate-rules:
	python3 tools/compile_rules.py $(RULE_DEFINITIONS)

test-rule-content: $(BUILD)/treedale
	python3 -B tests/rules.py $(BUILD)/treedale --content

test-save-compatibility: $(BUILD)/treedale
	python3 -B tests/rogue.py $(BUILD)/treedale
	python3 -B tests/combat_sides.py $(BUILD)/treedale
	python3 -B tests/creature_forms.py $(BUILD)/treedale
	python3 -B tests/natural_creatures.py $(BUILD)/treedale
	python3 -B tests/zones.py $(BUILD)/treedale
	python3 -B tests/damaging_areas.py $(BUILD)/treedale
	python3 -B tests/contagion.py $(BUILD)/treedale

test-receipt-ownership-overflow:
	$(MAKE) BUILD=$(OWNERSHIP_TEST_BUILD) RECEIPT_OWNERSHIP_MAX=1 all
	python3 -B tests/ownership_overflow.py $(OWNERSHIP_TEST_BUILD)/treedale

$(BUILD)/rule-pilot.inc: tools/compile_rules.py $(RULE_DEFINITIONS) $(SHIPPED_RULE_DEFINITIONS) | $(BUILD)
	python3 tools/compile_rules.py $(RULE_DEFINITIONS) $@

$(BUILD)/rules.o: $(BUILD)/rule-pilot.inc

$(BUILD)/%.o: src/%.c include/treedale.h | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARNINGS) -MMD -MP -c src/$*.c -o $@

$(BUILD)/libtreedale.a: $(OBJECTS)
	$(AR) rcs $@ $^

$(BUILD)/treedale: $(BUILD)/main.o $(BUILD)/libtreedale.a
	$(CC) $(LDFLAGS) -o $@ $^ $(SQLITE_LIBS)

$(BUILD)/combat-fixture: tests/combat_fixture.c src/game_internal.h $(BUILD)/libtreedale.a
	$(CC) $(CPPFLAGS) -Isrc $(CFLAGS) $(WARNINGS) $(LDFLAGS) -o $@ $< $(BUILD)/libtreedale.a $(SQLITE_LIBS)

$(BUILD)/pending-save: tests/pending_save.c src/game_internal.h $(BUILD)/libtreedale.a
	$(CC) $(CPPFLAGS) -Isrc $(CFLAGS) $(WARNINGS) $(LDFLAGS) -o $@ $< $(BUILD)/libtreedale.a $(SQLITE_LIBS)

# Historical command transcripts depend on implicit turn advancement.
test-reference: export TREEDALE_TURN_MODE=classic
test-reference: $(BUILD)/treedale $(BUILD)/combat-fixture $(BUILD)/pending-save
	python3 -B tests/dm_act.py $(BUILD)/treedale
	python3 -B tests/dm_memory.py $(BUILD)/treedale
	$(BUILD)/combat-fixture
	python3 -B tests/pending_save.py $(BUILD)/pending-save
	python3 tests/smoke.py $(BUILD)/treedale
	python3 -B tests/willowbank.py $(BUILD)/treedale
	python3 -B tests/portable_start.py $(BUILD)/treedale
	python3 -B tests/travel_party.py $(BUILD)/treedale
	python3 -B tests/expedition.py $(BUILD)/treedale
	python3 -B tests/expedition_contact.py $(BUILD)/treedale
	python3 -B tests/residents.py $(BUILD)/treedale
	python3 -B tests/pressure.py $(BUILD)/treedale
	python3 -B tests/expansion.py $(BUILD)/treedale
	python3 -B tests/services.py $(BUILD)/treedale
	python3 -B tests/water.py $(BUILD)/treedale
	python3 -B tests/rogue.py $(BUILD)/treedale
	env -u TREEDALE_TURN_MODE python3 -B tests/fighter.py $(BUILD)/treedale
	env -u TREEDALE_TURN_MODE python3 -B tests/armaments.py $(BUILD)/treedale
	env -u TREEDALE_TURN_MODE python3 -B tests/styles.py $(BUILD)/treedale
	env -u TREEDALE_TURN_MODE python3 -B tests/second_wind.py $(BUILD)/treedale
	env -u TREEDALE_TURN_MODE python3 -B tests/action_surge.py $(BUILD)/treedale
	env -u TREEDALE_TURN_MODE python3 -B tests/ready.py $(BUILD)/treedale
	env -u TREEDALE_TURN_MODE python3 -B tests/ready_spells.py $(BUILD)/treedale
	env -u TREEDALE_TURN_MODE python3 -B tests/combat_areas.py $(BUILD)/treedale
	env -u TREEDALE_TURN_MODE python3 -B tests/champion.py $(BUILD)/treedale
	python3 -B tests/encounters.py $(BUILD)/treedale
	python3 -B tests/combat_sides.py $(BUILD)/treedale
	python3 -B tests/creature_forms.py $(BUILD)/treedale
	python3 -B tests/natural_creatures.py $(BUILD)/treedale
	python3 -B tests/tactics.py $(BUILD)/treedale
	python3 -B tests/terrain.py $(BUILD)/treedale
	python3 -B tests/damage.py $(BUILD)/treedale
	python3 -B tests/spell_slots.py $(BUILD)/treedale
	python3 -B tests/pact.py $(BUILD)/treedale
	python3 -B tests/hex_grants.py $(BUILD)/treedale
	python3 -B tests/misty_step.py $(BUILD)/treedale
	python3 -B tests/agathys.py $(BUILD)/treedale
	python3 -B tests/invisibility.py $(BUILD)/treedale
	python3 -B tests/illusion.py $(BUILD)/treedale
	python3 -B tests/wrath.py $(BUILD)/treedale
	python3 -B tests/respite.py $(BUILD)/treedale
	python3 -B tests/familiar.py $(BUILD)/treedale
	python3 -B tests/combat_help.py $(BUILD)/treedale
	python3 -B tests/chain.py $(BUILD)/treedale
	python3 -B tests/flight.py $(BUILD)/treedale
	python3 -B tests/warlock.py $(BUILD)/treedale
	python3 -B tests/observation.py $(BUILD)/treedale
	python3 -B tests/scouting.py $(BUILD)/treedale
	python3 -B tests/communication.py $(BUILD)/treedale
	python3 -B tests/discovery.py $(BUILD)/treedale
	python3 -B tests/lots.py $(BUILD)/treedale
	python3 -B tests/vision.py $(BUILD)/treedale
	python3 -B tests/stealth.py $(BUILD)/treedale
	python3 -B tests/weapon_guess.py $(BUILD)/treedale
	python3 -B tests/spell_registry.py $(BUILD)/treedale
	python3 -B tests/poison_spray.py $(BUILD)/treedale
	python3 -B tests/inflict_wounds.py $(BUILD)/treedale
	python3 -B tests/rules.py $(BUILD)/treedale
	python3 -B tests/area_damage_parts.py $(BUILD)/treedale
	python3 -B tests/ice_storm.py $(BUILD)/treedale
	python3 -B tests/direct_save_riders.py $(BUILD)/treedale
	python3 -B tests/bless.py $(BUILD)/treedale
	python3 -B tests/modifier_timing.py $(BUILD)/treedale
	python3 -B tests/effect_identity.py $(BUILD)/treedale
	python3 -B tests/target_rejections.py $(BUILD)/treedale
	python3 -B tests/scorching_ray.py $(BUILD)/treedale
	python3 -B tests/conditions.py $(BUILD)/treedale
	python3 -B tests/hold_monster.py $(BUILD)/treedale
	python3 -B tests/healing.py $(BUILD)/treedale
	python3 -B tests/potions.py $(BUILD)/treedale
	python3 -B tests/regeneration.py $(BUILD)/treedale
	python3 -B tests/acid_arrow.py $(BUILD)/treedale
	python3 -B tests/phantasmal_killer.py $(BUILD)/treedale
	python3 -B tests/weird.py $(BUILD)/treedale
	python3 -B tests/flesh_to_stone.py $(BUILD)/treedale
	python3 -B tests/hideous_laughter.py $(BUILD)/treedale
	python3 -B tests/contagion.py $(BUILD)/treedale
	python3 -B tests/restoration.py $(BUILD)/treedale
	python3 -B tests/healing_spells.py $(BUILD)/treedale
	python3 -B tests/forced_movement.py $(BUILD)/treedale
	python3 -B tests/gust_of_wind.py $(BUILD)/treedale
	python3 -B tests/clouds.py $(BUILD)/treedale
	python3 -B tests/hazards.py $(BUILD)/treedale
	python3 -B tests/thorns.py $(BUILD)/treedale
	python3 -B tests/area_restraint.py $(BUILD)/treedale
	python3 -B tests/damaging_areas.py $(BUILD)/treedale
	python3 -B tests/walls.py $(BUILD)/treedale
	python3 -B tests/zones.py $(BUILD)/treedale
	python3 -B tests/rest.py $(BUILD)/treedale
	python3 -B tests/festival.py $(BUILD)/treedale
	python3 -B tests/market.py $(BUILD)/treedale
	python3 -B tests/economy.py $(BUILD)/treedale
	python3 -B tests/inventory.py $(BUILD)/treedale
	python3 -B tests/ammo.py $(BUILD)/treedale
	python3 -B tests/load.py $(BUILD)/treedale
	$(MAKE) test-receipt-ownership-overflow
	python3 -B tests/gear.py $(BUILD)/treedale
	python3 -B tests/actor_effects.py $(BUILD)/treedale
	python3 -B tests/targeted_effects.py $(BUILD)/treedale
	python3 -B tests/scenes.py $(BUILD)/treedale
	python3 -B tests/simulation.py $(BUILD)/treedale
	python3 -B tests/narrator.py $(BUILD)/treedale

clean:
	$(RM) $(BUILD)/dice $(BUILD)/native-tests $(BUILD)/treedale $(BUILD)/combat-fixture $(BUILD)/pending-save $(BUILD)/libtreedale.a $(BUILD)/*.o $(BUILD)/*.d $(SPELL_INCLUDES)
	$(RM) $(OWNERSHIP_TEST_BUILD)/dice $(OWNERSHIP_TEST_BUILD)/treedale $(OWNERSHIP_TEST_BUILD)/combat-fixture $(OWNERSHIP_TEST_BUILD)/libtreedale.a $(OWNERSHIP_TEST_BUILD)/*.o $(OWNERSHIP_TEST_BUILD)/*.d $(OWNERSHIP_TEST_BUILD)/*.inc

-include $(OBJECTS:.o=.d) $(BUILD)/main.d
$(BUILD)/caster-profiles.inc: tools/caster_profiles.py data/caster-profiles.json | $(BUILD)
	python3 $^ $@

$(BUILD)/spell_slots.o: $(BUILD)/caster-profiles.inc

.PHONY: test-grant-reuse
test-grant-reuse: $(BUILD)/treedale
	python3 -B tests/grant_reuse.py $(BUILD) "$(CC)" "$(SQLITE_LIBS)"

include world.mk

# Native test driver uses the same parser and compiled C library as the CLI.
$(BUILD)/test-dispatch.o: src/main.c $(BUILD)/libtreedale.a
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARNINGS) -Dmain=test_dispatch -Dtd_campaign_open=test_open -Dtd_campaign_close=test_close -c $< -o $@

$(BUILD)/native-tests: tests/native/runner.c src/game_internal.h tests/native/steps.h tests/native/output.h tests/native/memory.h tests/native/imports.h tests/native/compiler.h tests/native/contracts.h tests/native/suite.inc $(wildcard tests/native/cases/*.inc) $(BUILD)/test-dispatch.o $(BUILD)/libtreedale.a
	$(CC) $(CPPFLAGS) -Isrc $(CFLAGS) $(WARNINGS) -Wno-overlength-strings $(LDFLAGS) -o $@ $(filter %.c %.o %.a,$^) $(SQLITE_LIBS)

# Compilation uses make -j. Test processes each own their SQLite fixtures.
TEST_JOBS ?= 4
.PHONY: test-reference test-process test-quick native-test-build
native-test-build: $(BUILD)/treedale $(BUILD)/combat-fixture $(BUILD)/pending-save $(BUILD)/native-tests
	$(MAKE) BUILD=$(OWNERSHIP_TEST_BUILD) RECEIPT_OWNERSHIP_MAX=1 all

test-quick: $(BUILD)/treedale $(BUILD)/combat-fixture $(BUILD)/native-tests
	$(BUILD)/combat-fixture
	$(BUILD)/native-tests smoke dm_act poison_spray ice_storm simulation

test: native-test-build
	$(BUILD)/combat-fixture
	$(BUILD)/native-tests --jobs "$(TEST_JOBS)"

test-process: native-test-build
	$(BUILD)/combat-fixture
	$(BUILD)/native-tests --process
