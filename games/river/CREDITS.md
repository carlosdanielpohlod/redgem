# River showcase: credits and how to build it

A forested valley with a river, a cascade and a waterfall, made to show `River` and `Waterfall`.

Every asset is CC0 from [Poly Haven](https://polyhaven.com) (no attribution required):

- sky: `forest_slope` (HDRI, 1k)
- models: `fir_sapling`, `fern_02`, `boulder_01`, `namaqualand_boulder_02`, `dead_tree_trunk`,
  `rock_face_01`, `rock_moss_set_01`, `grass_medium_02`, `shrub_02`
- ground textures: `forest_ground_04`, `forest_leaves_04`, `cliff_side`, `river_small_rocks`

The water sounds (`sounds/`) are generated noise (`tools/assets/make_water_sounds.py`).

The export (`scene.glb`), the ground (`terrains/`), its textures and the sky are large and not
committed. Build them with:

```bash
python3 -I tools/assets/fetch_river.py
tools/blender/run.sh build_river.py games/river
build/src/redgem run games/river
```
