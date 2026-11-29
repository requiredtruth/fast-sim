# Long Road v2.6.13 — Stack placement, wall mounting and audible music

- Normal placement transfers the entire held stack (including cash) to one physical cargo slot or placed world object. Quantity is conserved; construction pieces still build one piece at a time. Visible bounded stack layers, stack-aware collision envelopes and previews, supported world/cargo stacking, and top-first removal.
- Mountable decorations, shelves and cabinets align to walls; manual RV side-wall mounting uses vehicle-local cargo coordinates. Not all objects are wall-mountable. Existing roof/floor placement and save format preserved.
- Fresh random seeds for new trips and demos using system entropy when available, time/counter fallback and persisted last-seed guard. Explicit CLI seeds and saved trips retain reproducibility.
- Independent MUSIC volume (default 75%), substantially louder original ambient soundtrack with melodic plucks, separate from environmental ambience.
- Two shader upgrades: close-range terrain/road material grain and weathered variation; richer prop lighting, contact-like shading and material highlights. No external texture or audio assets.
- Added nine missing item variants; ITEM-CATALOG.md contains 332 built-in IDs and 151 reference mappings. Duplicate records and internal templates are documented; functional parity is not complete.
- Mandatory physical 30-unit cash stack placement regression; previous tests retained. Wall placement and Android music audibility require device gameplay verification.

# Long Road v2.6.12 — Passing traffic, rooftop access and expanded content

- Normal traffic attempts a persistent, clearance-checked pass around stopped vehicles, checking other cars, pedestrians, road boundaries and scenery. Waiting drivers issue at most a brief warning horn until moving again; horn gain reduced.
- RV has a visible rear-side ladder, timed ascent/descent and walkable roof with local placement coordinates. Use the ladder near its base or top; roof items persist with cargo. Roof access requires a parked RV. Roof edge is bounded for safe walking.
- 111 added lootable item definitions plus two seed/crop pairs, including reference-inspired food, kitchen tools, furnishings, electronics, paint, tools, vehicle body parts and extra camping gear. Original procedural geometry for 12 item shape groups; furniture variants share shapes with distinct color treatments.
- Spray paint changes vehicle color; existing recipes, component assembly, gardening, storage and survival features retained. New items are not all independently functional (solar electrical grid, generator wiring, camera photography, chest locks and extra detachable body panels remain outstanding).
- Runtime-generated original ambient music, quieter horns, detailed roof ladder and rails. No recorded music or downloaded models.
- Inspect gate checks representative new catalog entries. Existing navigation, pickup, placement, component and driving gates retained. Overtaking and roof ascent still require extended gameplay verification.

# Long Road v2.6.11 — Purposeful survival routine

- Initial RV organization physically retrieves loose starter cargo and uses the same visible placement controls; sorts other carried gear before departing, with bounded retries.
- Faster jogging along clear segments, slower near doorways and obstacles. Prior clearance and collision protections retained.
- Loot selection values food, water, fuel, tools and ingredients; considers hotbar capacity, remembers targeted items, and continues collecting after a batch unload while the stop budget remains. Stop search budget increased.
- Explicit camp cooking sequence uses gathered ingredients, retrieves lighter from cargo where needed, finds clear off-road space, lights a real fire, waits while cooking, then consumes or retains the result. Warm beans recipe added. No automatic resource creation. Existing craft and sleep features retained.
- Cooking ingredient/output regression added to inspect gate. Existing navigation, physical pickup/placement and 250m road progress tests retained.

# Long Road v2.6.10 — Committed road maneuvers and detachable vehicle parts

- Replace repeated scouting exits with two-stage footprint-scored forward/reverse maneuvers. Road merge target persists, forward road progress is measured, and routine scavenging cannot interrupt a maneuver. Start demo RV aligned with the road on the starting station approach.
- Seven removable/reinstallable component sockets (four wheels, battery, engine, radiator). Aim and USE with empty hands to remove, hold the exact part and USE at its empty mount to install. Removed wheels disappear and lose suspension support; missing wheels, motor and battery prevent driving. Home vehicle missing-part state saved. Existing repairs remain for installed parts. Initial implementation uses front service sockets rather than a fully animated engine bay; component condition is not tracked per loose object.
- Smaller demo starter kit; normal player kit unchanged. Additional procedural RV roof and utility trim.
- Mandatory driving regression uses actual seeded demo RV start and measures 250m forward progress with at most one exit. Component conservation check covers all seven sockets. Prior navigation/placement gates remain.

# Long Road v2.6.9 — Persistent trip decisions and building entry

- Memorize visited and inaccessible loot by stable world key, remember stop areas in absolute coordinates across streaming/rebasing, and hold a selected target instead of switching on reused indices.
- On boarding, commit to a minimum 24 seconds and 240 metres before routine scavenging. Emergencies override the commitment. Remember visited areas for 15 minutes; bounded scavenging visits, and a timed on-foot scout after blocked driving.
- Road cruise restored to up to 68 km/h when clear, speed capped by longer hazard lookahead, use service brake rather than repeated handbrake stops.
- Generated road buildings record real room bounds and entrance waypoints. Demo routes through the actual entrance before collecting; physical prompts reject indoor items from outside the room.
- RV starts in an open forecourt with its nose pointed toward the road. Existing loading and navigation tests retained; generated room entry metadata check added.

# Long Road v2.6.8 — Road safety and movable furniture

- Slower RV cruise speeds, forward clearance checks against scenery and vehicles, stopping-distance speed cap, bounded reverse attempts, alternate maneuvers and exit to scout when stuck.
- Demo raises its view toward the horizon during walking and recenters the cockpit camera.
- Road/forest traffic target reduced to two moving cars; city traffic preserved.
- Fourteen procedural furniture objects use the existing visible pickup/placement system. Furniture is movable, but appliance functions, interior wall mounting, and full living-compartment access are separate work.
- Prioritize bulky objects, group maintenance items and food on opposite sides of the cargo area, and retain stable stacking.
- Reference and parity backlog: NOMAD-DRIVE-FEATURES.md.

# Long Road v2.6.7 — Escape stalled navigation

- Explicit short-step recovery from inflated-clearance deadlocks, with true pedestrian-width path fallback and monotonic penetration reduction if a moving obstacle overlaps the character. No collision-push teleport.
- Bounded retries for blocked initial loot, loading positions, and driver's door approaches; alternate approach positions before leaving an inaccessible target. Lock scavenging target to avoid oscillating between nearest containers.
- Rebase cached navigation when the world origin shifts.
- New release regression starts within the planner's clearance margin and requires a successful escape and route around the parked vehicle without overlap. Existing navigation, pickup and placement tests retained.

# Long Road v2.6.6 — Physical pedestrian navigation

- Bounded A* routes with body-width clearance for world geometry and oriented vehicle footprints. Cache waypoints and replan for moving obstructions or stalled progress. Smooth only collision-free segments, with no diagonal corner cutting.
- Walk to the driver's side door rather than the vehicle center; try alternate interaction positions around pillars and furnishings before skipping inaccessible loot.
- Collision stops the demo at the last safe step instead of pushing it through obstacles; fix the vehicle collision broadphase for long RVs.
- Mandatory navigation regression walks from behind a parked car to the front and checks that the character went around it without overlapping geometry; existing pickup and placement gates retained.

# Long Road v2.6.5 — RV, packing, and liquid handling

- New procedural motorhome model with loading bay, bed, cabinetry and larger tank; demo starts in the RV.
- Ray and reach obstruction checks for physical pickup, finite approach timeouts, and front-side cabinet approach points.
- Cargo preview can aim at supported upper surfaces; packing prioritizes stable stacks and far floor corners; supports cannot be removed until upper items are removed.
- Batch up to three pickups before loading, with individual placement confirmations; retain opening demo pickup sequence.
- Finite persistent pump levels, timed fuel transfer into vehicles and timed can/bottle exchanges; dry or unusable sources are skipped. Transfers stop when moving away. Containers use full-unit exchanges, not yet arbitrary mixtures or fractional container contents.

# Long Road v2.6.4 — Visible autoplay loading loop

- Every demo opens with a real existing starter item beside the car: walk to it, aim and pick up, hold it, walk back, open the hatch, aim the green/white wireframe and confirm. No item creation or duplicate deposit.
- Regular scavenging prioritizes carrying each collected object back to the car, rather than waiting for five full slots.
- Pickup requires normal look input, a visible targeted item and USE; loading uses the existing gated placement path.
- Adds a full demo-controller loading regression to release CI, with physical pickup, look motion, visible placement preview and item conservation.

# Long Road v2.6.3 — Mouse-driven demo placement

- Autoplay steers the camera with normal look input and confirms via USE only after a stable, valid wireframe has rendered for at least 0.9 seconds and eight frames.
- Actual green/white mesh wireframe; red/white for invalid locations.
- Release gate runs a deterministic placement scene and checks look input, preview frames, single transfer and screenshot before publishing.

# Long Road v2.6.2 — Aimable vehicle placement

- Move a full-size 3D placement preview continuously with your view; green outline for valid positions and red for invalid ones.
- Rotate before confirming, cancel without losing the item, and use the exact selected cargo-floor position rather than a grid deposit.
- Mesh-derived size and rotation checks reject overlap and out-of-bounds cargo. Saved items retain local position and rotation while the vehicle moves and after loading.
- Autoplay now aims and displays the same placement preview before confirming, instead of depositing directly into a cargo slot.
- Existing five-slot hotbar and dead-vehicle recovery retained.

# Long Road v2.6.1 — Physical carry and demo recovery

- Five high-contrast carry slots remain visible in manual play and autoplay.
- Autoplay opens physical compartments, aims at individual objects and transfers one visible item at a time through the same pickup action as manual play.
- Placement is a two-step preview and confirm; placed items stay in the world or cargo.
- Demo checks battery, engine and fuel; exits disabled cars, seeks matching supplies, considers roadworthy alternatives and continues on foot instead of repeating ignition attempts.
- Retains existing worlds, crafting, combat, controls and procedural assets.

# v2.6.0 — Object-first survival

- Five selectable carry slots instead of a backpack screen. The selected item is held visibly in first person. Tap a slot or press 1–5; aim and USE to open or pick up; PLACE/G sets a physical item on a surface or in a reachable open cargo bay; USE ITEM/T consumes or applies it. Crafting and vehicle repair remain separate screens.
- Shelves and desks show real collectible meshes, and fridges, crates, lockers and toolboxes have opening panels. Loot is generated deterministically and individual collected stacks are recorded. No timed search UI for normal scavenging. Full hands refuse pickup rather than silently moving loot into storage.
- Vehicles have individually targeted cargo positions. Objects stay attached to the vehicle's local coordinates, not to the player. Opening another vehicle exposes its contents; switching cars no longer transfers the old trunk automatically. Home vehicle cargo positions, individual carry slots, selected hand, and placed world objects persist in saves; other vehicles' cargo is session-local. Cargo placement uses the aimed position on the cargo floor, with simple overlap rejection rather than auto-packing into a grid.
- Existing crafting, garden, construction, trading and vehicle maintenance are retained. The demo retains its automated scavenging path. Ammo and other stackable supplies can occupy one slot as a stack. This is local-space cargo placement, not unconstrained rigid-body simulation.
- Added five-slot atomic pickup/full-hands assertions to the existing rendered inspect smoke test.

# v2.5.0 — Hollow procedural vehicle cabins

- Rebuilt enclosed vehicle cabins with visible interiors, separate glass with reflected sky, actual door openings and hinged driver/passenger doors. Aim at a side door and tap USE to open or close it.
- CAM's default mode now provides a driver's-eye view on entry. Look around the cabin, see the seats, dashboard, gear lever and steering wheel, which follows steering input. All chase cameras remain available.
- Added hinged rear glass hatches to hatchbacks, wagons, SUVs, vans and jeeps, an opening cargo truck panel, and recessed pickup beds. Existing sedan/muscle lids and cargo inventory are retained.
- Release pipeline now requires software-rendered cockpit and open-door/hatch screenshots, mesh and camera assertions, and clean shader compilation before publishing. Screenshots are included with the release.
- All geometry is generated in code with shared meshes per vehicle model. No imported models or textures. Loose cargo still uses the shared inventory slots; not full rigid-body simulation. No feature removals intended.

# First-person hands-on scavenging (v2.4.0)

- Eye-level walking is the default; CAM cycles the original chase perspectives. Added walking CAM control and crosshair on Android.
- Searching shows individual procedural 3D loot stacks in reach; aim and Use to take one at a time. The original loot panel remains available through Item / Car Menu.
- Bag Place carries a visible procedural item in hand, previews its placement, rotates and places it. Successful item uses show a short hand/item movement.
- Sedans and muscle cars have a recessed rear cargo bay and animated deck lid. Pickups have accessible open-bed cargo. Approach the rear, Use to open/close cargo access, aim at a stack to retrieve one item, or carry a bag item and Use to deposit it. Other vehicles retain the existing car menu and trunk storage.
- Cargo is still the existing persistent home-car inventory; no new textures or external models. Existing crafting, farming, building, city, demo, repair, menus and other features remain.
- First-person driving interiors, fully articulated hand animations and true rigid-body loose cargo are not yet implemented.

## Android launch hotfix (v2.3.1)

- Initialize Android window and raylib before reading settings; use ordinary filesystem reads for settings, mods and trip saves instead of APK asset loading.
- Guard unavailable motion sensors and failed texture-worker creation; texture painting falls back to synchronous work when a worker cannot start.
- Log native startup stages and first rendered frame to Android logcat (`LongRoad`). Avoid duplicate content scans during launch.
- Includes the existing procedural building, 20 dresses, 20 hats, gardening and repair-part expansion from main. No gameplay features removed.
- Uses the existing release-signing configuration. A matching signing key is required for in-place updates.

## Original city and mobile controls

- Metro Grid now runs the procedural coastal city generator from the original fork. Explore its street graph, downtown, shops, neighborhoods, and waterfront. The rebuilt city uses a separate save slot from the former Metro map.
- New installations start on High graphics with both tilt controls off and Peaceful difficulty. Normal and Hard enable hostile encounters.
- The mobile Bag and Settings buttons are larger and labeled. Bag placement lets you aim, rotate, and put an individual 3D item on a surface. The item and rotation persist when saved.

## Autoplay and updates

- Launch **Autoplay Demo** and choose a world to watch the game travel, scavenge, manage supplies, craft, repair, and rest. End Demo returns to the title without changing saved trips.
- **Download APK Update** opens the official GitHub download from Android settings. Android handles installation.
- The v2.2.0 release established the release signing key; later builds must retain that key for in-place updates.
