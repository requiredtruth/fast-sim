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
