# Fps arena: credits and how to build it

The fps template's game (two teams, rounds, a bot, the host judging every shot) in a back lot of
scanned props, brick walls and asphalt under an open sky: the template played in a yard that looks
like a real place.

Every asset is CC0 (no attribution required):

- from [Poly Haven](https://polyhaven.com):
  - sky: `qwantani_late_afternoon_puresky` (HDRI, 2k)
  - props: `covered_car`, `concrete_road_barrier`, `concrete_road_barrier_02`, `Barrel_01`,
    `barrel_03`, `metal_trash_can`, `utility_box_01`, `old_tyre`, `plastic_crate_03`,
    `cardboard_box_01`, `street_lamp_01`, `rollershutter_door`, `exterior_aircon_unit`,
    `fire_hydrant`, `water_manhole_cover`, `barrel_stove`, `rusted_wheel_rim_01`, `utility_box_02`,
    `propane_tank`, `portable_generator`, `security_light`, `rollershutter_window_02`, `hand_truck`
  - textures: `asphalt_02`, `red_brick_03`, `concrete_wall_008`
- from [MakeHuman](https://static.makehumancommunity.org)'s CC0 asset packs: the soldiers' bodies,
  skins (`middleage_caucasian_male`, `middleage_african_male`), hair (`short02`), eyebrows,
  eyelashes and eyes (system assets), wool sweater (`toigo_fisherman_sweater`, dyed
  each team's color), cargo pants (`cortu_cargo_pants`), M1 helmet (`mrgreaterthan_m1_helmet`),
  boots (`toigo_ankle_boots_male`) and gloves (`toigo_gloves_short`). They are put together and
  rigged by [MPFB](https://extensions.blender.org/add-ons/mpfb/), MakeHuman's Blender add-on (GPL,
  run only while building; what it makes is CC0)
- made by the build: the grime and rain streaks on the walls, the puddles, the power lines and
  the skin's pores (noise drawn into pictures, wires hung as cables hang)
- from [OpenGameArt](https://opengameart.org): the rifle (`AKM` by LonesomeDucky) and its shot (cut
  from `Gunshots` by kurt)
- from [Kenney](https://kenney.nl): the soldiers' clips (Animated Characters Protagonists, carried
  over to the MakeHuman body, the arms reaching for the rifle) and the other sounds (Sci-fi Sounds,
  Impact Sounds)

Nothing but this file is committed: the scene, the soldiers, the sky, and the template's settings,
scripts, texts and tests are written by the build:

```bash
tools/assets/fetch_fps.sh
python3 -I tools/assets/fetch_arena.py
tools/blender/run.sh build_arena.py games/arena
build/src/redgem games/arena --play
```
