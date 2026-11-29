# Nomad Drive reference and Fast-sim parity checklist
Research snapshot: 2026-11-29. Publicly documented gameplay, paraphrased. This is a working checklist, not a claim of complete source-level parity. Nomad Drive entered Early Access on Oct 27, 2026; features continue to change.

Sources:
- Official store: https://store.steampowered.com/app/2223980/Nomad_Drive/
- Developer updates and Phase 1 roadmap: https://steamcommunity.com/app/2223980/announcements/
- Community demo item database (reports 70 entries, demo build 26407484): https://hypegeiger.com/nomad-drive/items/
- Community repair/survival guides: https://nomad-drive.wiki/ and https://www.nomad--drive.wiki/en/guide/nomad-drive-guide
- Community guides may be incomplete or conflate planned and shipped content; verify each mechanic through gameplay before declaring exact parity.

## Core gameplay
- [x] Seeded procedural world and road exploration (Fast-sim existing).
- [x] Day/night, weather, hunger, thirst, energy, injury, illness and temperature (existing; balance differs).
- [x] Motorhome starter for autoplay, physical five-slot hotbar, object pickup, carry, rotation and confirmable wireframe placement (existing; interactions require further parity tests).
- [ ] Starting RV needs an accurate build-up from separate installed components: tires, motor, battery, coolant system, steering, handbrake and driver's seat.
- [ ] Full interior walking and movable furniture on floors, walls, counters and shelves; movable storage doors/drawers; support and collision must persist while driving.
- [x] RV cargo organization and supported stacking (basic; no universal rigid-body cargo simulation).
- [ ] Physical appliance interactions and installable electrical/water connections.
- [ ] Full liquid volumes/types per container, continuous source-to-destination pouring, hoses/nozzles, partial transfers, conservation and spill behavior.
- [x] Basic finite sources, fuel transfer over time, filling empty cans/bottles (partial).
- [ ] Vehicle restoration: separate clean, grind, polish and paint operations and surface condition.
- [ ] Vehicle pushing, towing, detachable components, various RV layouts and buses, trailers, motorcycles.
- [ ] Vehicle ignition diagnostics, physical controls, radiator thermal model and battery drain: compare with reference.
- [x] Farming, crops, watering, fishing, cooking and camping (existing simplified).
- [ ] Pot gardening, portable cooking equipment, coffee preparation, refrigeration and spoilage, ingredient-level recipes.
- [ ] Treasure hunting with detector/shovel, fully dug-up chests and locks.
- [ ] Discovery: desert and other climates, abandoned homes, fuel stations, radio sites, factories, towers and varied roadside locations.
- [ ] 1–4 player online co-op, session browser/hosting, voice, placed object sync and late join correctness; verify existing network features independently.
- [ ] Character customization, clothing, seating, sleeping and decorating; several Fast-sim features already exist, test details.
- [ ] Recovery assistance, safe rescues, saving persistent item locations and vehicle state.
- [ ] Steam-specific achievements/cloud/family sharing are platform features, not APK gameplay requirements.

## Item categories from community demo catalog
Food: apples, oranges, potatoes, tomatoes, melons, mushrooms, poultry, canned beans and soup.
Drinks: water, coffee, energy drinks, milk.
Seeds: apple, tomato, watermelon (add pot support and harvest).
Tools and restoration: compass, crowbar, light, grinder, metal detector, polisher, shovel, cleaning tool, tool rack, water jug, fuel can, coolant and revival equipment (verify current revival mechanics).
Kitchen: coffee machine and pot, cup, pan, stove; movable counter, refrigerator and cabinet.
Furniture and decoration: chairs, sofa, table, wall cabinet, shelf, pot, artificial plant, framed picture, seating, appliances.
Utility: solar panel, fuel nozzle, water pump, treasure chest. Source advertises 70 entries but the visible listing is partial; do not claim all 70 have been reproduced.
- [x] v2.6.8 adds 14 procedural movable furniture models: chair, table, sofa, bed, cabinet, fridge, stove, counter, shelf, toilet, coffee machine, pot, lamp, tool rack. These are objects, not yet fully functioning appliances. 
- [ ] Add distinct furniture variants, wall mount points, actual opening drawers, power/water networks, and stable interior furnishing.
- [ ] Audit all items against existing src/data.c and catalog.def, add missing original procedural equivalents (not copied proprietary assets).

## Developer roadmap, separate from confirmed gameplay
Official Oct 30 roadmap: additional locations and RV choices, towable vehicles/trailers, beds and sleeping bags, more furnishing and decals; later character appearance and clothes, coastal/lake regions and fishing; later recipes, additional loot and camping supplies, journal and motorcycles. Implement as enhancements but verify whether shipped in the reference before calling them parity.

## Fast-sim acceptance priorities
1. Realistic driving with minimal traffic, braking before hazards, finite recovery, clear forward gaze.
2. Real walk/aim/use interactions, no wall pickups, no stuck goals, no instant inventory transfers.
3. Organized RV cargo, reachable food and tools, stable supported stacking, furniture placement and appliance use.
4. Complete fluid and vehicle part simulation; persistent state and save/load.
5. Broader exploration and survival content, cooperative gameplay, automated tests and Android device playtests.
Never remove existing features without express permission. Keep the compressed procedural game below the established 100 MB cap.

## v2.6.10 implementation update
- Partial physical part assembly: four wheels, battery, engine, radiator. Actual sockets, carry/remove/refit, missing-part drivability and save state. Full opening hood, component condition carried with each object, and additional detachable accessories are still outstanding.
- Road recovery now chooses maneuvers while remaining aboard rather than repeatedly scouting and re-entering; road-distance regression added.

## v2.6.11 implementation update
- Demo performs initial cargo organization, repeated scavenging trips, faster clear-path jogging, and timed campfire cooking with actual recipe ingredients. Physical cookware, coffee preparation, refrigeration, and complete interior appliances are still pending.

## v2.6.12 implementation update
Expanded reference: https://indietome.com/games/nomad-drive/items/ (151 serialized configurations, not proof of spawnability; variants and base records counted separately). Existing equivalents plus 111 additional item definitions and two new cultivable crops. All new objects can be collected and placed using existing systems; only spray paint and existing-effect items have full gameplay behavior in this pass. New roof ladder/access and vehicle-local roof placement. Still outstanding: complete exact item-by-item functional parity, electrical appliances, towing, treasure locks, camera, all body-panel sockets and fully traversable living compartments.

## v2.6.13 implementation update
- Whole-stack placement, supported world stacking, wall-mountable decorations/cabinets and independent audible music controls. See [ITEM-CATALOG.md](ITEM-CATALOG.md) for full built-in item inventory and reference-record mapping; exact appliance/component functionality remains work in progress.

## v2.6.16
- Ranked collision-aware cargo placement clusters like items and favors furniture against the sides. Camera alignment, rendered preview and normal USE confirmation remain required; failed placement changes stance or retains the object in hand. Startup loose furniture can be relocated; periodic sorting and physical supply retrieval for repairs/consumption are implemented. Optional construction uses a crafted floor panel and real ground placement. Full walkable living compartment, comprehensive functional appliances and extended autonomous gameplay verification remain open.

## v2.6.17
- Parked RV rear-hatch entry/exit and bounded interior walking with physical cargo collisions. Demo plans a clear central aisle, prioritizes moving misplaced furniture and grouping supplies on sides and accessible upper surfaces. Faster retry and skip policy, frequent sorting after collection batches. Shelf-top support is available; individual lower shelf compartments and full electrical appliances are not yet simulated. Added entry/walk/exit regression.

## v2.6.18
- Deep-first interior placement with collision-tested standing positions, hatch targeting and bounded retry; startup test requires actual demo entry, interior movement and multiple physical placements. Multi-stage escape search remembers failed turns and checks travel progress. Chamfered furniture, detailed cabinet panels, rounded cushions and containers, wall trim and material variation are procedural. Full appliance and individual shelf-bin functionality remain open.

## v2.6.19
- Shorter stop cooldown, expanded discovery radius and scavenging budget, no whole-site veto, renewed cargo sorting, deliberate aimed hatch closing, slower obstacle-aware merging and revised failed-turn handling. Four procedural road arrangements and 16 furnishing color variants. Full reference parity and physical appliance functions remain unverified.

## v2.6.20
- Eight detailed procedural decoration mesh families, 10 additional original collectible variants, and correct planter/lamp variant meshes. Small decor uses non-furniture cargo grouping. Failed maneuvers are remembered at the starting pose; timed-out organization resumes the interrupted search. Full appliance functions and exact reference item parity remain pending.

## v2.6.21
- Four-way wall-facing furniture placement and stronger item grouping, physical food/drink shelf storage in an open-front RV refrigerator, eight shuffled original arrangements, rounded hand meshes and vehicle grille/bumpers. Added 6 reference-inspired definitions. No refrigeration, animated refrigerator door, or claim of complete 151-record functional parity yet.

## v2.6.22
- Move food already in the RV into available refrigerator shelf space; test wall-facing orientation and refrigerator bounds during the organization smoke test. Rounded side mirrors and procedural mesh mapping for additional furnishings.
- Reference audit: the public 151-record demo list includes duplicate configuration labels (paint and seed base/variants), vehicles, and non-spawnable or unverified records. Existing equivalents cover the published food, drink, seed, kitchen, furnishing, entertainment, tool and many vehicle-part categories. Remaining gaps include separate base-template records, exact vehicle variants and functioning sockets for detachable body panels, powered appliances, locking chests and full mechanical effects. Do not claim one-to-one gameplay parity from item definitions alone.
