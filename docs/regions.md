# Six landscapes from one terrain generator

Each row holds the terrain settings fixed. Each column holds the seed fixed. Follow the waterways down a column to see how much of the same ground ends up submerged. All maps cover 50 × 50 km, with north up and 125 m between samples.

| Seed 7 | Seed 2 | Seed 4 |
| --- | --- | --- |
| ![Treedale, seed 7](regions/profile-0-7.png)<br>**Treedale** · 10% sea | ![Treedale, seed 2](regions/profile-0-2.png)<br>**Treedale** · 9.9% sea | ![Treedale, seed 4](regions/profile-0-4.png)<br>**Treedale** · 9.4% sea |
| ![Inland heights, seed 7](regions/profile-1-7.png)<br>**Inland heights** · 0% sea | ![Inland heights, seed 2](regions/profile-1-2.png)<br>**Inland heights** · 0% sea | ![Inland heights, seed 4](regions/profile-1-4.png)<br>**Inland heights** · 0% sea |
| ![Flooded basin, seed 7](regions/profile-2-7.png)<br>**Flooded basin** · 42.5% sea | ![Flooded basin, seed 2](regions/profile-2-2.png)<br>**Flooded basin** · 44% sea | ![Flooded basin, seed 4](regions/profile-2-4.png)<br>**Flooded basin** · 43.7% sea |
| ![Broad sound, seed 7](regions/profile-3-7.png)<br>**Broad sound** · 59.9% sea | ![Broad sound, seed 2](regions/profile-3-2.png)<br>**Broad sound** · 57.6% sea | ![Broad sound, seed 4](regions/profile-3-4.png)<br>**Broad sound** · 57.2% sea |
| ![Forest lakes, seed 7](regions/profile-4-7.png)<br>**Forest lakes** · 0% sea | ![Forest lakes, seed 2](regions/profile-4-2.png)<br>**Forest lakes** · 0% sea | ![Forest lakes, seed 4](regions/profile-4-4.png)<br>**Forest lakes** · 0% sea |
| ![Southern channel, seed 7](regions/profile-5-7.png)<br>**Southern channel** · 20.3% sea | ![Southern channel, seed 2](regions/profile-5-2.png)<br>**Southern channel** · 15.9% sea | ![Southern channel, seed 4](regions/profile-5-4.png)<br>**Southern channel** · 22.5% sea |

## What changes

The [regional generator](../landscape/region.c) varies the inlet, elevation and forest cover. Its underlying geography still favors high ground in the northwest and a central basin. Submerged terrain connected to the eastern edge counts as sea. Inland lakes appear in lighter blue. A map can have plenty of water and zero sea.

Treedale uses [the original settings](../landscape/treedale.json). The other five profiles explore the limits of the same code. Moving the inlet tip beyond the 50 km map pushes the cut offshore. These are terrain studies. Settlement suitability remains untested for the five alternatives.

| Profile | Inlet tip (km) | Half-width (km) | Axis (km) | Peak parameter (m) | Basin parameter (m) | West woods | North woods |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| Treedale | 34 | 10 | 26 | 620 | 19 | 0.5 | 0.24 |
| Inland heights | 90 | 12 | 24 | 1800 | 165 | 0.05 | 0.1 |
| Flooded basin | 43 | 6 | 37 | 420 | -22 | 0.35 | 0.05 |
| Broad sound | 10 | 17 | 16 | 780 | 35 | -0.25 | -0.34 |
| Forest lakes | 70 | 15 | 23 | 170 | 6 | 0.85 | -0.65 |
| Southern channel | 4 | 4 | 39 | 180 | 42 | -0.65 | 0.55 |

## Try a profile

Run `make region` from the repository root to generate the default atlas. Open `landscape/region.html` locally to compare relief, water, canopy and meadow potential.

To try Southern Channel without editing the default settings, run this after the build. It prints statistics for the same surface shown in the first column.

```sh
PYTHONPATH=landscape python3 - <<'PY'
import region
profile = dict(zip(region.KEYS, [4, 4, 39, 180, 42, -0.65, 0.55]))
print(region.evaluate(region.generate("build/region", 7, profile)))
PY
```

[Back to DICE](../README.md)
