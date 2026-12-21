# Stratagem field upgrades implementation plan

Replace opaque stratagem stat controls with individually editable field operations. Show the same fields and operations
in the upgrade stats view. Preserve existing settings, default effects, purchase behavior, and mission cleanup.

## Scope and invariants

- Cover every stratagem upgrade that changes a stat field, including upgrades that also change behavior.
- Keep behavior-only settings and effects, such as Railcannon follow-up timing, in their specialized implementation.
- Offer the equipment-style `set`, `percent`, and `cap` operations. Support additive edits where existing effects need
  them, such as Eagle uses and call-in time.
- Preserve player edits in existing `stratagem-upgrades.json` files. An untouched configuration must produce the same
  live values as before, including when another mod has changed the underlying values.
- Keep the implementation inside Spend My Resources. Do not require backend changes or a replacement loader DLL.

## 1. Define field edits and compatibility

1. Use the equipment edit model in `src/shop/shop.h` and `src/config/equipment_config.h` as the reference for field
   identity, operation, value, validation, and presentation. Extract shared code only where it is genuinely reusable.
2. Extend the stratagem field registry to resolve each exposed path to its actual target and native field. Equipment's
   existing registry covers weapon paths and cannot resolve all stratagem fields as-is.
3. Keep the existing effect keys readable. Derive a separate field edit for each affected native field from their
   effective values, including tier-level inherited defaults.
4. Add per-field overrides to `src/config/blueprints/stratagem-upgrades.json`. Resolve an explicit field override over
   its legacy-derived edit; an absent override inherits that edit. Do not apply both.
5. Update `src/config/upgrade_config.cpp` and `src/config/config_path.cpp` so seeding, merging, and validation retain
   compatible legacy settings and new overrides. Do not discard existing values as obsolete or reset a valid file.
6. Preserve behavior settings, sample prices, `null` inheritance, host-shared settings, and safe live reload. Check the
   compact shared configuration against `SMR_CONFIG_SHARE_BYTES` and avoid excessive by-value status copies.
7. Reject unknown fields, duplicate edits, invalid operations, and values outside the field's type and gameplay bounds.
   Surface errors through the existing configuration and log paths.

## 2. Map all stat-changing upgrades

Use the native fields and targets in `src/gameplay/stratagems.c` and `src/gameplay/destroyer.c` as the source of truth.
Show separate entries even when a legacy percentage controls several fields.

| Upgrade | Fields to expose |
| --- | --- |
| Sentry ammo | `WeaponMagazine.capacity`, or `WeaponHeat.capacity` for the laser sentry |
| Sentry and exosuit health | `Health.health` |
| Eagle extra use | `StratagemSettings.uses` |
| Eagle follow-up | `StratagemSettings.call_in_time`; keep follow-up behavior settings separate |
| Patriot bolt gun | `ProjectileWeapon.projectile`, `ProjectileWeapon.fire_rate[1]`, `WeaponMagazine.capacity` |
| Gatling fire rate | `Bombardment.shell_interval`, `Bombardment.shell_interval_random` |
| Gatling cooldown | `Bombardment.salvos`, `StratagemSettings.cooldown` |
| Gatling steady spread | `Bombardment.aim_step_min`, `aim_step_max`, `salvo_scatter`, `scatter` |
| Gatling targeting | `StratagemSettings.cooldown`; keep targeting behavior settings separate |
| Orbital Laser | `OrbitalAbility.duration`, `movement_speed`, `DamageInfo.standard_damage`, `durable_damage` |
| Jump Pack Elite | `Recharge.time`, `Jumppack.takeoff_forward_speed`, `launch_forward_ratio` |
| Jump Pack Assault | Every field planned by `PlanJumpPack`, including conditional `takeoff_speed_alternate_stance` |

Use clear paths that distinguish targets when fields share a name. The stats view must identify every field actually
planned, including conditional edits. It must not present behavior-only settings as native fields.

## 3. Apply and restore edits

1. Make checkout validation and mission application consume the same resolved edits shown in the UI. Retain the current
   target selection, field bounds, integer rounding, minimum salvo count, and projectile reference checks.
2. Preserve Jump Pack Elite and Assault stacking. Existing Elite percentages apply to the Assault base values when both
   are purchased; do not replace that calculation with equipment's different percentage-combination rule.
3. Define and test how explicit per-field operations combine across tiers. Preserve the legacy result when neither tier
   has an explicit field override, and reject conflicting combinations rather than silently choosing a value.
4. Preserve Eagle starting-use and extra-slot handling when resolving additive or other supported operations. Do not
   assume every configured edit increases uses by a fixed amount.
5. Preserve Gatling cooldown interactions with Destroyer upgrades, targeting behavior, availability checks, and
   follow-up hooks.
6. Keep application timing, rollback on failure, purchase retention, mission-end restoration, and cancellation behavior.
   Log invalid or unavailable fields and show the existing failure notification where appropriate.

## 4. Expose field edits in the UI

1. Update `src/shop/frontend/upgrade_settings.cpp` to list each resolved field and let players edit its operation and
   value independently. Show inherited values and reset controls as the equipment editor does.
2. Update `src/shop/frontend/stratagem_panel.cpp` so the stats toggle lists each field, operation, and effective
   configured value. Draw from the same resolved representation used for application.
3. Keep behavior descriptions and controls visible for mixed upgrades. For behavior-only upgrades, show their behavior
   details without inventing stat edits.
4. Update text in `src/text/` and keep navigation, localization patterns, loadout previews, and narrow layouts usable.
   Identify inherited or conditional edits and explain combined-tier effects where relevant.

## 5. Verify

- Extend `test/modded_content_test.cpp` for legacy migration, inherited defaults, independent overrides, invalid
  operations and values, saved-file preservation, and host-sharing size and round trips.
- Extend `test/shop_test.c` for field operations, old-versus-new values, Jump Pack tier combinations, mixed behavior
  upgrades, Eagle starting uses, Gatling and Destroyer interactions, rollback, and restoration.
- Extend `test/checkout_frontend_test.cpp` for field-by-field settings and stats views, including a behavior-only upgrade
  and a mixed upgrade. Check that displayed edits match applied edits.
- Run `powershell -NoProfile -File scripts\Build-Editor.ps1 -SpendMyResources -Test`.
- Run `python3 scripts\docs-lint\docs_lint.py check --warnings-as-errors` and
  `python3 scripts\lint\lint.py check --warnings-as-errors`. Do not raise baselines or add suppression markers.
- If an in-game session is available, check Rapid Recharge alone and with Assault Pack, plus a mixed behavior upgrade.
  Confirm the displayed fields, resulting behavior, and restoration after the mission.
