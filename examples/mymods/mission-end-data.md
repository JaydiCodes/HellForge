# Mission-end data

<!-- diataxis: reference -->

HellForge can collect mission outcomes, extraction, objectives, loot, combat statistics, and equipment. No single event
contains all of them. This reference applies to supported game build `25480438`.

The retained mission reports are solo. Multiplayer reporting and result sharing need in-game validation.

## Sources

| Source | Available information | Limits |
| --- | --- | --- |
| `HF_ON_MISSION_END` | Previous and next game states | No outcome, objectives, or statistics |
| Mission-end request | Success, extraction, objective IDs, badges, participants, loot, and mission context | Host report; a joiner may not receive its own |
| Mission-end telemetry | Outcome name and up to 16 objective instances | Separate from the end request; may arrive after the state changes |
| Score system | Combat totals and some per-source values | Must be read or recorded before teardown |
| SDK events | Kills, damage, stratagems, healing, spawns, and other changes | Must be accumulated during play; events can be dropped |
| Operation and mission-start requests | Operation seed, difficulty, planet, mission index, and participants | Must be correlated with the end report |
| Lobby records | Player and operation context, and possibly live mission state | Some fields are absent or synthetic; live state is not confirmed for solo |

The SDK event definitions are in [hellforge_mod.h](../../native/mod-sdk/hellforge_mod.h), and the backend request
handling is in [MissionService.cs](../../src/HellForge.LocalBackend/MissionService.cs).

## Mission-end request

The session captures request bodies under `<session>\backend\mission-bodies\`. The `Operation/Mission/end` request
contains these fields:

| Field | Meaning |
| --- | --- |
| `missionId` | Mission identifier returned by the start request |
| `operationId`, `missionIndex`, `type` | Operation, mission position, and raw mission type |
| `missionSuccess` | Whether the mission succeeded |
| `difficultyType`, `race` | Difficulty and enemy faction |
| `planetIndex`, `territoryIndex` | Planet and territory identifiers |
| `warSeasonId`, `warTime` | War identifier and war clock value |
| `campaignId`, `healthAtStartPlanet`, `campaignWonAtStart` | Campaign and planet state at the start |
| `isOperationOwner` | Whether the reporter owns the operation |
| `objectives[]` | Objective instances, each with `id` and `succeeded` |
| `badges[]` | Badge entries, each with `id32` and `amount` |
| `participants[]` | Player records described below |
| `heavyLootedItems[]` | Heavy-loot entries; their full shape is not established |

Each participant record contains:

| Field | Meaning |
| --- | --- |
| `platformAccountId` | Participant account identifier |
| `extracted` | Whether that participant extracted |
| `loadout[]` | Reported item IDs; not established as a complete loadout |
| `lootedItems[]` | Loot entries of `{mixId, amount}` |
| `progressedPackages[]` | Progression packages of `{id32, factor}` |

Keep repeated objective IDs as separate instances. `missionSuccess` and each participant's `extracted` value are
independent. `warTime` is not a verified mission duration.

The badge IDs are not fully decoded. A captured participant loadout contained the primary weapon ID twice, so it
cannot be assumed to list the complete equipped loadout.

## Example mission

One recorded mission produced these values:

| Value | Recorded result |
| --- | --- |
| Planet | Menkent, index `203`, biome `moor_arid` |
| Faction | Automatons, race `3` |
| Difficulty | `6` |
| Mission success / player extracted | `true` / `true` |
| Objectives | Four succeeded and two failed |
| Telemetry outcome | `partial` |
| Last valid timer sample | `1:48` remaining |
| SMR eligible kills | 105 team, 105 personal |
| SMR reward | 395 Req for kills and 180 Req for time; 575 Req added |

The `partial` telemetry outcome did not mean mission failure. SMR's eligible kills exclude unpriced or unidentified
enemies and need not equal the scoreboard count.

### Context and objectives

| Field | Value |
| --- | --- |
| `warSeasonId` / `warTime` | `801` / `89843150` |
| `campaignId` / `territoryIndex` | `51739` / `508` |
| `healthAtStartPlanet` / `campaignWonAtStart` | `1000000` / `false` |
| `operationId` / `isOperationOwner` | `2` / `true` |
| Operation seed / settings ID | `-172057006` / `2807074392` |
| Placement node / region | `23` / `-1` |
| Mission index / operation mission count | `1` / `3` |
| Mission `type` | `1`; its exact meaning is not established |

| Objective ID | Result |
| --- | --- |
| `0xFF976E5A` | Succeeded, three instances |
| `0xF1969B14` | Failed; radar station |
| `0xB34E46EA` | Succeeded |
| `0xC46443B2` | Failed |

The [radar station mapping](../../native/mod-loader/difficulty_missions.c) identifies `0xF1969B14`. The other objective
names are not verified.

The mission-start diagnostics recorded four small, two medium, one large, and zero stronghold active outpost records,
out of 25 records. This is not a count of outposts cleared.

### Equipment and badges

SMR's mission-start log recorded an R-63 Diligence (`0x8986A03E`), P/40-K Bolt Pistol (`0xC304AEBB`), and G-3 Smoke
(`0xAB8353BB`). It recorded ten stratagem types:

| Slot | Type | Name |
| ---: | ---: | --- |
| 1 | `124` | Reinforcement Beacon |
| 2 | `145` | SOS Beacon |
| 3 | `33` | Resupply |
| 4 | `128` | Upload Discovery |
| 5 | `118` | Orbital Precision Strike |
| 6 | `4` | Orbital Gatling Barrage |
| 7 | `30` | Eagle Strafing Run |
| 8 | `134` | LIFT-850 Jump Pack |
| 9 | `49` | Eagle Rearm |
| 10 | `42` | Dropoff Hellbomb |

The list includes mission abilities, so not every entry is a player-selected stratagem. The end report listed the
primary twice and reported progression package `0xF3D7617E` with factor `1`.

| Badge ID | Amount |
| --- | ---: |
| `0xF6EE3943` | 1 |
| `0x565F864C` | 15 |
| `0x5F1D8417` | 1 |
| `0x34FFE656` | 1 |
| `0x6833DD7A` | 1 |
| `0x60D87AD4` | 1 |
| `0xECD665AC` | 1 |

Their meanings are not established. The report contained no regular or heavy loot.

## Combat and scoreboard statistics

These statistics are not included in the captured mission-end JSON. The first four have SDK events for the local
player. [BuildScore](../../native/mod-sdk/hellforge_functions.h) documents several additional score fields.

| Statistic | Stat key | Score offset |
| --- | --- | --- |
| Projectiles fired | `0x565790DA` | Not documented |
| Projectiles hit | `0x897A5551` | Not documented |
| Credited kills | `0xD494C5CC` | `0x04` |
| Damage dealt | `0x5C7A2930` | `0x00` |
| Friendly-fire kills | `0x9D531956` | `0x08` |
| Melee kills | `0xC7680A1B` | `0x0C` |
| Friendly-fire damage | `0xB5800E01` | `0x10` |
| Stims used | `0xC8256789` | `0x28` |
| Reinforcements called | `0x4301B08A` | `0x30` |
| Damage received | `0xB7A3D195` | `0x34` |
| Revives received | `0x6C34CF41` | `0x38`, externally researched |
| Deaths received | `0x9D6C8635` | `0x3C`, externally researched |

The stat keys and last two offsets come from
[HD2Runtime's combat research](https://github.com/SkyeShade/HD2Runtime/blob/a8c53396eb345c9fd79dae36a6f8564e85b4173a/scripts/research_event_combat.py#L457-L464).
The last two fields are not declared in HellForge's SDK header and need in-game validation.

`HF_ON_STAT` polls the local player ten times per second. It reports the total, growth, unattributed growth, and up to
five sources with the largest increases. Its first sample establishes a baseline.

The game can attribute statistics to weapon, throwable, or stratagem payload types. Some payload types are shared or
unattributed. More than five sources can change between polls, so event source lists are not necessarily complete.

Projectile accuracy can be calculated as `hits / shots * 100`, but it is not confirmed to match the game's displayed
accuracy. Shotgun pellets count separately, and a knife hit may count as damage without a projectile hit.

`AddStat`, `StatsPlayerIndex`, `StatMapLookup`, and `BuildScore` offer routes to more data. Remote-player propagation,
reset behavior, and safe end-of-mission timing require validation.

## Events and live state

The [runtime event reference](../../docs/modding/runtime.md) describes the SDK events. A mod must retain anything it
needs after the mission's entities and state are destroyed.

| Event or state | Information available |
| --- | --- |
| Player spawn and down | Peer, player entity, local flag, and lifecycle transitions |
| Entity spawn | Entity and network IDs, resource type, and simulation authority |
| Kill | Victim and dealer entities, credited peer, damage kind, and element |
| Damage | Target, dealer and owner network IDs, credited peer, kind, element, position, and pre-armor amount |
| Stratagem | Stratagem type, thrower, and beacon position |
| Heal | Player, health gained, current health, and maximum health |
| Weapon change | Local avatar, held entity and resource, inventory selection, and previous values |
| Explosion | Type, position, source, owner, and credited peer |
| Bug-hole closure | Entity, resource, stage, ownership, and position |
| Movement state | Position and velocity can be sampled to estimate paths and distance |
| Outpost records | Count, active state, and size: 1 small, 2 medium, 3 large, 4 stronghold |

Damage kind values are:

| Value | Kind | Value | Kind |
| ---: | --- | ---: | --- |
| 0 | Projectile | 5 | Impact |
| 1 | Ricochet | 6 | Ability |
| 2 | Damage over time | 7 | Flat |
| 3 | Single-shot beam | 8 | Drowning |
| 4 | Explosion | 9 | Bleeding out |

These observations have limits:

- Damage events report pre-armor amounts, not actual health lost.
- A bug-hole event does not identify who closed it. A kill event does not necessarily identify the exact weapon.
- Healing is a net health increase between updates; simultaneous damage can mask it.
- The down event observes a lifecycle transition and is not proven to capture every death.
- The event queue holds 256 entries and can drop new events when full.
- Damage is observed on the machine applying it; stratagem activation occurs on the thrower's machine.
- Event sources depend on the reviewed game build and may be unavailable when its code does not match.

The game also has a `distance_traveled` statistic. Its mission reset behavior is not proven, and it has been observed
accumulating aboard the ship.

### Equipment and player identity

[PlayerHistory](../../native/mod-sdk/hellforge_globals.h) holds committed player loadouts by peer ID, including
weapons and stratagem types. SMR reads the local committed loadout at mission start or deployment. The briefing
picker uses a separate copy.

Player slot order can change as players leave, so records should be keyed by peer ID. Cache the needed values before
teardown. Player history also retains some loadouts for departed players.

The customization manager exposes applied armor and helmet passives and lists armor, helmet, and cape kits. Mapping
every selected kit or booster to a specific mission participant needs validation.

## Operation, mission type, and time

`Operation/Create` provides an `operations[]` list with operation settings, joint operation ID, type, ID, seed, race,
war, placement node, campaign, planet, difficulty, and mission entries. Each mission entry has `index`, `type`, and
`state`.

`Operation/Mission/Start` provides the planet, war, region, operation, mission index, territory, and participants. Its
reply supplies `missionId`. One observed `SetMaxRewards` request contained `maxRewards: 4`; its full meaning is
unverified.

Selected-mission telemetry contains difficulty, race, game mode, and objective names. The current loader limits that
telemetry to the first eight objectives. Mission-end telemetry retains up to 16 objective instances.

The selected-mission lobby seed includes a mission-type hash. A complete mapping from these sources to friendly
mission names is not established. See [mission selection](../../native/mod-loader/difficulty_missions.c) and
[MissionSeed.cs](../../src/HellForge.LocalBackend/Multiplayer/MissionSeed.cs).

The mission timer exposes seconds remaining, whether it expired or is paused, and the number of timers. SMR caches
the last valid in-mission sample. It is not necessarily the exact time of objective completion or mission end.

Elapsed duration can be tracked separately. Pause behavior, late joins, and time after countdown expiry need explicit
handling. `warTime` is the war clock, not a proven duration.

### Lobby and live records

Lobby records can contain player names, rank, experience, host status, member counts, planet, faction, difficulty,
operation progress, operation seed, and mission states. Some parser-required values are neutral defaults when absent
from the game's upload.

A possible live record contains `missionTime`, `playerPositions`, `objectiveStatusMask`, `outpostStatusMask`, and
`state`. It has not been observed from a solo host. These fields are leads, not confirmed mission-end data.

## Loot, pickups, and rewards

Reported regular loot uses `{mixId, amount}`. These IDs include loot and related currency wallets:

| Item | ID |
| --- | --- |
| Common samples | `0xEDF6EAF5` |
| Rare samples | `0xB1ED1C41` |
| Super samples | `0xDAC0E9DB` |
| Requisition | `0xD7150EEC` |
| Medals, held balance | `0x4C19589F` |
| Forge Credits, local wallet | `0x6C3C83C1` |

Another successful report contained six common and three rare samples. Reported loot is not necessarily everything
found during the mission or the amount ultimately credited. Extraction, backend rules, and caps matter.

Forge Credits are HellForge's local currency, not real Super Credits. They come from pickup activity, not the backend's
accepted mission-end loot list.

### Pickup activities

`Operation/Mission/Activity` includes `missionId`, `activityId32`, `objectId`, participants, and sometimes `gmiStr`.
The request does not directly give the payout amount. HellForge derives it from the pile and activity.

| Pickup | Activity ID | Possible HellForge payout |
| --- | --- | --- |
| Forge Credits | `0x7F8FCE26` | 10, 20, 50, or 100 |
| Medals | `0x0A2ECD4E` | 1, 2, or 5 |
| Requisition | `0x7549A744` | 50, 100, or 200 |

The activity response can contain each participant's item rewards. Pickup receipts prevent duplicate payouts for the
last 256 recorded mission and pile combinations.

### Local backend mission rewards

These are HellForge's local rules, not the live game's reward formulas:

| Difficulty | Base XP | Success Req | Success medals |
| ---: | ---: | ---: | ---: |
| 1 | 150 | 200 | 2 |
| 2 | 200 | 400 | 2 |
| 3 | 300 | 600 | 3 |
| 4 | 400 | 800 | 4 |
| 5 | 500 | 1,000 | 5 |
| 6 | 650 | 1,200 | 6 |
| 7 | 800 | 1,400 | 7 |
| 8 | 1,000 | 1,600 | 8 |
| 9 | 1,200 | 1,800 | 9 |
| 10 | 1,500 | 2,000 | 10 |
| 11 | 2,250 | 2,200 | 15 |

The backend adds 50 XP for each succeeded objective, up to 20. Failure halves base XP and gives no base Req or medals.
The [reward formulas](../../src/HellForge.LocalBackend/MissionService.cs) define the values.

For the example mission, the formula gives 850 XP, 1,200 Req, and six medals before caps and duplicate checks. Those
are calculated values, not an observed receipt. SMR's separately logged reward was 575 Req.

The backend remembers the last 64 paid mission IDs. A repeated ID in that set pays nothing. A report without an ID
does not get this protection.

The mission-end response contains experience, regular rewards, loot rewards, and progression package updates. Its
current `multipliers` and `badges` lists are empty, campaign victory is false, and impact fields are zero.

The backend can grant reported heavy loot, but its response list is empty because the expected response shape is not
fully known. Profile balances and SMR's wallet are separate; direct edits to the profile file during a session are
not authoritative.

## Outcome and co-op limitations

`HF_ON_MISSION_END` only reports that the game left mission state. Its `HfStateEvent` contains `from`, `to`, and
`info` with the event size, kind, and update counter. It does not prove success or extraction.

SMR's current telemetry handling classifies `abandoned`, `host_abandoned`, and `left` as abandoned, and `failed` as
failed. Other nonempty outcomes, including `disconnected`, become normal if no outcome was recorded. A missing
outcome also receives the normal reward. See [kill_rewards.c](SpendMyResources/src/gameplay/kill_rewards.c).

An inspected `left` session produced an operation-abandon request without a mission-end report. Not every exit can
be assumed to generate that report.

The backend documents that the host's report contains participants while a joined friend's backend may receive no
report. The SDK's mod channel could share results, but delivery requires both peers to remain in the lobby and needs
end-of-mission testing.

A mod may be able to read captured reports in an ordinary host session. File timing, partial writes, mission-ID
correlation, and access need validation. Windows sandbox sessions separate game logs from backend evidence, so access
to the report cannot be assumed there.

## SMR reward feasibility

| Planned reward or penalty | Finding |
| --- | --- |
| Mission success | Available from the host report; co-op delivery needs work |
| Require a participant to extract | Available per participant in the host report; co-op needs validation |
| Reward named mission types | Selection telemetry and mission-type hashes exist; requested names need reliable mappings |
| Reward an objective without requiring extraction | Objective success and extraction are separate fields; names and co-op handling need work |
| Reward extracted eggs, data, or other special items | Not proven; held-item events and heavy loot are leads |
| Reward operation stars | Not proven; the mission-rating function's arguments and relation to operation stars are unreviewed |
| Penalize deaths | The externally researched death statistic is promising; validate deaths and co-op |
| Penalize abandonment or failure | Telemetry provides signals; missing reports and disconnects need explicit rules |

These features may be possible in SMR without changing the backend or replacing the loader. Named mission rewards,
special extracted items, stars, and co-op settlement require further targeted validation.
