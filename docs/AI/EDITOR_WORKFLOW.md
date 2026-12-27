# Editor workflow

How to make a game in the editor (part 1) and how to change the editor (part 2); open it for panels, commands, shortcuts, saving, undo, play mode and UI tests.

Checked against commit `aea176a` (2026-12-22). Read from the source; most steps were not clicked through for this document; saving during Play and attaching a script were. Source roots: `Lunex-Editor/src` (editor), `Lunex/src` (engine). The editor runs on Windows only.

# Part 1: using the editor

## Read before you work: how to lose data

| Trap | What happens |
|---|---|
| Saving during Play or Simulate | Saves the **edited** scene, not what the game did to its copy (`SceneSession::SaveTo`). To keep a value found while playing, stop and write it again |
| **Unsaved changes** | New Scene, Open Scene, New or Open Project, the graphics API switch, File > Exit and the window's X ask Save / Don't save / Cancel when the scene has unsaved changes (`*` after its name in the menu bar). Benchmark and soak runs are never asked (`UnsavedWork`). Closing the project or the editor asks about the documents of the asset editors too (materials, blueprints, geometry nodes, animation graphs, behavior trees, sound graphs, sequences, data tables): a list with a box for each file, Save writes the marked ones and the rest go back to what is in their file. An asset editor lists its document in `CollectDocuments` (`Lunex-Editor/src/Editor/Scene/OpenDocument.h`); a new one also needs its line in `EditorLayer::ConnectSessions`. New Scene and Open Scene ask about the scene only, the documents stay open; another project closes them |
| **Save All** | `Ctrl+Shift+S`, File > Save All: the scene, every document with changes and the project settings. Save Project has no key now |
| **Save Scene As / Open Scene** | The editor's own dialogs over the project's assets (`SceneDialog`), with the system's behind `Other location...` / `Browse...`; without a project, the system's. Saving a scene that has no file is asynchronous: `SceneSession::Save` / `SaveAs` report through their callback |
| **Creating** | One picker for all (`UI::PickerMenu`, `Lunex-Editor/src/UI/Controls/PickerMenu.h`): "+ Create", right click on empty space of the hierarchy and Shift+A (entities, `EntityCreateMenu`), "+ Add" of Properties (components: the help line is the last argument of their entry in `ComponentInspectorRegistry.cpp`), "+ New" of the Content Browser (assets: `kAssetKinds` in `ContentBrowserPanel.cpp`). Typing searches names, categories and help ("ptl" finds Point Light), arrows and Enter pick, the last ones used come first. A new entry goes in those tables, not in a menu of its own |
| **Finding anything** | Ctrl+Space, or the box at the right of the menu bar (`Editor/Commands/SearchEverything.h`): the commands of the menus, the entities of the open scene and the files of the project in one list. Enter runs the command, selects and frames the entity, or opens the file in its editor (images and models are shown in the content browser). The menus and this list draw the same table, `MenuBarPanel::GetEntries` |
| **Naming assets** | In place, on the card (`FileGrid::BeginRename`): F2, Rename, and every new asset, which opens in its editor once named. The extension is kept |
| **Autosave** | Every 2 minutes, a modified scene in Edit mode is copied to `Cache/Autosave` of the project, never over the scene. Saving or "Don't save" removes it. Opening a scene with a newer autosave offers Recover or Discard. Documents of the asset editors with changes are copied too, to `Cache/AutosaveDocuments/Copies`, also while the game plays. When a project opens and copies newer than their files are there, a list with a box for each offers Recover or Discard: Recover writes the marked ones into their files (what these had goes to `Cache/AutosaveDocuments/Replaced`), reloads the materials and opens the scene again (`UnsavedWork`, `DocumentRecovery`). Only for files inside the assets. Off in automated runs |
| **Files changed outside** | Save an image in a painting program, export a model again over its file, or bring materials with git, and the open scene shows it in a couple of seconds (`SourceFileWatch`). Images (also those of the sky, sprites, particles and the interface) and materials also in Play; models when it stops |
| **Delete in the Content Browser** | Asks once, then moves files and folders to the recycle bin (Linux: the freedesktop trash). What cannot go there is left where it is, with an error. No undo in the editor |
| **Save Project As** | Copies the project with its assets, with the loading screen, and goes on in the copy, in the scene that was open. What was not saved goes to the copy only: the first project stays as it was. A folder with other things in it gets a new one for the project. Not copied: `Cache`, Visual Studio files, logs and the history of Git (`Lunex-Editor/src/Editor/Project/ProjectCopy.h`). Another name in the same folder only writes another project file |

## Step by step

Run the editor from `Lunex-Editor/` (see [Build and test](BUILD_AND_TEST.md)). A project file on the command line skips the launcher.

1. **Project.** The launcher opens at start. "New project" asks for a template (Day and Night, Blank, Plugin), a name and a location; "Clone from Git" copies a remote repository, with progress and Cancel, and opens the project in it. The card of a project under Git shows its branch, its changes and what is to push or pull. Templates: `Lunex-Editor/src/Editor/Project/ProjectTemplates.h`; Git: `Lunex/src/Project/GitRepository.h`. Later: File > New Project, File > Open Project... (the project file). The folder layout is in the [Asset pipeline](ASSET_PIPELINE.md).
   **Plugins.** The Plugin template makes a project whose product is a plugin. Plugins > Plugin Manager...: `Export...` packs one in a `.lxplugin` file (also the console command `export_plugin <name> <file>`); in another project use `Import plugin...` or drop the file on the window. It is installed disabled. See [API reference](API_REFERENCE.md).
2. **Scene.** A new project opens its start scene, "SampleScene" (Blank: point light, main camera, cube). File > New Scene (Ctrl+N), File > Save Scene (Ctrl+S). Save Scene As... is Ctrl+Alt+S. A new scene has a camera and a sun. **Start scene:** Settings > Project, or right-click on a scene in the Content Browser > "Set as start scene". A build profile can override it ("Start scene" in Build Profiles).
3. **Entities.** Copy, cut and paste (Ctrl+C, X, V with the viewport or the hierarchy focused, or the Edit menu) take the children along, keep world positions and work between scenes of a project. Add with "+ Create" in Scene Hierarchy, right-click on empty hierarchy space, or Shift+A over the viewport (Empty, Group, Mesh, Light, Environment, Camera, 3D Text, 2D, Path, Effects, Physics, Audio, UI); from the viewport it goes on the surface under the mouse (`Viewport/SurfacePick`). Add components with "+  Add" at the top of Properties (it has a search box).
   **Fire, smoke and explosions.** + Create > Fire And Smoke makes a box with everything inside: campfire (with embers), explosion (blast, sparks and debris that leaves trails), smoke column, flamethrower, dust burst (`Lunex/src/Scene/Components/GasPresets.cpp`). Fire On Selection sets the selected mesh on fire. Scale the box to give it room, move the sources inside it, and press Replay in Gas Domain to see it from the start. A Gas Source with Shape = Particles turns the particles of its entity (Simulation = GPU) into fire or smoke; Carried By Gas, in the particles, makes the gas take them along. Example: sandbox scene FireAndExplosions.
   **Things that break.** + Create > Physics has a breakable wall, pillar, window and crate, and Make Selection Breakable. Any closed mesh breaks with a Destructible component: it needs no body or collider (without them its pieces are its collider and it stands still; with a dynamic Rigidbody 3D it moves). Pick what it is Made Of; the cuts are drawn on the selected object and Take Apart separates the pieces while editing. Held By says what stays up. Effect places a prefab where it breaks. In play mode Break It cuts everything. A Gas Source pushes and breaks with Push Bodies (the Explosion preset does).
   **Things that give way.** + Create > Physics has a Jelly Cube, a Soft Ball, a Cushion and Make Selection Soft. Any mesh with a Soft Body component gives way: its inside is filled with cells (drawn in the viewport while it is selected, with what is attached in orange) and the mesh goes with them. "Made Of" picks a material; Attached ties a part of it to an entity, its rigid body or a bone. It takes the place of a Rigidbody 3D and needs no collider.
   **Water.** + Create > Water has Lake, River, Spill and Water Jet. A lake is a rectangle: the ground gives it its shore, so put it in a hollow. A river is drawn by clicks on the ground (Enter ends it) and its points move like those of any curve. "Dig Its Bed", in the bar of the viewport and in Properties, carves the terrain under the water, with banks, in one undo step; ground that is a mesh has to have its hollow already. While a river is selected, arrows show its current. A spill is drawn with clicks like a river: it lies on the ground it finds up to 30 cm over or under the curve, falls where there is none and goes into the water it meets. `Flowing` is its tap (jets have one too): scripts (`water.SetFlowing`) and blueprints (Open Water Tap) open and close it, and with `Starts Empty` the water arrives when the game starts. Looks (Clear, Pond, River, Sea, Mud) set only colour, foam and density. A body floats by its mass and the volume of its colliders: nothing to add to it. A Character Controller wades, floats and swims (section In Water of its properties). Example: sandbox scene WaterDemo.
   **Wind and forces.** + Create > Forces has a wind, a fan, a tornado, a magnet, a repeller, a weightless zone, turbulence and thick air (component Force Field). Move, turn and scale it like any object: the scale is its size, the blue arrow is where a wind blows to. Selected, lines in the viewport show the way the air goes. One field moves bodies, broken pieces, cloth, soft bodies, particles, smoke and water; Acts On chooses. "Grip On Bodies" makes the air move heavier things than it would.
   **Ropes and cables.** + Create > Physics has a Rope, an Electric Cable and a Steel Cable: click where it begins and where it ends (`Viewport/CableTool`). Left on an object, an end is tied to it (Ctrl: to nothing); drag the ends to move them and the blue point in the middle to give it more or less rope. It holds what is tied to it unless Holds is off; with Break Force it snaps. In Simulate it swings, lies on things, and the hand of Simulate grabs, pushes and cuts it.
   **Decals.** + Create > Decals has a bullet hole, a crack, a splatter, a puddle, dirt, a scorch, moss and a paint line: each is a node material made in `Materials/Decals` the first time, to change as you like. Click where it goes; it lies on that surface (Enter or Escape ends). Then drag its middle to slide it over floors and walls, and its corner to size and turn it (Ctrl: every 15 degrees). Right-click on an object > Create Here... puts anything on the very point under the mouse. The inspector says what it paints (color, relief, surface) and on what.
   **Image of a place.** + Create > Post Process has an empty zone and looks to start from (cave, golden hour, cold night, dream, old film, toxic). Scale it over the place: when the camera goes in, the image takes its settings, little by little over its Fade Distance. In Properties, + Change a Setting adds one of them, or a look; the cross gives it back to the project. The colour of the whole project is in Settings > Render > Color Grading.
   **Joints.** Select the door, then the frame (Shift), right-click > Join to Active > Hinge; with one object alone, Join to World. It adds the bodies and colliders that are missing and puts the anchor and the axis where they suit its shape (`Lunex-Editor/src/Editor/Entities/JointSetup.h`). Then drag the anchor (it goes to corners, edges and middles), the end of the axis and the two limits in the viewport (`Lunex-Editor/src/Viewport/JointTool.h`; Ctrl: without snapping); a green arrow is the motor. Chain, with three or more, ties each to the nearest. Breakable, in Properties, gives the force that tears it off. Try it in Simulate.
   **Snow and sand.** + Create > Snow And Sand has layers (snow, sand, ash, mud, gravel) and heaps. Put one over the ground: it takes its shape, up to Reach metres over and under the entity, and lies on roofs, steps and terrain. The presets, first in Properties, change what it is and how it looks, not where. In Simulate, grab things and drag them through it, or use Blast: stopping puts it back. Falls makes it snow (or melt) while playing; nothing falls under a roof. A wind (Force Field with Snow And Sand on) carries what is loose and leaves drifts behind walls and things; Drifts and Wind To Move say how fast and from what speed. Its look can be changed with a material of your own in the entity.
   **Sculpting a terrain.** Select it, Sculpt (in its Properties or in the Mode menu). The palette at the left of the viewport has the brushes in groups: build up (Draw, Clay, Layer, Crease, Pinch, Noise), surface (Smooth, Flatten, Level, Polish, Sharpen, Terrace), shape (Grab, Smudge, Ramp, Stamp, Restore), erosion and the mask. Ramp goes from where the button is pressed to where it is released; Stamp puts the pattern of the brush once, and dragging gives its size and its turn. Brushes, in Properties, has finished ones (Mountain, Canyon, Road, Weathering...) sized for that terrain. Layers keep what is sculpted on them apart: hide it, weaken it, turn it upside down, or bake it into the ground. The mask (red) protects: paint it, or make it from slopes, heights, hollows or ridges, then blur, grow or invert it. Symmetry mirrors the stroke in X, in Z or around the center.
   **Shaders of your own.** + Create > Look has finished styles (Cartoon, Comic, Watercolour, Pixel Art, Old Screen); each one is an entity with a Render Style, whose Properties show the values that the file declares. Edit Code (or a double click on the file) opens it in Visual Studio, in the solution of the project; each time it is saved the viewport shows it, and what is wrong is written to the console with its line (click: Visual Studio goes there) while the last version that worked stays. `Lunex-Editor.exe --check-code <project>` compiles all of them without opening the editor. Content Browser > New > Look starts a Lighting, Surface or Effect Shader. A surface shader is used in a material: Make Material (in its editor and in its menu in the Content Browser), or drop the file on the canvas of any material; its values are the inputs of the node. Example: sandbox scene ShadersDemo.
   **Particles.** + Create > Particles makes a finished one: fire, smoke, sparks, burst of embers, dust, snow, rain, magic (`Lunex/src/Scene/Components/ParticlePresets.cpp`). "Start From An Effect..." in its section of Properties puts another one in its place, in one undo step. They run while editing ("Preview In Editor"), with "Stop", "Burst x10", "Clear" and the count alive at the top. "Rotation" 0 and 0 keeps upright a texture that has an up side. Create > Effects > Node Effect makes one with several emitters in geometry nodes and opens its graph: Simple, Campfire, Explosion, Portal, and Burning, which goes on the active mesh and fits its size. The bar of the node editor shows how many are alive and has "Restart"; "Play On Start" is in the Geometry Nodes section of Properties.
4. **Hierarchy and prefabs.** The search lists every entity whose name contains the text, with its parent at the right. Selecting an entity elsewhere opens its parents and scrolls to its row. Drag a row onto another to parent it; onto its own parent or onto empty space to unparent. Right-click a row > "Create Prefab" writes a `.luprefab` to the project's "Prefabs" folder. Place it by dropping it on the viewport or on empty hierarchy space. Parenting has limits: [Known limitations](KNOWN_LIMITATIONS.md). The eye at the right of a row hides while editing (the game still draws it): click (the selection, if the row is in it), drag over other eyes, Alt+click to isolate. "Hidden In Game" in the row's menu hides it in the game too (warning colour). "N hidden" at the top and "Show All" bring back only what was hidden while editing.
   A prefab placed this way (and the entity it was made from) stays **linked** to its file: names in the prefab colour, an icon on the root. Its entities show a "Prefab" card at the top of the Properties panel: the file (click shows it in the content browser), "Apply All", "Revert All", "Unlink", and this entity's changes, each with "Apply" and "Revert". A button is one undo step for the scene; the prefab file is not undone. A file changed on disk is taken when the scene is opened or saved. Not shown while playing.
5. **Finding assets.** The search of the Content Browser looks in the open folder and everything below it; right-click a result > "Go to its folder".
   **Material.** Content Browser, right-click on empty space > Material. Drag the `.lumat` onto the Material section of a mesh entity, or press "+ New" there. "Nodes" (or double-click the file) opens the Node Editor; Ctrl+S with it focused saves. Surface values edited in Properties save when you let go.
6. **Model.** Drop the files from the system onto the viewport (imported and placed) or onto the Content Browser (copied to that folder, then the dialog opens). Double-click a model to import it; with several selected, item menu > Import as Mesh Asset... The dialog shows the model with its size in meters next to a person of 1.80 m: if it is wrong, change Units. See [Asset pipeline](ASSET_PIPELINE.md).
7. **Animation.** Add the Animator component. "New Graph" or "Graph From Clips" makes an animation graph. To pose: select the model, Mode menu > Pose Mode (Ctrl+Tab with the mouse on the viewport), move bones with G, R, S and press I to key. Keys and curves: View > Animation Editor, or double-click a `.luanim`; model clips need "Convert to Action" to be edited. Actions are written as you edit them. Rigging: components Armature ("Edit Armature" mode), Skin Weights ("Weight Paint" mode) and Rig. To put something in a hand (weapon, lamp, hat): + Add > Bone Attachment, "Skeleton Of" the character, "Bone" (list with search); then move and turn it as anything else, and it keeps its place in the bone.
8. **Script and blueprint.** Content Browser > Script creates the `.cpp`; double-click opens it in the system's code editor. Add the Script component, then press "+ Add Script" and choose one of the project's scripts, or drop the `.cpp` on that button. The inspector shows the status, a "Compile" button and the variables. Blueprint: Content Browser > Blueprint, add the Blueprint component, drop the `.lublueprint` on it. API: [API reference](API_REFERENCE.md).
9. **Geometry nodes.** Add the Geometry Nodes component, press "New Geometry Nodes", or drop a `.lugeo` on it. + Create > Path has things that follow a curve: Road, Fence, Pipe and Railway. With a curve selected they are made along it; if not, click on the floor to draw one, Enter to finish. They are laid on the terrain when the scene has one, and move with the points of the curve; width, spacing and the rest are in the Geometry Nodes section. "Fire Along Selected Curve" puts it in flames.
10. **Game interface.** "+ Create" > Interface (elements, or ready-made Main Menu, HUD...). View > UI Editor to lay them out; "Try it" previews.
11. **Sound.** Drop the audio file into the Content Browser. "+ Create" > Audio > Audio Source, then drop the file or a `.luaudio` (Content Browser > Audio Asset) on its source field, or drop the sound on the viewport. Sound files show their waveform; the button on the card, or Space, plays them. **Reach:** with Spatial on, drag the two handles in the viewport (full circle: full volume, hollow: silent; Ctrl rounds to 0.5 m) or the two lines of the curve in Properties, or start from Whisper, Voice, Machine, Gunshot or Explosion. A source that used the settings of its asset gets a copy of them at the first change (`AudioSystem::TakeOwnSettings`). **Hear the scene without Play:** the note button of the viewport bar (`View.HearScene`) plays what starts on its own, the music and the reverb zones from the camera, and follows every edit (`AudioSystem::Audition`); there are no colliders, so nothing is muffled by walls. **Footsteps:** select the files of the steps in the Content Browser (Ctrl+A takes the whole folder or search), right click > Create Audio Asset with these sounds: named after what they have in common and sorted by surface when the names say it (`step_wood_1`); "By Surface" in the audio editor does it for an asset. Say what each floor sounds like in its material ("Sounds Like"), and add the Footsteps component to who walks. **Trim and level:** in the audio editor, drag the two ends of the waveform to play only a stretch of a file (it is not touched; they go to where the wave crosses zero, a double click takes all of it; a Clip node has it as From and To). Below it, how loud the clip is heard in LUFS and its peak, in orange when it would distort; "Same Loudness" sets the volume of every clip of the asset so that they are heard alike, and the Events tab of View > Audio has a LUFS column to find the sound that stands out. The Voices tab says which clip sounds, how much of it is heard and what did not play. **Ambience by zones:** "+ Create" > Audio > Audio Zone, a sphere or a box with handles in the viewport; its Sound loops while the listener is inside, and a zone with a higher Priority covers the others (a hut in a forest). **Walls:** a source with Occlusion is muffled by each wall in between, less by wood or glass than by stone ("Sounds Like" of the material, `AudioSpace::Blocks`). **Music that follows the game:** give layers of the music a parameter, and add Audio Parameter to the player: it moves it with who knows about the player (Perception), the distance to the listener, the speed or the hour. "Try A Value" moves it while the scene is heard without Play. **Sound graph:** what a sound does, made with nodes. Content Browser > Sound Graph, or "Make it a graph" in the audio editor (it turns the clips, the switch and the parameters of an asset into nodes). "Start from..." has graphs with the places for the files empty: variations, near/halfway/far, engine by its revs, ambience, by surface, start-middle-end. Drop audio files on the canvas (several at once come with a Random). Nodes choose (Random, Switch, Chance, Only If), order in time (One After Another, Repeat, Delay), put in layers (Mix, Blend by a value) and shape (Adjust, Vary, Fade); green nodes are numbers that move while it sounds (Parameter, Distance, Time, Random Value, Wave, Math, Map Range, Curve). Space plays it: what sounds glows, a number that is dragged is heard at once, and the Listening part of the sidebar has the distance, the game parameters and the switches the graph uses. It is a `.luaudio` like any other: everything that plays one plays its graph. **Shared distances:** Distance in the 3D section of the audio editor gives a name to an attenuation; every sound that uses it changes with it (`AudioMixer::Attenuations`, saved in `AudioMixer.yaml`). Buses and events: View > Audio (mixer, events, Wwise). Music: Content Browser > Music, then a Music component.
12. **Navmesh.** Add the Nav Mesh Volume component, press "Bake". Add Nav Agent to who walks. F4 shows the mesh. Bake again after changing geometry.
13. **Cinematic.** Content Browser > Sequence, or View > Sequencer (cinematics) > "New Sequence". "+ Add" tracks, "Save". Give an entity the Sequence component ("Play On Start", or play it from a script or blueprint). **On a rail:** select a curve, + Create > Path > Camera on Selected Curve, and key its Place on Curve. Anything does it with a Route in the mode Held (a train, a lift): it stays on its curve while editing too, and the pin over the line drags it.
14. **Play.** Toolbar over the viewport: Play / Stop (Ctrl+P), Simulate (the physics without scripts, seen from the editor camera; see 14b), Pause (Ctrl+Shift+P), Step (F10, one frame of 1/60 s while paused). Play runs a copy of the scene: what changes in it is gone at Stop. Escape frees a captured mouse; click the viewport to give it back. Editor shortcuts stay active while the game runs. Saving a script (or a header it includes) while playing compiles it and replaces it without stopping; what it keeps is in [API reference](API_REFERENCE.md#how-scripts-are-built).
15. **Multiplayer Play.** Save the scene. Arrow next to Play: "Players" (1 to 4; 1 is offline), "Port", simulated "Lag", "Jitter", "Loss". With more than one, this editor hosts and opens one `Lunex-Runtime.exe` window per other player, each loading the scene from its file. Client logs: "Lunex-Client1.log" and so on. Entities that replicate need the Network Object component: it says what of them goes (animator, Synchronized Properties) and how often (Priority, Detail Distance). View > Multiplayer shows the players, what goes and comes, which objects cost the most (click: selects them) and changes the simulated network while it runs.
14b. **Touch the physics.** While simulating, the bar at the bottom of the viewport (`Viewport/PhysicsHandTool`) chooses what the left button does. **Grab**: drag anything that moves (bodies, pieces of what broke, soft bodies, cloth, characters with a Ragdoll, which go limp), lift it, let it fall or throw it; the wheel brings it nearer or farther, Shift + wheel turns it. **Push**: a blow where you click, that breaks what can break. **Blast**: an explosion, with its reach drawn. **Select**: choose entities and move them with the gizmo (keys 1 to 4) or G / R / S: the body goes with the hand whatever its type, pushes what it meets, and falls when let go. All of it moves the smoke, the water and the particles that collide. Stop puts the scene back. Behind it: `Physics/PhysicsGrab` (any running scene) and `PhysicsSystem3D::SetCarried`.

16. **Build.** Build > Build Profiles... (Ctrl+Shift+B), pick a profile, "Build (name)". "Save the scene and the project first" is on by default and does nothing while playing. Then "Run game" or "Open folder". See [Build and test](BUILD_AND_TEST.md).

## Panels

| Panel title | Opens with | For |
|---|---|---|
| Scene Hierarchy, Properties, Content Browser, Viewport, Settings | always shown | Settings pages: Render, Path Tracing, Raster, World (opens World Nodes), Physics, Viewport, Project (start scene, loading screen of the game) |
| Console | shown at start; the grave accent key | log and commands. One row: search, a switch per kind of message with its count (Trace starts hidden; Script and Compile appear when there are any), clear, and a menu (follow, copy or export what is shown, only one category, new log, PowerShell and CMD tabs). Equal lines in a row count as one; a double click on a line that names a file (`name.cpp(12)`) opens it, shaders at their line. Tab completes a command and what is written shows the ones that match; `script <file>` runs the commands of a text file of the assets folder |
| Stats | shown at start; F1 or View > Stats | frame time and its breakdown, triangles drawn. On Vulkan raster also the time of each GPU pass, what the levels of detail save, the triangle groups drawn (Triangle groups, the last shading button of the viewport, paints each one). On Vulkan also the video memory by use (textures, geometry, ray structures, images of the frame...) and how many scene textures are kept smaller for lack of room |
| Settings > Viewport > Editor Performance | Settings panel | frames per second of the editor while you edit (120; 0: no limit) and 10 while another program has the focus (`Lunex-Editor/src/Editor/Preferences/FramePacing.h`). Nothing is held back while a game runs, a scene loads or a test measures |
| Scene Cost | View > Scene Cost | models, textures and lights of the scene from the most to the least expensive (counted, not measured: `SceneCost::Count`), with advice; a click selects the entities that use one |
| Take a Picture | View > Take a Picture | the scene as the viewport shows it, without the editor over it, in a PNG of the size you want (up to 4K) in `<project>/Pictures`. Frames: how many are drawn before it; with the path tracer each one adds samples. Vulkan (`Lunex-Editor/src/Editor/Viewport/ScenePicture.h`) |
| Timeline | shown at start; View > Timeline | playback bar |
| Node Editor, Blueprint, Geometry Nodes, Animation Graph, Behavior Tree, Data Table, Audio, Music | double-click the asset (or create it) | asset editors; `*` in the title means unsaved |
| Nature | double-click a `.lunature`, or "Edit In Nature" in Properties | plants, rocks and crystals: parts on the left, live preview in the middle (click a piece to choose its part; drag the green point for the length, the orange one for the width), values on the right. Variations shows others of its kind; Place In Scene puts it in front of the camera |
| Sequencer | the asset, or View > Sequencer (cinematics) | cinematics |
| Animation Editor | a `.luanim`, or View > Animation Editor | keys, curves, NLA strips |
| UI Editor | View > UI Editor | interface layout, variables, translations |
| Scatter brush (`Viewport/ScatterTool`) | Mode menu > Scatter Brush | paints objects on the meshes under the mouse. Drop meshes or prefabs on the viewport, or take entities as they are with Add Selection: each is a chip (click: use it or not, wheel: how often, right click: out). Drag paints, Ctrl+drag erases only what is in its group, [ and ] radius, Shift+[ and ] spacing. Radius, Spacing, size range, Align, Turn, Single, One Surface; Tilt, Sink, Max Slope (60: floors only) and From Base under More. The palette and the settings stay with the project (`EditorScatter.txt`, `Viewport/ScatterPalette`); the painted things are ordinary entities under a group |
| Curve tool (`Viewport/CurveTool`) | select an entity with a Curve, or one with a Route | in the viewport: drag the points over the floor (Shift: up and down) or use the gizmo, click the line for a new point, draw a curve click by click (pencil of its bar, + Create > Path > Curve), Del removes a point, right click for more; the stops of a route slide along it, and so does the pin of where it starts (or is held). + Create > Path > Patrol Route for Selection makes the selected characters walk around. The bar over the viewport also previews who walks the route without playing, and puts the character at the start |
| World Nodes | Settings > World | sky, clouds, fog and environment graph. Settings > World edits the usual without the nodes: the hour of the day, the sun, the moon, the stars, the clouds (with presets) and their lightning (Strike One tries it without playing), the fog. Paint Where They Are opens the Cloud Map window (`Lunex-Editor/src/Panels/World/CloudMapPanel.cpp`): the sky from above, with brushes for more or fewer clouds, taller or flatter, over the live sky. Each stroke can be undone and is written to its PNG at once; the scene only keeps which image it is, and where. An image dropped on the button serves too. + Create > Environment turns the sky, the clouds and the fog on and off. A new scene starts with a Day Night Sky, clouds and a sun. In the viewport, Ctrl+L and the mouse move the hour (and, up and down, the north) |
| History | Edit > History | timeline of the changes; click one to jump to it |
| Multiplayer | View > Multiplayer | how many players Play starts, a worse network to try (None, Cable, Wi-Fi, Mobile, Terrible) and, while playing, traffic, players and what costs most |
| Build Profiles | Build menu | export: what it builds, window, contents and the settings it changes |
| Plugins | Plugins > Plugin Manager... | plugins of the project: new, import, export |
| Audio (tabs Mixer, Events, ..., Wwise) | View > Audio | sound. Voices: what sounds, how loud it is heard, and what did not play or was cut, with the reason |
| Input Settings, Outline Preferences, Job System Monitor | Preferences menu (Input Settings also Ctrl+K) | editor options |

View lists every panel: the ones that are always there come to the front, the others open and close. Every panel has a place of its own the first time it opens (a tab beside a related one, not a loose window); `Lunex-Editor/imgui.ini` keeps where it is put afterwards.

**Layouts** (View > Layout, `Lunex-Editor/src/Editor/Layout/EditorLayouts.h`): Lunex, Unreal, Wide View and Animation come with the editor; "Keep this one as..." saves the current arrangement for every project, in `Lunex/Layouts/<name>.ini` of the roaming app data. "Dock the Loose Windows" puts each floating panel back in its place. While another tab covers the viewport, Vulkan does not draw the scene (`EditorLayer::RenderVulkanScene`).

**Data tables** (`Lunex-Editor/src/Panels/DataTablePanel.cpp`): right click on a header for its name, type, default and place; on the name of a row to duplicate, insert, move or delete it. **Copy All** and **Paste** exchange cells with a spreadsheet: column names in the first line, row names in the first column; what exists is changed and the rest is added. Drop a file on an Asset cell. Closing the tab saves.

## Shortcuts

Scoped keys work only while their place is active (mouse over the viewport or node canvas, or the panel focused), and there they replace the global action on the same key. Keys reach the actions from any panel (`ImGuiLayer::OnEvent`), except single keys over a text field and any key while a popup is open: a global action that touches the scene must check where it is (`InScene` in `EditorActions.cpp`). Remap in Input Settings. Defined in `Lunex-Editor/src/Editor/Commands/EditorActions.cpp` and `Lunex-Editor/src/Editor/Input/PanelShortcuts.cpp`.

| Scope | Keys |
|---|---|
| Global: files | Ctrl+N / O / S scene (new, open, save), Ctrl+Alt+S save as; Ctrl+Shift+N / O / S project; Ctrl+Shift+B build profiles |
| Global: play | Ctrl+P play or stop; Ctrl+Shift+P pause; F10 step |
| Global: edit | Ctrl+C / X / V copy, cut, paste entities (viewport or hierarchy, Object mode); Ctrl+Z undo; Ctrl+Y or Ctrl+Shift+Z redo; Ctrl+D duplicate in place; Ctrl+A select all; Delete; F2 rename; Escape clear selection. Those on entities act only from the viewport or the hierarchy |
| Global: view | 1 to 4 gizmo none, move, rotate, scale (fixed); F1 stats; F3 colliders; F4 navmesh; grave accent console; Ctrl+K input settings |
| Viewport, Object mode, editing | G / R / S move, rotate, scale (X, Y, Z lock the axis, with Shift the plane; type an amount; Enter confirms, Escape or right click cancels); Shift+D duplicate and move; Alt+D instance and move; X delete; Shift+A add menu |
| Viewport, not while playing | numpad 1, 3, 7 front, right, top (Ctrl: opposite side); 9 opposite; 5 orthographic; 4, 6, 8, 2 orbit; F or numpad period frame; 0 look through camera; Ctrl+Alt+numpad 0 camera to view; Shift+1 to 9 go to a saved view, Ctrl+1 to 9 save it (also in the menu of the view's name, `ViewMenu`; each scene opens where it was left, or at its camera the first time: `SceneViews`, `EditorViews.txt` of the project and `Cache/Editor/LastViews.txt`); Shift+Alt+Z overlays |
| Viewport camera | right button held: fly (WASD, Q and E down and up, Shift faster); middle button: pan; wheel: zoom |
| Viewport mouse | click selects (Shift adds, Ctrl toggles); drag box-selects (Shift adds, Ctrl removes) |
| Pose mode | G, R, S; Alt+G / R / S clear; I key, Alt+I delete key; A select all, Alt+A none; [ and ] parent or child bones |
| Sculpt | left drag sculpts; Shift the opposite; Ctrl smooths; [ and ] radius (Shift: strength); hold F and move: size (sideways) and strength (up and down); M mask; X mirror; Escape cancels the stroke |
| Weight Paint | [ and ] brush radius (Shift: strength) |
| Scatter brush | [ and ] radius (Shift: spacing); Ctrl erases |
| Edit Armature | Ctrl+R roll; Shift+N recalculate roll |
| Viewport or hierarchy, Object mode, editing | H hide the selection while editing; Shift+H isolate; Alt+H show all |
| Hierarchy focused | Ctrl+G group; Alt+G ungroup |
| Content Browser focused | Ctrl+C / X / V files; Ctrl+D duplicate; F2 rename; Delete; Alt+Left, Right, Up navigate |
| Node editors | Shift+A add; G move; X delete (Ctrl+X dissolve); Shift+D duplicate; Ctrl+C / V; F link; Ctrl+G group, Ctrl+Alt+G ungroup, Tab enter, Ctrl+Tab leave; Home frame all |
| Asset editors | Ctrl+S saves the asset (material, blueprint, geometry nodes, anim graph, behavior tree, data table, audio, sequence). Music saves itself |
| Sequencer, Animation Editor | Space play; arrows step; I insert key; X delete; Shift+D duplicate. Full list in `Lunex-Editor/src/Editor/Input/PanelShortcuts.cpp` |

Viewport buttons: the Mode menu (Object, Sculpt, Pose, Weight Paint, Edit Armature, Scatter Brush), the pivot and orientation buttons, and the top-right bar (snap, camera to view, lock camera, overlays, gizmos, game interface, hear the scene, shading). **Game interface:** while editing, only the screen canvas of the selected element is drawn over the scene; the button shows them all. Reaches of point and spot lights, sounds and reverb zones are drawn for the selected entities only.

## Undo, and what it does not cover

Covered (one shared history of 200 entries, in Edit mode only): entities and components of the edited scene, render and post-process settings, and documents shown by their editors (node graphs, World graph, behavior tree, sequence, audio, music, actions). **Opening or creating a scene clears the whole history**, asset entries included.

Not covered: file operations (create, delete, rename, move, import), anything done in Play or Simulate, physics and collision layer settings, editor preferences, build profiles.

# Part 2: changing the editor

## Composition

| Piece | Where |
|---|---|
| Entry point | `Lunex-Editor/src/Editor/LunexEditorApp.cpp` pushes `EditorLayer` |
| Owner of everything, wiring (the `Connect...` functions), frame | `Lunex-Editor/src/Editor/EditorLayer.h`, `.cpp` |
| Edited and running scene | `Lunex-Editor/src/Editor/Scene/SceneSession.h` (`Edited` is what you edit, `Active` what is shown) |
| Loading screens | `Lunex-Editor/src/Editor/Loading/EditorLoading.h` (the stages of opening a project or a scene, a piece per frame), `LoadingScreen.h` (what is drawn). A scene is read through `SceneSession::BeginOpen` and `UpdateOpen`; if it fails, the scene that was open stays |
| Loading screen of the game | `Lunex-Editor/src/Panels/Settings/Pages/LoadingScreenSection.h`: a preview that moves, three layouts, picture, texts, tips, colours, and "Make One to Edit", which writes `Scenes/LoadingScreen.lunex` with the same look to change in the UI Editor. How it works: [Loading screen](ECS_GUIDE.md#loading-screen) |
| Thumbnails | `Lunex-Editor/src/Panels/ContentBrowser/AssetThumbnailProvider.h`: a mesh is read on a worker, one at a time, and its picture is kept in `Cache/Thumbnails` |
| Project create, open, save | `Lunex-Editor/src/Editor/Project/ProjectController.h`; `ProjectAutosave` |
| Selection, entity operations | `Lunex-Editor/src/Editor/Selection/EntitySelection.h`, `Lunex-Editor/src/Editor/Entities/EntityOperations.h` |
| Panels | `Lunex-Editor/src/Panels` |
| Viewport tools and gizmos; picking and overlays | `Lunex-Editor/src/Viewport`; `Lunex-Editor/src/Editor/Viewport` |
| Undo, UI tests | `Lunex-Editor/src/Editor/Undo`, `Lunex-Editor/src/Editor/UiTest` |
| Reusable widgets | `Lunex-Editor/src/UI` |

Frame: `EditorLayer::OnUpdate` (jobs, script auto-compile when editing, input, viewport render with `SceneSession::Update`, previews, project autosave), then `EditorLayer::OnImGuiRender` (dockspace, menu bar, `RenderPanels`, viewport panel, `UndoShortcuts::Update`, launcher last). Code that replaces or writes the scene goes through `SceneSession` (what the user asks for through its `Request...` functions or `Confirm`, so that unsaved changes are asked about); its `OnContextChanged` hands the new scene to panels, so do not keep an old `Ref<Scene>`.

## Make an edit undoable

| You change | Do |
|---|---|
| Components of the edited scene, through anything | Nothing. `SceneTracker` compares snapshots after each interaction. The component needs a serializer ([ECS guide](ECS_GUIDE.md)) |
| `PostProcessConfig` | Nothing (`RenderSettingsTracker`) |
| A document saved as text | Call a tracker every frame it is shown: `UndoDocuments::TrackGraph`, `TrackBehavior`, `TrackSequence`, `TrackAudio`, `TrackMusic`, `TrackAnimation` (`Lunex-Editor/src/Editor/Undo/UndoDocuments.h`), or `UndoHistory::TrackDocument` with save and load functions. In `onRestored`, mark dirty or save |
| Something else | `UndoHistory::Push({ name, undo, redo })`, or an `UndoTracker` registered with `UndoHistory::Track` |

Unsaved changes come from the same history: entries of the edited scene carry a revision (`UndoHistory::SceneRevision`), so undoing back to the saved state clears the `*`. World and shadow settings are compared as text (`SceneSession::TrackChanges`).

Entries are made after a key or mouse release once nothing is active or dragged. A change made by code with no input is picked up, merged, at the next interaction. Never call `Push` for scene edits: they would be recorded twice.

## Recipes

New files: add the file, then run premake.

**Panel** (model: `Lunex-Editor/src/Panels/StatsPanel.cpp`)
1. Class in `Lunex-Editor/src/Panels` with `OnImGuiRender` and `Toggle`. Use `UI::BeginPanel(title, &open)` and always `UI::EndPanel()` (`Lunex-Editor/src/UI/UILayout.h`). Return early when closed.
2. Member in `EditorLayer`, call it from `EditorLayer::RenderPanels`, set callbacks in a `Connect...` function.
3. Give it a menu entry (below), or a closed panel cannot be reopened.
   Add its title to `kWindows` in `Lunex-Editor/src/Editor/Layout/EditorLayouts.cpp` and call `EditorLayouts::Place(title)` before it begins, so it opens docked.
4. Sliders and checkboxes are `UI::SliderFloat`, `UI::SliderInt` and `UI::Checkbox` (`Lunex-Editor/src/UI/Controls/ValueSlider.h`), not the ones of ImGui; colors come from `UI::Colors`, so the themes reach them.

**Component inspector:** [ECS guide](ECS_GUIDE.md), "Add a component type". The draw function is `void Draw...(Entity, InspectorContext&)`, declared in `Lunex-Editor/src/Panels/Properties/Inspectors.h`.

**Menu command**
1. A `std::function<void()>` in `Lunex-Editor/src/Panels/MenuBarPanel.h` (like `OnOpenAudio`).
2. A line in the table of its menu, in `MenuBarPanel::GetEntries` (section, name, icon, function, help and `KeysOf("Action.Name")` if it has keys): the menu and the search box both show it.
3. Assign it in `EditorLayer::ConnectMenuBar`. A menu's shortcut text binds nothing: add the action too.

**Shortcut**
- Command: `Add("Area.Name", "description", { { Key::X, Ctrl } }, [t] { ... });` in a `Register...Actions` function of `EditorActions.cpp`; pass a scope from `Lunex-Editor/src/UI/Input/ShortcutScopes.h` as third argument to limit it. What it reaches goes in `EditorActionTargets`.
- Panel key: register in `PanelShortcuts.cpp`, then in the panel `Shortcuts::ActivateIfFocused(ShortcutScope::X);` and `if (Shortcuts::Pressed("Area.Name")) ...`.
- A saved binding wins over a changed default: delete the entry from the bindings file to see the new one.

**Asset editor:** [Asset pipeline](ASSET_PIPELINE.md), "Add a new asset type". In addition: track the document for undo, add a scope and a `X.Save` entry in `PanelShortcuts.cpp` (else Ctrl+S saves the scene while your panel has focus), and show `*` when dirty.

**Project setting or editor preference**

| Kind | Add it in | Stored in |
|---|---|---|
| Engine setting (the runtime reads it too) | `v.Field("Name", value)` in `Lunex/src/Project/Settings/EngineSettings.cpp` | project file, one key per section |
| Editor preference per project | `Lunex-Editor/src/Editor/Project/EditorSettings.cpp` (`EditorSettings::RegisterSections`, `SettingsSection`) | project file |
| Per user (theme, graphics API, recent projects) | own file, as in `Lunex-Editor/src/UI/Lunexi/Theme.cpp` | "Lunex" folder of roaming app data |
| Key bindings | `InputManager` | "assets/InputConfigs/EditorInputBindings.yaml" under the working folder, shared by all projects |
| Window layout | ImGui | "imgui.ini" in the working folder |
| Layouts the user keeps | `EditorLayouts::Save` | "Lunex/Layouts" folder of roaming app data |

`ProjectAutosave` writes the project file whenever its serialized text changes (checked every 0.5 s, not while playing): no save code is needed. Snap, shading and gizmo visibility are not saved. The `InputBindings` list of the project file is read and written but nothing in the editor uses it.

For a control in Settings: fields in a page under `Lunex-Editor/src/Panels/Settings/Pages` (`Settings::BeginSection`, `Settings::EndSection`). A new page is a `SettingsPage` subclass added in the `SettingsPanel` constructor.

## Code in Visual Studio

Scripts, plugins and `.lushader` files open in Visual Studio (2026 or 2022, whichever is chosen in Preferences > Code Editor): a double click in the Content Browser, Edit Code, or Build > Open in Visual Studio. `CodeWorkspace::Write` (`Lunex-Editor/src/Editor/Code/CodeWorkspace.h`) keeps `<project>.sln` and `<project>.vcxproj` beside the project; they are written again when files are added, and never over one made by hand.

- Build in Visual Studio runs `Lunex-Editor --check-code <project.lunex>` (`CodeCheck.h`): it compiles the scripts and the shaders, and errors go to the Error List with their file and line. `--all` compiles everything again.
- Build > Debug This Editor attaches the debugger of that Visual Studio to the editor: breakpoints of scripts stop while playing.
- An open Visual Studio with the solution is used again. When the solution changes while it is open, Visual Studio asks to reload it, and does not answer the editor until that is closed.

## UI automation

`LUNEX_UITEST_AUTOSAVE=<seconds>` turns on the autosave and recovery of scene and documents, off in these tests. Set `LUNEX_UITEST` to a script file and optionally `LUNEX_UITEST_OUT` to a folder (default: the script's). `uitest.log` there gets PASS, FAIL and a final DONE line with the counts; `shot` writes a BMP of the whole editor and `picture <name> [width height] [frames]` a PNG of the scene alone, both without what other programs draw over the window. The script starts once a project is open, so pass one on the command line. The editor closes when the script ends. All commands: header comment of `Lunex-Editor/src/Editor/UiTest/UiDriver.h` (click, drag, key, type, expect...).

```
# a label matches whole, or by part with ~
scene Scenes/SampleScene.lunex
select "Cube"
expect "~Add" in "Properties"
play
wait 1
shot playing
stop
save-project-as C:/tests/copy/Copy.lunex
quit
```

```powershell
# from Lunex-Editor/
$env:LUNEX_UITEST = "C:\tests\play.txt"; $env:LUNEX_UITEST_OUT = "C:\tests\out"
& <build folder>\Lunex-Editor.exe <project.lunex>
```

**Check the log for FAIL: the exit code is 0 even when a command fails** (seen on 2026-12-22).

## Rules

- The runtime does not link the editor. Anything a game needs goes in `Lunex`; anything that needs ImGui panels, undo or selection stays in `Lunex-Editor`. See [Architecture](ARCHITECTURE.md).
- Reuse before writing widgets: `Lunex-Editor/src/UI/UILayout.h` (panels), `UI/Controls` (buttons, inputs, `PropertyFields`, `ContextMenu`), `UI/Components` (`ComponentDrawer`, `FileGrid`, dialogs; `Readouts.h`: tiles with a figure, plots, bar rows, pills, notes), `UI/Graph` (`NodeGraphEditor`, `GraphWorkspace`), `UI/Icons`, `UI/Lunexi/Theme.h` (colours).
- Editor changes have no unit tests: build `Lunex-Editor`, then try it or write a UI test script.
