## v2.6.27 — Break reversing loops and parallelize builds

- Measure approach progress against the actual parking target, not increasing road mileage. Continue driving forward on a clear aligned path, allow slow forward turns, remember ineffective maneuvers, and bound failed parking attempts so the RV can choose another destination rather than repeat the same reverse/forward cycle.
- Build Linux, Windows, browser and Android concurrently; cache compatible desktop/web raylib libraries and the Emscripten SDK. Preserve all platform outputs, Android cold-launch checks, Linux regression gates, signing, combined size limits and release checksums.

## v2.6.26 — Drive to discoveries, then scavenge

- Persistent roadside parking target, entrance-aware for buildings; samples clear shoulder pull-offs with RV footprint, terrain and vehicle clearance checks.
- Maintain road speed until approaching the destination, progressively slow for the pull-off, use the existing obstacle/reverse planner, and exit only when nearly stationary.
- Limit routine rural foot collection to about 24 m around a working RV. Return, load and relocate the RV to another nearby cluster rather than make long repeated walks; disabled vehicle and urgent survival routines remain available.
- Added parking geometry and approach-speed regression to the existing recovery test; retained the 250 m travel regression and Android release gates.

## Roadside survival and RV recovery (v2.6.25)

- Vehicle/pedestrian collisions now inflict bounded injury, knockdown and fatigue on the player rather than instantly ending a trip. Repeated hits have a four-second grace period.
- No randomly spawned moving traffic on rural roads or in autoplay. Manual city traffic, parked vehicles, and hostile encounters remain.
- The demo RV carries a sleeping bag, enabling in-trip recovery inside the living area when a valid clear space remains. Recovery preserves the current seed, distance, cargo, and vehicle; the survivor wakes injured with enough basic needs to recover. A destroyed RV or removed bag invalidates the checkpoint. Demo sessions remain nonpersistent across app restarts.
- AI prioritizes bleeding, serious injuries, hydration and food ahead of furniture work, retains a medical supply slot, and takes shorter rests without sleeping through dehydration or while driving. It seeks RV shelter when tired.
- MPH speedometer and mile-based trip, next-stop, and best-distance displays. Internal simulation and saved distances remain metric for compatibility.
- Five new seeded enterable stop types: clinics, warehouses, cabins, rest areas, and transport depots. More shoulder encounters (breakdowns, scattered cargo, abandoned camp, two-car wreck, repair cache) and additional varied loose item types. Existing stops and content remain.
- Added CI regression for high-speed impact survival, low-health impact survival, and RV checkpoint preserving cargo and progress. Existing Android cold-launch and build gates remain.

- The starter pickup demonstration no longer drops the only food, water, or medical supply. The physical cargo-loading regression uses a toolkit and still requires exactly one real pickup and placement. Recovery does not drop any held items or restart starter sorting.

- Dense roadside loot no longer causes immediate repeated optional stops: on rural highways the demo travels at least 300 m between optional scavenging stops; urgent water, food, injury, fuel and repair needs still override the spacing. Driving regression retains its original 250 m target and now logs the reason and survival state at each exit.
