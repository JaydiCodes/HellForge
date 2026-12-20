# Spend My Resources 1.1.2

Changes since [1.0.1](CHANGELOG-1.0.1.md).

## Added

- **Custom equipment upgrades.** In **Settings > Equipment Upgrades**, add Plus, Elite and Super options for primary and
  secondary weapons. Checkout offers upgrades for both equipped weapons, and tier prices are editable. The shipped
  Eruptor, Hyena and Slugger upgrades keep their values.
- **Import editor changes.** Import saved F8 editor changes for a base-game primary or secondary into an upgrade option.
  Edit its name, description, cost and imported values; reimporting replaces matching fields. Remove the weapon's
  F8/Local Stats changes before testing, or they override the upgrade. The **Guide** tab explains the steps. Some
  imported fields affect shared records and can change other weapons. Compatible modded weapon upgrades can be
  configured through JSON, but editor import does not support them.
- **Upgrade stacking.** Upgrades on the same weapon combine. Percent changes add up from the original value, caps use the
  lowest value, and a purchase that sets one field to two different values is cancelled before you are charged.
- **Price picker.** Add unlisted primaries, secondaries, throwables and stratagems, including registered items from other
  mods, in **Settings > Prices**. New entries start at zero Requisition; save the file to keep them.
- **Upgrade loadouts.** Browse upgrades and save loadouts per offline profile from **Upgrades** in the mod menu. Apply
  one at checkout, or choose a default. Use **X** to remove individual upgrades or clear them all on the purchase invoice
  without changing the saved loadout. Purchase is still manual.
- **Steady Spread.** A Plus upgrade for the Orbital Gatling Barrage stabilizes its aim and adjusts its spread. By default,
  both aim steps are 0, salvo scatter is 2, shell scatter is 10, and the upgrade costs 15 Common Samples. Its values and
  price are configurable.
- **Chaff Targeting prototype.** A Gatling Super upgrade targets the smallest registered enemies within 35 m of the
  beacon, then larger enemies. Aim moves between targets at 20 m/s; shots retain normal scatter. The cooldown increases
  by 20%, and normal aim resumes without a target. Radius, tracking speed, cooldown, and price are configurable;
  co-op is unverified.
- **Jump Pack upgrades.** Elite options trade 25% recharge time against forward flight tuning. The Super Assault Pack
  makes a short dash with a 3.5-second base recharge; Elite modifiers stack with it. Flight settings are configurable.
  Percentage overrides scale the new settings. Actual distance varies.

## Changed

- **Unified menu.** The exchange and settings now share one menu with a home page, opened with **F2** by default. Browse
  it during missions, but exchange currency and edit settings on the ship. Your old exchange shortcut
  remains the menu shortcut; the separate **F3** settings shortcut has been removed.
- **Currency exchange.** The exchange is now a centered menu page with clearer balances, currency names on hover, and a
  review of the rate and totals. Plain messages say why an exchange is not possible. It no longer appears in
  **Adjust panel positions**.
- **Settings.** A sidebar groups pages under General and Gameplay and marks pages with unsaved edits. Files with grouped
  settings have a group filter. Leaving with unsaved edits asks you to confirm.
- **Upgrade settings.** Destroyer, Helldiver and Stratagem upgrades use forms with a prices tab and an upgrades tab. Each
  stratagem upgrade option has its own cost and field values, and a blank field inherits the shared value. Eagle
  follow-ups can set their own flight distance and angle.
- **Equipment stats.** **Show Stats** lists each field's dotted path and configured value, percentage or cap, such as
  `damage.standard_damage: 750`.
- **Equipment settings migration.** Your `equipment-upgrades.json` is converted to the new format, keeping compatible
  edits. Anything removed is backed up and reported in game. Invalid files are backed up and replaced with the shipped
  defaults.
- **Upgrade icons.** Equipment and stratagem upgrade choices show their item's icon when available, with text as a
  fallback. Hover a tile for the upgrade's name.

## Fixed

- **Complex Operations compatibility.** SMR recognizes its supported briefing and player layouts, restoring wallet and
  checkout access and allowing Eagle and Railcannon follow-ups and fifth-slot checks. An unrecognized briefing layout
  pauses the shop rather than charging. Kill-reward splitting is not supported for teams larger than four.
- **Checkout totals.** Upgrade prices and invoice totals show wallet balances first. The invoice highlights shortages or
  an unavailable Requisition balance. The separate balance and warning at the top have been removed.
- Failed missions and returning to the ship during a mission now pay **20%** of kill rewards, rounded down, instead of the
  full amount, as abandoned missions already did. Other outcomes still pay in full.
- The mission summary highlights the Requisition reward. After a failed or abandoned mission it shows the reduced reward,
  your kill counts and the percentage paid, instead of the full breakdown.
- Reduced kill rewards no longer depend on the loader listing the mission-outcome function. If the hook cannot be
  installed, full kill rewards are paid and the issue is logged.
- The Helldiver Grenade Kit upgrade tile shows its icon instead of `GK`.
