# JedsDead's UnBalance Pass 1.1.6

Changes since [1.0.5](CHANGELOG-1.0.5.md).

**Upgrading:** replace the old mod folder instead of merging into it. See [UPGRADE.md](UPGRADE.md).

## Menu

- **No restart needed.** Turning sections and individual changes on or off now applies while the game runs. Some changes
  still need re-equipping, respawning, calling in again or starting another mission. Hover an entry to see which.
- **Destroyer only.** Balance settings can be changed only aboard the Destroyer, and stay active during missions.
- **Search.** Find a section or change by name.
- **Clearer results.** The menu says when a change is saved, waiting or refused. A change that cannot be applied or saved
  is rolled back, and the menu reports any value it could not restore.
- **Blunt-Force Mitigation.** Turning the perk off also removes the extra passive that the mod grants.

## Stratagems

| Stratagem | Setting | Before | After |
|---|---|---:|---:|
| Orbital EMS Strike | Salvos | 4 | 3 |
| Orbital EMS Strike | Shells per salvo | 4 | 3 |
| Orbital EMS Strike | Cooldown | 75 s | 100 s |
| Orbital Gas Strike | Salvos | 4 | 3 |
| Orbital Gas Strike | Shells per salvo | 4 | 3 |
| Orbital Gas Strike | Cooldown | 75 s | 100 s |

## Fixed

- **Gatling Sentry and Machine Gun Sentry:** the projectile swap now covers all five rounds of the magazine pattern,
  tracer included.

## Installation

- The balance pass is now built into the mod's DLL, so `hellforge-stats.json` is no longer installed. If an old copy is
  still in the mod folder, the balance controls stay disabled until you remove it and restart.
- Your saved choices and menu key carry over.
