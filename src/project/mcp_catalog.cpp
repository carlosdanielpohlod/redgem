#include "project/mcp_tools.hpp"

#include <algorithm>
#include <array>
#include <stdexcept>

#include "project/mcp_environment_tool.hpp"
#include "project/mcp_material_tool.hpp"
#include "project/mcp_import_settings_tool.hpp"
#include "project/mcp_project_tools.hpp"
#include "project/mcp_terrain_tool.hpp"
#include "project/prefab_edits.hpp"
#include "project/ruby_eval.hpp"

namespace redgem::tools::mcp {
namespace {
// A small fixed vocabulary; schemas are also validated before the native command is called.
constexpr const char* kSchemas = R"JSON([
{"name":"scene_list","description":"List scene objects, one line each: #id name, then only what differs from defaults (pos, rot in degrees, scale, scripts, props). limit defaults to 50 (0 = all); depth 0 = top level only. Replies stop at 8 KiB (about 100 lines): for a bigger scene list a level with depth, then scene_get. Pass #ids back unchanged.","inputSchema":{"type":"object","additionalProperties":false,"properties":{"scene":{"type":"string","maxLength":256},"limit":{"type":"integer","minimum":0,"maximum":200},"depth":{"type":"integer","minimum":0,"maximum":64}}}},
{"name":"scene_get","description":"Read one object in full by #id, unique name or hierarchy path (Level/Wall).","inputSchema":{"type":"object","additionalProperties":false,"required":["object"],"properties":{"object":{"type":"string","minLength":1,"maxLength":256},"scene":{"type":"string","maxLength":256}}}},
{"name":"scene_edit","description":"Change the scene's objects; each call is one undo step in a live editor (unsaved until editor save) and is saved at once on files. action: set (assignments on object, or on each of objects), add (a new object named object: empty, a kind, or a copy of from; under parent), duplicate (copies of object or objects, with children, assignments set on each copy), group (a new empty named object, the objects moved under it, keeping where they are), remove (object or objects with their children; confirm=true). object_assignments [{object, assignments}] gives set and duplicate words of their own per object, after assignments (for duplicate an entry names the object copied and its words land on the copy, so a row of copies takes its places in one call); its objects need not repeat in objects. assignments are key=value: position=1,2,3 rotation=0,90,0 (degrees) scale=2 or 1,2,1, name=Gate, parent=Level (parent= for the top), script+=Coin script-=Coin, prop.speed=2.5 (prop.speed= removes it); the properties the engine reads are checked (docs: mcp.md, Property words). Components are properties too: prop.visible=false hides, prop.tag=coin, prop.prefab=true makes a template, prop.body=static|dynamic|kinematic|character|vehicle, prop.collider=box|sphere|capsule|mesh, prop.trigger=true, prop.mass=2, prop.layer=enemy, prop.cast_shadow=true. Lights: light=sun|point|spot, light_color=#rrggbb or r,g,b, light_intensity (W, sun W/m2), light_range (m, 0 = default), spot_cone=15,30 (inner,outer degrees). Cameras: camera_fov (degrees), camera_near, camera_far (0 = none).","inputSchema":{"type":"object","additionalProperties":false,"required":["action"],"properties":{"action":{"type":"string","enum":["set","add","duplicate","group","remove"]},"object":{"type":"string","minLength":1,"maxLength":256},"objects":{"type":"array","maxItems":64,"items":{"type":"string","minLength":1,"maxLength":256}},"scene":{"type":"string","maxLength":256},"assignments":{"type":"array","maxItems":64,"items":{"type":"string","maxLength":4096}},"object_assignments":{"type":"array","minItems":1,"maxItems":64,"items":{"type":"object","additionalProperties":false,"required":["object","assignments"],"properties":{"object":{"type":"string","minLength":1,"maxLength":256},"assignments":{"type":"array","minItems":1,"maxItems":64,"items":{"type":"string","maxLength":4096}}}}},"kind":{"type":"string","enum":["empty","cube","sphere","plane","cylinder","capsule","sun","point_light","spot_light","camera","terrain","environment"]},"from":{"type":"string","maxLength":256},"parent":{"type":"string","maxLength":256},"confirm":{"type":"boolean"}}}},
{"name":"scene_prefab","description":"A prefab placement's overrides (docs: prefabs.md#overrides), on object (the placement). action overrides lists what it overrides, a line per field (\"lid position=0,1,0\"; \".\" is the placement itself). override sets fields of one inherited part (its path, as lid or load/wheel; the placement's own fields are set with scene_edit set) with assignments: the keys of scene_edit set but name and parent (position=, rotation=, scale=, prop.key=value, script+=, light_*=, camera_*=), prop.key= drops a property the file gives, removed=true leaves the part out (revert brings it back); a field set back to the file's value is no longer overridden. revert drops one field of a part (part \".\" with a field: the placement's own, as props.tag), every override of a part, or (no part) all of them; added children stay. apply (confirm=true) writes the overrides and added children into the prefab file, which every placement of it then has. unpack (confirm=true) replaces the placement with plain objects from its file, its overrides applied. In a live editor each change is one undo step, unsaved until editor save; on files it is saved at once.","inputSchema":{"type":"object","additionalProperties":false,"required":["action","object"],"properties":{"action":{"type":"string","enum":["overrides","override","revert","apply","unpack"]},"object":{"type":"string","minLength":1,"maxLength":256},"part":{"type":"string","minLength":1,"maxLength":256},"field":{"type":"string","minLength":1,"maxLength":256},"assignments":{"type":"array","maxItems":64,"items":{"type":"string","maxLength":4096}},"confirm":{"type":"boolean"},"scene":{"type":"string","maxLength":256}}}},
{"name":"scene_diff","description":"Compare the scene with an earlier version, by persistent #id: added, removed and changed fields. Give one of against (an earlier .glb inside the game) or revision (a Git revision such as HEAD, HEAD~1, main or a commit hash: the scene as that commit saved it). A scene kept in Git LFS fails saying so: a revision holds its pointer file, not the scene.","inputSchema":{"type":"object","additionalProperties":false,"properties":{"against":{"type":"string","minLength":1,"maxLength":256},"revision":{"type":"string","minLength":1,"maxLength":256},"scene":{"type":"string","maxLength":256},"limit":{"type":"integer","minimum":1,"maximum":200}}}},
{"name":"asset_search","description":"Find the game's assets by words in their name or folder, in the class and module names a script defines or aliases, or in the names inside a model (its meshes, materials, nodes, animations, images, skins, cameras and punctual lights), one line each: kind and path inside the game, best match first. kind is the folder: model (models/), texture (images/), sound (sounds/), script (scripts/), prefab (prefabs/); tags are the subfolders (models/enemies/orc.glb is tagged enemies). No query lists everything. limit defaults to 20 (0 = all).","inputSchema":{"type":"object","additionalProperties":false,"properties":{"query":{"type":"string","maxLength":256},"kind":{"type":"string","enum":["model","texture","sound","script","prefab"]},"tag":{"type":"string","minLength":1,"maxLength":256},"limit":{"type":"integer","minimum":0,"maximum":200}}}},
{"name":"template_search","description":"Find the templates new games start from (redgem new <game> --template <name>) by words in their name or description, one line each, best match first. No query lists them all.","inputSchema":{"type":"object","additionalProperties":false,"properties":{"query":{"type":"string","maxLength":256},"limit":{"type":"integer","minimum":0,"maximum":200}}}},
{"name":"game_run","description":"Play the saved game headlessly (a fixed step a frame: 1/60 s, or 1/tick_hz of game.json, seed 0, at most 600 frames) and report each script error once with file:line. assert, until and print are Ruby expressions evaluated in the game after each frame, e.g. print=\"Scene.find('Player').transform.position\"; they can use anything scripts can (Scene, Physics, Input) and can change the run. input names a JSON file in the game: a list of events, each {\"frame\": N (0-based)} with any of keys [\"w\"], mouse {x, y, normalized, buttons [\"left\"], click [\"right\"], wheel}, pads [{pad, buttons [\"a\"], axes {\"left_x\": -1, \"right_trigger\": 1}}], touch {x, y} (a finger held), tap {x, y}, or touches [{id, x, y, tap}] (every finger at once: the first is the pointer, and together they work the on-screen controls standing in for the first gamepad); x and y are screen pixels, or 0..1 with normalized true. An event replaces everything held until the next event (a gamepad, once listed, stays plugged in); click, tap and wheel last one frame, and the frame after a click or tap must have no event, and a click or tap cannot press a button the event before still holds. Mouse, touch, tap and touches share one pointer: one per event. profile=true times the frames (the game's own work, with no window: scripts, physics, the scene) and samples the scripts, then lists the mean and largest time of each phase and the 10 script methods most often running their own code.","inputSchema":{"type":"object","additionalProperties":false,"properties":{"profile":{"type":"boolean"},"scene":{"type":"string","maxLength":256},"frames":{"type":"integer","minimum":1,"maximum":600},"seed":{"type":"integer","minimum":0,"maximum":2147483647},"input":{"type":"string","maxLength":256},"assert":{"type":"string","maxLength":4096},"until":{"type":"string","maxLength":4096},"print":{"type":"string","maxLength":4096},"every":{"type":"integer","minimum":1,"maximum":600}}}},
{"name":"game_check","description":"Check scripts, scenes and referenced assets without playing, a problem a line (30 at most). run_tests=true then runs the game's own tests (tests/*_test.rb, as redgem check --run-tests, with no window) once the check found no error, and adds a FAIL line per failing test file with its first error. The tests are stopped after tests_timeout seconds (default 120, at most 600) and the result says so, keeping the results already said, so a test that never ends cannot hold the server.","inputSchema":{"type":"object","additionalProperties":false,"properties":{"run_tests":{"type":"boolean"},"tests_timeout":{"type":"integer","minimum":1,"maximum":600}}}},
{"name":"game_shot","description":"A picture of the saved game at a moment, through its camera: a PNG image, 512x288 unless width says otherwise. camera names the object whose camera shows it; or from and look_at ([x,y,z] meters, both) place a still camera of its own there, looking at that point, to see a level from anywhere. fov (vertical degrees, 5 to 150) is the lens of whichever camera shows it: that still camera, the named camera, or the scene's first; without it the camera keeps its own (the still camera's is 45). For whether things work use game_run; this shows how it looks.","inputSchema":{"type":"object","additionalProperties":false,"properties":{"scene":{"type":"string","maxLength":256},"at":{"type":"number","minimum":0,"maximum":10},"width":{"type":"integer","minimum":128,"maximum":1024},"camera":{"type":"string","maxLength":256},"from":{"type":"array","minItems":3,"maxItems":3,"items":{"type":"number","minimum":-1000000,"maximum":1000000}},"look_at":{"type":"array","minItems":3,"maxItems":3,"items":{"type":"number","minimum":-1000000,"maximum":1000000}},"fov":{"type":"number","minimum":5,"maximum":150}}}},
{"name":"game_query","description":"Ask the playing game: inspect an object's live state (world pos, rot, body, velocity, grounded, props), raycast between two points (from, to), overlap a sphere (at, radius), path: the walkable way from one point to another on its navigation grid (from, to; at most 32 points listed, with its length), navigation: its grid (size, cells, bake time) and settings, animation: the scene's clips and what object plays now (clip, time, graph state), physics: the bodies by type, how many sleep, and the joints. Points are x,y,z. path and navigation bake the grid first when no bake happened yet, as a script's first question does. Connected to an editor, it asks the game the editor is playing (start it with editor action=play); otherwise it plays the saved game for frames (default 60) first.","inputSchema":{"type":"object","additionalProperties":false,"required":["action"],"properties":{"action":{"type":"string","enum":["inspect","raycast","overlap","path","navigation","animation","physics"]},"object":{"type":"string","minLength":1,"maxLength":256},"from":{"type":"string","maxLength":64},"to":{"type":"string","maxLength":64},"at":{"type":"string","maxLength":64},"radius":{"type":"number","minimum":0.01,"maximum":1000},"frames":{"type":"integer","minimum":0,"maximum":600},"scene":{"type":"string","maxLength":256}}}},
{"name":"project","description":"The game beyond its scenes, as files. settings: game.json, or one section of it, and its problems. set_settings: merge changes into game.json (an object merges into its object, null removes a key), e.g. {\"changes\":{\"window\":{\"title\":\"Coast\"},\"input\":{\"actions\":{\"jump\":[\"key:space\",\"pad:a\"]}}}}; the menu section is how the game's menus look: {\"menu\":{\"theme\":{\"colors\":{\"button\":\"#203040\"}}}}. texts: the texts of locales/<language>.json (language default en), keys starting with prefix, limit default 50. set_texts: texts {\"key\":\"text\"} into that language, null removing one. story: list the files of kind (dialogue, quest, item), or read one by name (npcs/baker). set_story: write a whole file of kind and name as content (replacing one needs confirm=true). scenes: the scene names. new_scene: make scenes/<scene>.glb with a ground, a sun and a camera. new_game: make a game in a new folder path next to this one, from template (default empty; see template_search). Every write is checked as game_check checks the game (an item only through the quests that name it): refused, the file kept, when it brings a new error; new warnings are told.","inputSchema":{"type":"object","additionalProperties":false,"required":["action"],"properties":{"action":{"type":"string","enum":["settings","set_settings","texts","set_texts","story","set_story","scenes","new_scene","new_game"]},"section":{"type":"string","minLength":1,"maxLength":64},"changes":{"type":"object"},"language":{"type":"string","minLength":2,"maxLength":16},"prefix":{"type":"string","maxLength":256},"limit":{"type":"integer","minimum":1,"maximum":200},"texts":{"type":"object"},"kind":{"type":"string","enum":["dialogue","quest","item"]},"name":{"type":"string","minLength":1,"maxLength":256},"content":{"type":"object"},"confirm":{"type":"boolean"},"scene":{"type":"string","minLength":1,"maxLength":256},"path":{"type":"string","minLength":1,"maxLength":256},"template":{"type":"string","minLength":1,"maxLength":256}}}},
{"name":"build","description":"Make a standalone game from the saved files (save the editor's edits first), as the editor's Build menu does, on a thread of its own: start returns at once. action start: target linux, windows, android or macos (default: this system; macos only on a Mac), format apk or bundle (android), loose=true keeps the game's files in a folder instead of game.rgpak; it goes next to the game, into <game>-build (or <game>-build-<target>), or the folder named by folder there, replacing only what an earlier build wrote. action status: the build's step and time, or how it ended (the executable, app or APK it made, or why not, with its last log lines); wait waits up to that many seconds for it to end. One build at a time.","inputSchema":{"type":"object","additionalProperties":false,"required":["action"],"properties":{"action":{"type":"string","enum":["start","status"]},"target":{"type":"string","enum":["linux","windows","android","macos"]},"format":{"type":"string","enum":["apk","bundle"]},"loose":{"type":"boolean"},"folder":{"type":"string","minLength":1,"maxLength":256},"wait":{"type":"integer","minimum":0,"maximum":25}}}},
{"name":"terrain","description":"A terrain's ground layers (sand, grass, rock...: up to 8 materials blended by weights) and the rules that paint them, as files. An object uses the layers of terrains/<name>.json when it has prop.terrain_layers=<name> (scene_edit set). action layers: the game's layers files; with name, that file; with object, the file the object names. set_layers writes content as terrains/<name>.json, refused when the game could not read it; replacing a file needs confirm=true. A file is {\"splat_size\": 1024, \"layers\": [{\"name\": \"sand\", \"albedo\": \"textures/sand/Color.jpg\", \"normal\": \"...\", \"roughness\": \"...\", \"height\": \"...\", \"tiling\": 4, \"tint\": \"#ffffff\", \"sharpness\": 0.5, \"variation\": 0.2, \"stochastic\": true, \"triplanar\": false}], \"rules\": [{\"layer\": \"sand\"}, {\"layer\": \"grass\", \"height\": {\"min\": 2, \"soft\": 1.5}}, {\"layer\": \"rock\", \"slope\": {\"min\": 35, \"soft\": 10}}, {\"layer\": \"dirt\", \"noise\": {\"min\": 0.6, \"soft\": 0.1}, \"noise_size\": 12, \"seed\": 3, \"strength\": 0.8}]}: the first layer covers what no weight says, the rules run in order, heights in meters of the mesh, slopes in degrees. paint paints the object's layers by those rules on its saved mesh and writes the weights beside the file (terrains/<name>.splat0.png). brush paints one layer into the object's saved weights as the editor's layer brush does: layer (its name), center [x, z] in the scene in meters, radius in meters (default 6), strength 0 to 1 (default 1: the middle goes all the way to the layer), falloff 0 to 1 (default 0.5: the share of the radius at the rim over which it fades); it writes the weights beside the file and says how many texels changed. Brushing keeps the weights paint made; painting by the rules again replaces brushed weights.","inputSchema":{"type":"object","additionalProperties":false,"required":["action"],"properties":{"action":{"type":"string","enum":["layers","set_layers","paint","brush"]},"name":{"type":"string","minLength":1,"maxLength":64},"object":{"type":"string","minLength":1,"maxLength":256},"scene":{"type":"string","maxLength":256},"content":{"type":"object"},"confirm":{"type":"boolean"},"layer":{"type":"string","minLength":1,"maxLength":64},"center":{"type":"array","minItems":2,"maxItems":2,"items":{"type":"number"}},"radius":{"type":"number","minimum":0,"maximum":1000},"strength":{"type":"number","minimum":0,"maximum":1},"falloff":{"type":"number","minimum":0,"maximum":1}}}},
{"name":"import_settings","description":"How the engine takes in one asset (docs: import-settings.md): a model (.glb, .gltf: scale, up_axis, colliders, materials, lod_levels, lod_ratio, lod_screen_size, lod_fade), a texture (color_space, normal_map, max_size, mipmaps) or a sound (stream, loop, volume, mono_3d). asset is its path inside the game, as models/oak.glb. action settings: its fields, values and choices (the defaults when it has no sidecar). set: fields {\"scale\": 0.01, \"up_axis\": \"z\"} written into its sidecar (<asset>.import.json), all of them or none; null puts a field back to its default. Textures and sounds take them when next loaded; a model when next imported. apply (a model of models/, editor only): imports it again wherever the editor's open scene holds it, each object keeping its name, place, properties and scripts, each one undo step, unsaved until editor save.","inputSchema":{"type":"object","additionalProperties":false,"required":["action","asset"],"properties":{"action":{"type":"string","enum":["settings","set","apply"]},"asset":{"type":"string","minLength":1,"maxLength":256},"fields":{"type":"object"}}}},
{"name":"environment","description":"The scene's look beyond its objects (docs: levels.md): sky, fog, ambient light, shadows, exposure and effects, the settings of its environment object. action settings: every setting with its value, (set) by the scene or its (default), and what it does; then the scene's lights. set: settings {\"fog_density\": 0.02, \"fog_height\": 4, \"fog_color\": \"#c8d0d8\"}, each checked first (kind and range, and a sky_image must name a picture in the game's images/ folder, with or without its extension: .hdr, .png, .jpg, .jpeg, .webp or .ktx2; \"\" or null for none), then all set as one undo step (null gives one back to its default); a scene with no environment object gets one holding only these. Low fog: fog_density (per meter at fog_height), fog_height (meters), fog_falloff (thins per meter up), fog_sun_scatter, haze, fog_start and fog_ramp (meters from the eye clear of fog, haze and atmosphere, and over which they ease in). In a live editor set is unsaved until editor save; on files it is saved at once. Lights are objects: change them with scene_edit; see the result with game_shot.","inputSchema":{"type":"object","additionalProperties":false,"required":["action"],"properties":{"action":{"type":"string","enum":["settings","set"]},"scene":{"type":"string","maxLength":256},"settings":{"type":"object"}}}},
{"name":"material","description":"The materials the scene's objects are drawn with (docs: mcp.md, Materials), as the Inspector's mesh card shows them. action list: the scene's materials, or those of object, at most limit (default 32): number, name, how many objects show it, its fields and its pictures. set: fields and textures on one material, named by material (its name or #number) or as the only one object is drawn with; a material is shared, so every object showing it changes. fields: name, base_color (\"#rrggbb\" or [r,g,b] or [r,g,b,a] linear 0..1), opacity, metallic, roughness, emission (\"#rrggbb\"), emission_strength (0..1000), alpha_mode (opaque|mask|blend), alpha_cutoff, dithered (true: a blended material's texels left out by a fine pattern of their alpha, for hair cards; alpha_mode blend only), double_sided, clearcoat, clearcoat_roughness, normal_scale (0..100, the normal picture's strength), occlusion_strength (0..1; each kept only with a picture in its slot), water (true: drawn as a water surface), wave_height (0..10), wavelength (0.05..1000), wave_speed (0..10), absorption_red, absorption_green, absorption_blue (0..10), foam_width (0..10), refraction (0..0.1), whitecaps (0..1, how much of an open sea's crests break white; water's tuning, for water only). textures: a slot (base_color, metallic_roughness, normal, occlusion, emission) and a picture in the game's images/ folder, as \"images/bark.png\", or null to take it off. Each is checked first, then all are set as one undo step: unsaved until editor save in a live editor, saved at once on files. See the result with game_shot.","inputSchema":{"type":"object","additionalProperties":false,"required":["action"],"properties":{"action":{"type":"string","enum":["list","set"]},"scene":{"type":"string","maxLength":256},"material":{"type":"string","minLength":1,"maxLength":256},"object":{"type":"string","minLength":1,"maxLength":256},"limit":{"type":"integer","minimum":1,"maximum":256},"fields":{"type":"object","maxProperties":25},"textures":{"type":"object","maxProperties":5}}}},
{"name":"vcs_status","description":"The game's version control (Git), as the editor's Changes panel shows it: the branch, how many versions are not pushed or pulled yet, and each changed file (changed, added, deleted, renamed, new, conflict). Reads only. A game without version control is set up in the editor (Changes panel).","inputSchema":{"type":"object","additionalProperties":false,"properties":{}}},
{"name":"vcs_history","description":"The game's last saved versions, newest first: short id, author and message, one line each; with file (a path inside the game, as scenes/scene.glb) only the versions that changed it. limit defaults to 20. Reads only.","inputSchema":{"type":"object","additionalProperties":false,"properties":{"limit":{"type":"integer","minimum":1,"maximum":100},"file":{"type":"string","minLength":1,"maxLength":256}}}},
{"name":"vcs_commit","description":"Save every change on disk as a new version with message (save the editor's edits first), then push it to GitHub when the game is published, as the Changes panel's Save version does. Refused with nothing saved when nothing changed, a conflict is open, or a file over 100 MB does not go through Git LFS.","inputSchema":{"type":"object","additionalProperties":false,"required":["message"],"properties":{"message":{"type":"string","minLength":1,"maxLength":4096}}}},
{"name":"game_net","description":"Play the saved game as several machines at once, in this process over this computer's own network, to see multiplayer work (docs: scripting/multiplayer.md). host player (default): one machine hosts and plays; host server: a dedicated server hosts, as redgem-server does, and players join its rooms (game.json's network.max_players a room). players guests join (default 1, at most 7); each guest's link holds what it carries latency_ms each way (default 0, at most 500), as a far network would, varying by up to jitter_ms either way (default 0, at most 500) from chunk to chunk and guest to guest, the datagrams on it (poses and input commands, each way) held the same way from datagram to datagram; drop_percent (default 0, at most 100) of the datagrams on each guest's link, each way, are dropped on the way, while what goes over TCP still gets through. guest_links gives guests settings of their own: a list in guest order, an entry a guest at most, each entry any of latency_ms, jitter_ms and drop_percent, a field left out (and a guest past the list) keeping the run's settings above; a guest's settings are its link's, each way: its latency_ms, jitter_ms and drop_percent hold and drop the datagrams that guest sends and the ones the host or the server sends that guest alike, and the answer then says what each guest's link did, a guest at a time. It plays frames (default 180, at most 600) in real time. Then, a line each: whether each machine is in the game (its id, its peers, its room) or why not, the bytes its link carried, the server's rooms, players and frame times; the input commands the host (each room of a server) dropped (Network.input_stats); print (Ruby) read on every machine, the server's game included; assert must be true on every machine or the call fails. Physics.rewind (lag compensation) goes back network.max_rewind_ms at most: the answer says when latency_ms (at its worst, with jitter_ms) takes a guest past it. Scripts' errors follow.","inputSchema":{"type":"object","additionalProperties":false,"properties":{"host":{"type":"string","enum":["player","server"]},"players":{"type":"integer","minimum":1,"maximum":7},"frames":{"type":"integer","minimum":1,"maximum":600},"latency_ms":{"type":"integer","minimum":0,"maximum":500},"jitter_ms":{"type":"integer","minimum":0,"maximum":500},"drop_percent":{"type":"integer","minimum":0,"maximum":100},"guest_links":{"type":"array","maxItems":7,"items":{"type":"object","additionalProperties":false,"properties":{"latency_ms":{"type":"integer","minimum":0,"maximum":500},"jitter_ms":{"type":"integer","minimum":0,"maximum":500},"drop_percent":{"type":"integer","minimum":0,"maximum":100}}}},"scene":{"type":"string","maxLength":256},"print":{"type":"string","maxLength":4096},"assert":{"type":"string","maxLength":4096}}}},
{"name":"crash_reports","description":"The reports a built game wrote when it crashed, in the crashes folder of its players' folder (beside its save). action list: the reports, newest first, a line each with name and size (limit default 10). read: one report by name (at most 64 KiB): the game, the engine version, the system, the build id, the cause and the backtrace. symbolize: that report with the function and file:line of each frame of the game's program, as redgem symbolize does, from the symbols in symbols, a folder next to the game (default: its build folder, <game>-build, which keeps the program a build made before it was stripped; for a release, unzip its redgem-symbols-<system>.zip there). It needs llvm-addr2line or addr2line on the PATH.","inputSchema":{"type":"object","additionalProperties":false,"required":["action"],"properties":{"action":{"type":"string","enum":["list","read","symbolize"]},"name":{"type":"string","minLength":1,"maxLength":256},"limit":{"type":"integer","minimum":1,"maximum":50},"symbols":{"type":"string","minLength":1,"maxLength":256}}}},
{"name":"game_record","description":"Play the saved game into a video, as redgem <game> --record does: in a window of its own (it needs a display, and ffmpeg on the PATH), each frame a fixed step of 1/fps s, starting on scene when given (the scene the game starts on unless given), for seconds (default 5, at most 30), drawn at size (default 1280x720, at most 3840x2160), fps default 30, with the game's sound when audio=true. The video goes next to the game, into <game>-recordings/<name>.mp4 (name default recording); one already there is replaced only with confirm=true. It waits for the video to be made, and says its path and size.","inputSchema":{"type":"object","additionalProperties":false,"properties":{"scene":{"type":"string","maxLength":256},"seconds":{"type":"number","minimum":0.5,"maximum":30},"fps":{"type":"integer","minimum":1,"maximum":60},"size":{"type":"string","minLength":3,"maxLength":16},"audio":{"type":"boolean"},"name":{"type":"string","minLength":1,"maxLength":64},"confirm":{"type":"boolean"}}}},
{"name":"api","description":"Read the scripting API: the class index, one class, or a search. Example: {\"class\":\"Transform\"}.","inputSchema":{"type":"object","additionalProperties":false,"properties":{"class":{"type":"string","maxLength":256},"search":{"type":"string","maxLength":256}}}},
{"name":"events","description":"Read log messages (script errors, Debug.log) since a cursor, one line each. Pass the returned cursor as since next time to get only new ones.","inputSchema":{"type":"object","additionalProperties":false,"properties":{"since":{"type":"integer","minimum":0},"limit":{"type":"integer","minimum":1,"maximum":32},"level":{"type":"string","enum":["debug","info","warning","error"]}}}}
])JSON";
// What scene_edit's assignments take, told to the agent: without it, an agent guesses words (color=)
// that only become custom properties nothing reads.
// What scene_edit's list of words leaves out and agents guess wrong (color=), which only makes a custom
// property nothing reads.
constexpr const char* kColorWords =
    "tint=#rrggbb multiplies the colors of this object's mesh: the way to color one object. Other bare keys "
    "become custom properties.";

constexpr const char* kEditorSchema =
    R"JSON({"name":"editor","description":"The open editor: status, select an object or several (objects), frame an object, capture the viewport (PNG, max_size default 512), play/pause/resume/stop/step its game, undo, redo or save, open_scene (another scene by name; one with unsaved edits needs save first, or discard=true) or save_as (the open scene as scenes/<scene>.glb, then the one edited). Document changes need edit mode and stay unsaved until save.","inputSchema":{"type":"object","additionalProperties":false,"required":["action"],"properties":{"action":{"type":"string","enum":["status","select","frame","undo","redo","save","play","pause","resume","stop","step","capture","open_scene","save_as"]},"scene":{"type":"string","minLength":1,"maxLength":256},"discard":{"type":"boolean"},"object":{"type":"string","minLength":1,"maxLength":256},"objects":{"type":"array","maxItems":64,"items":{"type":"string","minLength":1,"maxLength":256}},"max_size":{"type":"integer","minimum":128,"maximum":1024}}}})JSON";

bool read_only_tool(const std::string& name) {
  return name == "scene_list" || name == "scene_get" || name == "scene_diff" || name == "api" || name == "events" ||
         name == "editor" || name == "asset_search" || name == "template_search" || name == "crash_reports" ||
         name == "vcs_status" || name == "vcs_history";
}

// The tools --read-only keeps with fewer actions: they only read then.
bool narrowed_when_read_only(const std::string& name) {
  return name == "editor" || name == "project" || name == "scene_prefab" || name == "terrain" ||
         name == "import_settings" || name == "environment" || name == "material";
}

bool kept_read_only(const std::string& name) { return read_only_tool(name) || narrowed_when_read_only(name); }

bool enabled(const Options& options, const std::string& name) {
  if (options.read_only && !kept_read_only(name)) return false;
  return options.allow.empty() || options.allow.count(name) != 0;
}

const char* type_name(const Json& schema) {
  const std::string type = schema.at("type");
  if (type == "object") return "an object";
  if (type == "array") return "a list";
  if (type == "string") return "a string";
  if (type == "integer") return "a whole number";
  if (type == "number") return "a number";
  return "true or false";
}

bool correct_type(const Json& schema, const Json& value) {
  const std::string type = schema.at("type");
  if (type == "object") return value.is_object();
  if (type == "array") return value.is_array();
  if (type == "string") return value.is_string();
  if (type == "integer") return value.is_number_integer();
  if (type == "number") return value.is_number();
  return type == "boolean" && value.is_boolean();
}

std::string choices(const Json& schema) {
  std::string text;
  for (const auto& choice : schema["enum"]) text += (text.empty() ? "" : ", ") + choice.get<std::string>();
  return text;
}

bool outside_choices(const Json& schema, const Json& value) {
  return schema.contains("enum") &&
         std::find(schema["enum"].begin(), schema["enum"].end(), value) == schema["enum"].end();
}

void check_scalar(const Json& schema, const Json& value) {
  if (outside_choices(schema, value)) throw std::invalid_argument("must be one of: " + choices(schema));
  if (schema.contains("minimum") && value < schema["minimum"])
    throw std::invalid_argument("must be at least " + schema["minimum"].dump() + ", not " + value.dump());
  if (schema.contains("maximum") && value > schema["maximum"])
    throw std::invalid_argument("must be at most " + schema["maximum"].dump() + ", not " + value.dump());
}

void check_string(const Json& schema, const std::string& value) {
  if (value.find('\0') != std::string::npos) throw std::invalid_argument("text cannot contain NUL");
  if (value.size() < schema.value("minLength", std::size_t(0))) throw std::invalid_argument("cannot be empty");
  const auto longest = schema.value("maxLength", kMaxRequestBytes);
  if (value.size() > longest)
    throw std::invalid_argument("is " + std::to_string(value.size()) + " bytes; the limit is " +
                                std::to_string(longest));
}

// "limit: must be at least 1, not 0": every problem names the argument it is about.
void check_named(const std::string& key, const Json& schema, const Json& value) {
  try {
    validate_arguments(schema, value);
  } catch (const std::invalid_argument& problem) {
    throw std::invalid_argument(key + ": " + problem.what());
  }
}

std::string names(const Json& properties) {
  std::string text;
  for (const auto& [key, ignored] : properties.items()) text += (text.empty() ? "" : ", ") + key;
  return text;
}

void check_object(const Json& schema, const Json& args) {
  for (const auto& field : schema.value("required", Json::array())) {
    const auto& key = field.get_ref<const std::string&>();
    if (!args.contains(key)) throw std::invalid_argument("missing argument: " + key);
  }
  if (!schema.contains("properties")) return;  // a free-form object, such as project's changes
  const Json& properties = schema.at("properties");
  for (const auto& [key, value] : args.items()) {
    if (!properties.contains(key))
      throw std::invalid_argument("unknown argument: " + key + " (accepted: " + names(properties) + ")");
    check_named(key, properties[key], value);
  }
}

void check_array(const Json& schema, const Json& args) {
  if (args.size() < schema.value("minItems", std::size_t(0))) throw std::invalid_argument("too few array items");
  const auto most = schema.at("maxItems").get<std::size_t>();
  if (args.size() > most) throw std::invalid_argument("has more than " + std::to_string(most) + " items");
  for (std::size_t i = 0; i < args.size(); ++i)
    check_named("item " + std::to_string(i + 1), schema.at("items"), args[i]);
}
}  // namespace

namespace {
// The tools only a running editor answers.
void add_editor_tools(Json& tools) {
  tools.push_back(Json::parse(kEditorSchema));
#if defined(REDGEM_RUBY_EVAL)
  tools.push_back(ruby_eval_schema());
#endif
}

Json available_tools(const Options& options) {
  Json tools = Json::parse(kSchemas);
  if (!options.editor_connection.empty()) add_editor_tools(tools);
  return tools;
}

// The actions of a tool of kSchemas that only read, as `reads` says.
Json reading_actions(const std::string& name, bool (*reads)(const std::string&)) {
  Json actions = Json::array();
  for (const auto& tool : Json::parse(kSchemas)) {
    if (tool["name"] != name) continue;
    for (const auto& word : tool["inputSchema"]["properties"]["action"]["enum"])
      if (reads(word)) actions.push_back(word);
  }
  return actions;
}

// Each tool --read-only narrows, and how it tells its reading actions (project's: reads_project).
struct ReadingTool {
  const char* name;
  bool (*reads)(const std::string&);
};
constexpr std::array<ReadingTool, 5> kReadingTools = {{
    {"scene_prefab", reads_prefab},
    {"terrain", reads_terrain},
    {"import_settings", reads_import_settings},
    {"environment", reads_environment},
    {"material", reads_materials},
}};

Json read_only_actions(const std::string& name) {
  if (name == "editor") return {"status", "capture"};
  const auto found = std::find_if(kReadingTools.begin(), kReadingTools.end(),
                                  [&name](const ReadingTool& tool) { return tool.name == name; });
  return reading_actions(name, found != kReadingTools.end() ? found->reads : reads_project);
}

// Whether this run keeps only the tool's reading actions.
bool narrowed(const Options& options, const std::string& name) {
  return options.read_only && narrowed_when_read_only(name);
}

void live_schema(Json& tool, const Options& options) {
  if (!narrowed(options, tool["name"])) return;
  tool["inputSchema"]["properties"]["action"]["enum"] = read_only_actions(tool["name"]);
}

// Whether a call of the tool may change or destroy what the game holds.
bool destructive(const Options& options, const std::string& name) {
  if (narrowed_when_read_only(name)) return !options.read_only;
  return name == "scene_edit" || name == "game_record" || is_ruby_eval_tool(name);
}

// scene_edit says how to color an object, in either mode.
void describe_assignments(Json& tool) {
  if (tool["name"] == "scene_edit") tool["description"] = tool["description"].get<std::string>() + " " + kColorWords;
}
}  // namespace

Json catalog(const Options& options) {
  Json tools = Json::array();
  for (Json tool : available_tools(options)) {
    const std::string name = tool["name"];
    if (!enabled(options, name)) continue;
    live_schema(tool, options);
    describe_assignments(tool);
    tool["annotations"] = {{"readOnlyHint", narrowed_when_read_only(name) ? options.read_only : read_only_tool(name)},
                           {"openWorldHint", !read_only_tool(name)},
                           {"destructiveHint", destructive(options, name)}};
    tools.push_back(std::move(tool));
  }
  return tools;
}

void validate_arguments(const Json& schema, const Json& args) {
  if (!correct_type(schema, args)) throw std::invalid_argument(std::string("must be ") + type_name(schema));
  check_scalar(schema, args);
  if (args.is_string()) return check_string(schema, args.get<std::string>());
  if (args.is_object()) return check_object(schema, args);
  if (args.is_array()) check_array(schema, args);
}
}  // namespace redgem::tools::mcp
