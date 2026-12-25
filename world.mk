# Standalone world-generation experiment, independent of campaign saves.
.PHONY: population test-population
population: $(BUILD)/population.so $(BUILD)/population-wide.so

$(BUILD)/population.so: population/population.c include/population_traits.h population/news.inc population/communities.inc population/preferences.inc population/projects.inc population/encounters.inc population/compact.inc population/village.inc | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARNINGS) -fPIC -shared $< -o $@

$(BUILD)/population-wide.so: population/population.c include/population_traits.h population/news.inc population/communities.inc population/preferences.inc population/projects.inc population/encounters.inc population/compact.inc population/village.inc | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARNINGS) -DWIDE -fPIC -shared $< -o $@

test-population: population
	python3 population/test_population.py $(abspath $(BUILD))
	python3 population/test_news.py $(abspath $(BUILD))
	python3 population/test_communities.py $(abspath $(BUILD))
	python3 population/test_preferences.py $(abspath $(BUILD))
	python3 population/test_projects.py $(abspath $(BUILD))
	python3 population/test_integrated.py $(abspath $(BUILD))
	python3 population/test_resilience.py $(abspath $(BUILD))
	python3 population/test_encounters.py $(abspath $(BUILD))
	python3 population/test_feedback.py $(abspath $(BUILD))
	python3 population/test_compact.py $(abspath $(BUILD))
	python3 population/test_pairing.py $(abspath $(BUILD))
	python3 population/test_review.py $(abspath $(BUILD))
	python3 population/test_village.py $(abspath $(BUILD))

.PHONY: landscape test-landscape
landscape: $(BUILD)/landscape.so

$(BUILD)/landscape.so: landscape/landscape.c landscape/terrain.h landscape/surface.h landscape/noise.h | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARNINGS) -ffp-contract=off -fPIC -shared $< -lm -o $@

test-landscape: landscape
	python3 landscape/test_landscape.py $(abspath $(BUILD))

.PHONY: region test-region
region: $(BUILD)/region
	python3 landscape/region.py $(abspath $(BUILD))/region

$(BUILD)/region: landscape/region.c landscape/region.h landscape/surface.h landscape/noise.h | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARNINGS) -ffp-contract=off $< -lm -o $@

test-region: region test-landscape
	python3 landscape/test_region.py $(abspath $(BUILD))/region
	node landscape/test_region.js

.PHONY: environment test-environment
environment: $(BUILD)/environment
	python3 landscape/environment.py $(abspath $(BUILD))/environment

$(BUILD)/environment: landscape/environment.c landscape/habitat.h landscape/region.h landscape/noise.h | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARNINGS) -ffp-contract=off $< -lm -o $@

test-environment: environment
	python3 landscape/test_environment.py $(abspath $(BUILD))/environment
	node landscape/test_environment.js

.PHONY: founding test-founding
founding: $(BUILD)/founding
	python3 landscape/founding.py $(abspath $(BUILD))/founding

$(BUILD)/founding: landscape/founding.c landscape/walk_heap.h landscape/region.h landscape/habitat.h | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARNINGS) -ffp-contract=off $< -lm -o $@

test-founding: founding
	python3 landscape/test_founding.py $(abspath $(BUILD))/founding
	node landscape/test_founding.js

.PHONY: refine test-refine
refine: $(BUILD)/founding
	python3 landscape/refine.py $(abspath $(BUILD))/founding

test-refine: refine
	python3 landscape/test_refine.py $(abspath $(BUILD))/founding
	node landscape/test_refine.js

.PHONY: viability test-viability
viability: $(BUILD)/viability
	python3 landscape/viability.py $(abspath $(BUILD))/viability

$(BUILD)/viability: landscape/viability.c landscape/region.h landscape/habitat.h landscape/walk_heap.h | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARNINGS) -ffp-contract=off $< -lm -o $@

test-viability: viability
	python3 landscape/test_viability.py $(abspath $(BUILD))/viability
	node landscape/test_viability.js

.PHONY: glade test-glade
glade: $(BUILD)/glade
	python3 landscape/glade.py $(abspath $(BUILD))/glade

$(BUILD)/glade: landscape/glade.c landscape/glade.h landscape/region.h landscape/habitat.h landscape/walk_heap.h landscape/noise.h | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARNINGS) -ffp-contract=off $< -lm -o $@

test-glade: glade
	python3 landscape/test_glade.py $(abspath $(BUILD))/glade
	node landscape/test_glade.js

.PHONY: subsistence test-subsistence
subsistence: $(BUILD)/subsistence
	python3 landscape/subsistence.py $(abspath $(BUILD))/subsistence

$(BUILD)/subsistence: landscape/subsistence.c landscape/glade.h landscape/region.h | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARNINGS) $< -lm -o $@

test-subsistence: subsistence
	python3 landscape/test_subsistence.py $(abspath $(BUILD))/subsistence
	node landscape/test_subsistence.js

.PHONY: labour test-labour
labour: $(BUILD)/labour.so
	python3 landscape/labour.py $(abspath $(BUILD))/labour.so

$(BUILD)/labour.so: landscape/labour.c | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARNINGS) -ffp-contract=off -fPIC -shared $< -lm -o $@

test-labour: labour
	python3 landscape/test_labour.py $(abspath $(BUILD))/labour.so
	node landscape/test_labour.js

.PHONY: review-c2
review-c2: $(BUILD)/founding $(BUILD)/labour.so
	python3 landscape/review.py $(abspath $(BUILD))/founding

.PHONY: settlement test-settlement
settlement: $(BUILD)/settlement.so
	python3 landscape/settlement.py $(abspath $(BUILD))/settlement.so

$(BUILD)/settlement.so: landscape/settlement.c landscape/walk_heap.h | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARNINGS) -fPIC -shared $< -o $@

test-settlement: settlement
	python3 landscape/test_settlement.py $(abspath $(BUILD))/settlement.so
	node landscape/test_settlement.js

.PHONY: rings ring-report
rings: $(BUILD)/settlement.so
	python3 landscape/rings.py $(abspath $(BUILD))/settlement.so
	$(MAKE) ring-report

ring-report:
	python3 landscape/ring_report.py
	node landscape/test_rings.js

.PHONY: founding-day test-founding-day
founding-day: population
	python3 population/founding_day.py $(abspath $(BUILD))

test-founding-day: population
	python3 population/test_founding_day.py $(abspath $(BUILD))
	test -f population/founding_day.html || $(MAKE) founding-day
	node population/test_founding_day.js

.PHONY: supper test-supper
supper: population
	python3 population/supper.py $(abspath $(BUILD))

test-supper: population
	python3 population/test_supper.py $(abspath $(BUILD))
	test -f population/supper.html || $(MAKE) supper
	node population/test_supper.js

.PHONY: supper-links test-supper-links
supper-links: population
	python3 population/supper_links.py $(abspath $(BUILD))

test-supper-links: population
	python3 population/test_supper_links.py $(abspath $(BUILD))
	test -f population/supper_links.html || $(MAKE) supper-links
	node population/test_supper_links.js

.PHONY: reopening test-reopening
reopening: population
	python3 population/reopening.py $(abspath $(BUILD))

test-reopening: population
	python3 population/test_reopening.py $(abspath $(BUILD))
	test -f population/reopening.html || $(MAKE) reopening
	node population/test_reopening.js

.PHONY: forgetting test-forgetting
forgetting: population
	python3 population/forgetting.py $(abspath $(BUILD))

test-forgetting: population
	python3 population/test_forgetting.py $(abspath $(BUILD))
	test -f population/forgetting.html || $(MAKE) forgetting
	node population/test_forgetting.js

.PHONY: audit-merge test-audit-merge
audit-merge: population
	python3 population/merge_audit.py $(abspath $(BUILD))
	python3 population/merge_boundary.py $(abspath $(BUILD))
	python3 population/merge_view.py

test-audit-merge: population
	python3 population/test_merge_audit.py $(abspath $(BUILD))
	test -f population/merge_audit.html || python3 population/merge_view.py
	node population/test_merge_view.js

.PHONY: audit-familiarity test-audit-familiarity
$(BUILD)/familiarity-audit.so: population/familiarity_audit.c | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARNINGS) -fPIC -shared $< -o $@

audit-familiarity: population $(BUILD)/familiarity-audit.so
	python3 population/familiarity_audit.py $(abspath $(BUILD))

test-audit-familiarity: population $(BUILD)/familiarity-audit.so
	python3 population/test_familiarity_audit.py $(abspath $(BUILD))

.PHONY: lasting test-lasting
lasting: population
	python3 population/lasting.py $(abspath $(BUILD))

test-lasting: population
	python3 population/test_lasting.py $(abspath $(BUILD))
	test -f population/lasting.html || $(MAKE) lasting
	node population/test_lasting.js

.PHONY: lifetime test-lifetime
$(BUILD)/lifetime.so: population/lifetime.c | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARNINGS) -fPIC -shared $< -o $@

lifetime: population $(BUILD)/lifetime.so
	python3 population/lifetime.py $(abspath $(BUILD))

test-lifetime: population $(BUILD)/lifetime.so
	python3 population/test_lifetime.py $(abspath $(BUILD))
	test -f population/lifetime.html || $(MAKE) lifetime
	node population/test_lifetime.js

.PHONY: recognition test-recognition
$(BUILD)/recognition.so: population/recognition.c population/lifetime.c | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARNINGS) -fPIC -shared $< -o $@

recognition: population $(BUILD)/recognition.so
	python3 population/recognition.py $(abspath $(BUILD))

test-recognition: population $(BUILD)/lifetime.so $(BUILD)/recognition.so
	python3 population/test_recognition.py $(abspath $(BUILD))

.PHONY: venue-merge test-venue-merge
$(BUILD)/venue.so: population/venue.c population/recognition.c population/lifetime.c | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARNINGS) -fPIC -shared $< -o $@

venue-merge: population $(BUILD)/venue.so
	python3 population/venue.py $(abspath $(BUILD))

test-venue-merge: population $(BUILD)/venue.so
	python3 population/test_venue.py $(abspath $(BUILD))

.PHONY: attendance test-attendance
attendance: population $(BUILD)/venue.so
	python3 population/attendance.py $(abspath $(BUILD))

test-attendance: population $(BUILD)/venue.so
	python3 population/test_attendance.py $(abspath $(BUILD))

.PHONY: test-supper-scene
test-supper-scene: population $(BUILD)/venue.so $(BUILD)/treedale
	python3 population/supper_scene.py $(abspath $(BUILD))

.PHONY: test-npc
test-npc: test-supper-scene
	python3 population/test_npc.py $(abspath $(BUILD))

.PHONY: test-village-probe
test-village-probe: population $(BUILD)/venue.so $(BUILD)/treedale
	python3 population/village_probe.py $(abspath $(BUILD))

.PHONY: village-candidates test-village-candidates
village-candidates test-village-candidates: population $(BUILD)/landscape.so $(BUILD)/settlement.so
	python3 population/village_candidates.py $(abspath $(BUILD)) $(if $(filter test-village-candidates,$@),--check)
	node population/test_village_candidates.js

.PHONY: test-village-link
test-village-link: population $(BUILD)/landscape.so $(BUILD)/settlement.so $(BUILD)/treedale
	python3 population/pin_village.py $(abspath $(BUILD)) --check
	python3 population/test_village_link.py $(abspath $(BUILD))

.PHONY: ripple test-ripple
ripple: population $(BUILD)/landscape.so $(BUILD)/settlement.so
	python3 -B population/ripple.py $(abspath $(BUILD))
	python3 -B population/ripple_view.py

test-ripple: population $(BUILD)/landscape.so $(BUILD)/settlement.so
	python3 -B population/test_ripple.py $(abspath $(BUILD))

.PHONY: atlas test-world world-survey
atlas: landscape
	python3 landscape/atlas.py
	node landscape/test_atlas.js

test-world: test-social-residents test-population test-landscape test-village-link test-ripple test-npc test-village-probe

# Keep the archive stages ordered even if the caller enabled parallel builds.
world-survey: atlas
	$(MAKE) test-region
	$(MAKE) test-environment
	$(MAKE) test-founding
	$(MAKE) test-refine
	$(MAKE) test-viability
	$(MAKE) test-glade
	$(MAKE) test-subsistence
	$(MAKE) test-labour
	$(MAKE) test-settlement

# Social routes use real local terrain. Rebuild omitted databases from seeds.
.PHONY: world-inputs
world-inputs:
	test -f landscape/regions.sqlite || $(MAKE) region
	test -f landscape/habitats.sqlite || $(MAKE) environment
	test -f landscape/glade.sqlite || $(MAKE) glade

test-supper-scene test-village-probe attendance test-attendance supper supper-links: world-inputs
test-village-candidates: village-candidates
test-supper test-supper-links: world-inputs
supper supper-links test-supper test-supper-links: landscape/snapshots.sqlite

landscape/snapshots.sqlite: | landscape
	python3 landscape/atlas.py

# ENV1 · local terrain, excavation and route comparison. No campaign data.
ENV1_DIR = landscape/env1
ENV1_LIBS = $(BUILD)/landscape.so $(BUILD)/population.so $(BUILD)/env1_surface.so $(BUILD)/env1_workings.so
$(BUILD)/env1_surface.so: $(ENV1_DIR)/surface.c landscape/walk_heap.h | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARNINGS) -ffp-contract=off -fPIC -shared $< -lm -o $@

$(BUILD)/env1_workings.so: $(ENV1_DIR)/workings.c | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARNINGS) -ffp-contract=off -fPIC -shared $< -lm -o $@

.PHONY: env1 test-env1
env1: $(ENV1_LIBS)
	python3 -B $(ENV1_DIR)/experiment.py $(abspath $(BUILD))

test-env1: $(ENV1_LIBS)
	python3 -B $(ENV1_DIR)/test_inputs.py --sample
	python3 -B $(ENV1_DIR)/test_surface.py
	python3 -B $(ENV1_DIR)/test_workings.py
	python3 -B $(ENV1_DIR)/test_travel.py
	python3 -B $(ENV1_DIR)/test_experiment.py

# ENV1a · compare fixed placements with the original ENV1 libraries.
ENV1A_DIR = landscape/env1a
.PHONY: env1a test-env1a
env1a: $(ENV1_LIBS)
	python3 -B $(ENV1A_DIR)/experiment.py $(abspath $(BUILD))

test-env1a: $(ENV1_LIBS)
	python3 -B $(ENV1A_DIR)/test_pairs.py
	python3 -B $(ENV1A_DIR)/test_geometry.py
	python3 -B $(ENV1A_DIR)/test_journeys.py
	python3 -B $(ENV1A_DIR)/test_atlas.py
	python3 -B $(ENV1A_DIR)/test_experiment.py

# ENV1b · isolate the zero-cost digger. All other libraries are identical.
ENV1B = $(BUILD)/env1b
$(ENV1B)/env1_workings.so: $(ENV1_DIR)/workings.c | $(BUILD)
	mkdir -p $(ENV1B)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARNINGS) -DENV1_TURN_COST=0 -ffp-contract=off -fPIC -shared $< -lm -o $@

.PHONY: env1b test-env1b
env1b: $(ENV1_LIBS) $(ENV1B)/env1_workings.so
	cp $(filter-out $(BUILD)/env1_workings.so,$(ENV1_LIBS)) $(ENV1B)/
	python3 -B landscape/env1b/compare.py $(abspath $(BUILD))

test-env1b: env1b
	python3 -B landscape/env1b/test_compare.py $(abspath $(BUILD))

# ENV1c · each turn cost gets a separate native library path.
ENV1C = $(BUILD)/env1c
ENV1C_COSTS = 0 250 500 750 1000 1250 1500 1750 2000
$(ENV1C)/%/env1_workings.so: $(ENV1_DIR)/workings.c $(filter-out $(BUILD)/env1_workings.so,$(ENV1_LIBS))
	mkdir -p $(@D)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARNINGS) -DENV1_TURN_COST=$* -ffp-contract=off -fPIC -shared $< -lm -o $@
	cp $(filter %.so,$^) $(@D)/

.PHONY: env1c test-env1c
env1c: $(foreach c,$(ENV1C_COSTS),$(ENV1C)/$(c)/env1_workings.so)
	python3 -B landscape/env1c/sweep.py $(abspath $(BUILD)) $(ENV1C_COSTS)

test-env1c: env1c env1b
	python3 -B landscape/env1c/test_sweep.py $(abspath $(BUILD))

# ENV2 · dated kiln orders on the original ENV1 workings.
.PHONY: env2 test-env2
env2: $(ENV1_LIBS)
	python3 -B landscape/env2/kiln.py $(abspath $(BUILD))

test-env2: env2
	python3 -B landscape/env2/test_kiln.py $(abspath $(BUILD))

# ENV3 · apply the ENV2 order to the aligned ENV1 sample.
.PHONY: env3 test-env3
env3: $(ENV1_LIBS)
	python3 -B landscape/env3/survey.py $(abspath $(BUILD))

test-env3: env3
	python3 -B landscape/env3/test_survey.py $(abspath $(BUILD))

.PHONY: test-social-residents
test-social-residents: population $(BUILD)/treedale
	env -u TREEDALE_TURN_MODE python3 -B population/test_social_residents.py $(abspath $(BUILD))
