# Fps arena: credits and how to build it

The fps template's game (two teams, rounds, a bot, the host judging every shot) in a back lot of
scanned props, brick walls and asphalt under an open sky: the template played in a yard that looks
like a real place.

Every asset is CC0 (no attribution required):

- from [Poly Haven](https://polyhaven.com):
  - sky: `kloofendal_48d_partly_cloudy_puresky` (HDRI, 2k)
  - props: `covered_car`, `concrete_road_barrier`, `concrete_road_barrier_02`, `Barrel_01`,
    `barrel_03`, `metal_trash_can`, `utility_box_01`, `old_tyre`, `plastic_crate_03`,
    `cardboard_box_01`, `street_lamp_01`, `rollershutter_door`, `exterior_aircon_unit`
  - textures: `asphalt_02`, `red_brick_03`, `concrete_wall_008`
- from [Kenney](https://kenney.nl): the soldiers (Animated Characters Protagonists, their clothes
  dyed each team's color), the blasters (Blaster Kit) and the sounds (Sci-fi Sounds, Impact Sounds)

Nothing but this file is committed: the scene, the soldiers, the sky, and the template's settings,
scripts, texts and tests are written by the build:

```bash
tools/assets/fetch_fps.sh
python3 -I tools/assets/fetch_arena.py
tools/blender/run.sh build_arena.py games/arena
build/src/redgem games/arena --play
```
