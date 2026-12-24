<!-- diataxis: how-to -->
# Upgrade to reversible live stats

Replace the old mod folder before launching. The new DLL contains the balance pass and does not need an installed
`hellforge-stats.json`.

1. Close the game.
2. If you customized the old mod's `hellforge-stats.json`, back it up outside the HellForge installation.
3. Replace the old mod folder with the new one. Do not merge the folders or bring back the old stats file.
4. Keep `%LOCALAPPDATA%\hellforge-jedsdeads-unbalance-pass.json`. It stores your choices and key binding separately.

If the menu detects an old stats file, the loader may already have applied it. Remove it from the installed mod and
restart the game before using the balance controls.

## Configure the balance pass

Open the menu with **F2** by default and change balance settings on the Destroyer. Those settings stay active through
missions. Turning off a parent switch keeps the choices underneath it.

- Find projectile swaps under **Weapons**. The master, weapons and swaps switches must all be on for swaps to apply.
- Set **Knockdown mitigation** between 0% (normal knockdown) and 100% (no knockdown) for solo play.
  In co-op, the slider does not override the perk's balance-pass value or grant the free second passive.
- Check each entry's timing. Some changes require re-equipping or respawning; others take effect next mission.
