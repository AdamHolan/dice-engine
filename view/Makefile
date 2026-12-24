OUT := ../build/view/v0
CXXFLAGS ?= -O2 -g
CXXFLAGS += -std=c++17 -Wall -Wextra -Wpedantic
V0_CFLAGS = $(shell pkg-config --cflags freetype2 fontconfig)
LIBS = $(shell pkg-config --libs freetype2 fontconfig)
COMMON := $(OUT)/canvas.o $(OUT)/draw.o
STYLE ?= plan

.PHONY: all run check smoke clean
all: $(OUT)/view

run: all
	$(OUT)/view $(STYLE)

check: $(OUT)/check
	$(OUT)/check $(OUT)

smoke: all
	$(OUT)/view --smoke

$(OUT)/view: $(COMMON) $(OUT)/window.o
	$(CXX) $(LDFLAGS) $^ $(LIBS) -lX11 -o $@

$(OUT)/check: $(COMMON) $(OUT)/check.o
	$(CXX) $(LDFLAGS) $^ $(LIBS) -lpng -o $@

$(OUT)/%.o: %.cpp
	mkdir -p $(OUT)
	$(CXX) $(CPPFLAGS) $(V0_CFLAGS) $(CXXFLAGS) -MMD -MP -c $< -o $@

-include $(OUT)/*.d

clean:
	$(RM) $(OUT)/*.o $(OUT)/*.d $(OUT)/view $(OUT)/check $(OUT)/sample-*.png

LAB := ../build/view/v0a
LAB_COMMON := $(LAB)/study.o $(LAB)/screen.o $(LAB)/landscape.o

.PHONY: lab lab-build lab-check lab-clean
lab: lab-build
	$(LAB)/lab $(LAB_FLAGS)

lab-build: $(LAB)/lab

$(LAB)/lab: $(LAB_COMMON) $(LAB)/terminal.o $(LAB)/main.o
	$(CXX) $(LDFLAGS) $^ -o $@

$(LAB)/%.o: lab/%.cpp
	mkdir -p $(LAB)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -MMD -MP -c $< -o $@

-include $(LAB)/*.d

lab-clean:
	$(RM) $(LAB)/*.o $(LAB)/*.d $(LAB)/lab $(LAB)/check

lab-check: lab-build $(LAB)/check
	$(LAB)/check
	python3 -B lab/test_terminal.py $(LAB)/lab

$(LAB)/check: $(LAB_COMMON) $(LAB)/check.o
	$(CXX) $(LDFLAGS) $^ -o $@

ROAD := ../build/view/v0b
ROAD_COMMON := $(ROAD)/map.o $(ROAD)/scene.o $(ROAD)/climate.o $(ROAD)/layers.o $(ROAD)/view.o $(LAB)/screen.o

.PHONY: road road-build road-check road-clean
road: road-build
	$(ROAD)/road $(ROAD_FLAGS)

road-build: $(ROAD)/road

$(ROAD)/road: $(ROAD_COMMON) $(ROAD)/main.o $(LAB)/terminal.o
	$(CXX) $(LDFLAGS) $^ -o $@

$(ROAD)/%.o: road/%.cpp
	mkdir -p $(ROAD)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -MMD -MP -c $< -o $@

-include $(ROAD)/*.d

road-clean:
	$(RM) $(ROAD)/*.o $(ROAD)/*.d $(ROAD)/road $(ROAD)/check

road-check: road-build $(ROAD)/check
	$(ROAD)/check
	python3 -B lab/test_terminal.py $(ROAD)/road --road

$(ROAD)/check: $(ROAD_COMMON) $(ROAD)/check.o
	$(CXX) $(LDFLAGS) $^ -o $@

FOREST := ../build/view/v0d
FOREST_COMMON := $(FOREST)/walk.o $(FOREST)/wood.o $(ROAD_COMMON)

.PHONY: forest forest-build forest-check forest-clean
forest: forest-build
	$(FOREST)/forest $(FOREST_FLAGS)

forest-build: $(FOREST)/forest

$(FOREST)/forest: $(FOREST_COMMON) $(FOREST)/main.o $(LAB)/terminal.o
	$(CXX) $(LDFLAGS) $^ -o $@

$(FOREST)/%.o: forest/%.cpp
	mkdir -p $(FOREST)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -MMD -MP -c $< -o $@

-include $(FOREST)/*.d

forest-clean:
	$(RM) $(FOREST)/*.o $(FOREST)/*.d $(FOREST)/forest $(FOREST)/check

forest-check: forest-build $(FOREST)/check
	$(FOREST)/check
	python3 -B lab/test_terminal.py $(FOREST)/forest --forest

$(FOREST)/check: $(FOREST_COMMON) $(FOREST)/check.o
	$(CXX) $(LDFLAGS) $^ -o $@

VILLAGE := ../build/view/v0e
VILLAGE_COMMON := $(VILLAGE)/plan.o $(VILLAGE)/visit.o $(VILLAGE)/buildings.o $(ROAD_COMMON)

.PHONY: village village-build village-check village-clean
village: village-build
	$(VILLAGE)/village $(VILLAGE_FLAGS)

village-build: $(VILLAGE)/village

$(VILLAGE)/village: $(VILLAGE_COMMON) $(VILLAGE)/main.o $(LAB)/terminal.o
	$(CXX) $(LDFLAGS) $^ -o $@

$(VILLAGE)/%.o: village/%.cpp
	mkdir -p $(VILLAGE)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -MMD -MP -c $< -o $@

-include $(VILLAGE)/*.d

village-clean:
	$(RM) $(VILLAGE)/*.o $(VILLAGE)/*.d $(VILLAGE)/village $(VILLAGE)/check

village-check: village-build $(VILLAGE)/check
	$(VILLAGE)/check
	python3 -B lab/test_terminal.py $(VILLAGE)/village --village

$(VILLAGE)/check: $(VILLAGE_COMMON) $(VILLAGE)/check.o
	$(CXX) $(LDFLAGS) $^ -o $@

SHEET := ../build/view/v0f
SHEET_COMMON := $(SHEET)/companion.o $(SHEET)/character.o $(VILLAGE_COMMON)

.PHONY: sheet sheet-build sheet-check sheet-clean
sheet: sheet-build
	$(SHEET)/sheet $(SHEET_FLAGS)

sheet-build: $(SHEET)/sheet

$(SHEET)/sheet: $(SHEET_COMMON) $(SHEET)/main.o $(LAB)/terminal.o
	$(CXX) $(LDFLAGS) $^ -o $@

$(SHEET)/%.o: sheet/%.cpp
	mkdir -p $(SHEET)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -MMD -MP -c $< -o $@

-include $(SHEET)/*.d

sheet-clean:
	$(RM) $(SHEET)/*.o $(SHEET)/*.d $(SHEET)/sheet $(SHEET)/check

sheet-check: sheet-build $(SHEET)/check
	$(SHEET)/check
	python3 -B lab/test_terminal.py $(SHEET)/sheet --sheet

$(SHEET)/check: $(SHEET_COMMON) $(SHEET)/check.o
	$(CXX) $(LDFLAGS) $^ -o $@
