# Spend My Resources 1.0.0

Changes since 0.9.1 (December 5, 2026, 03:54 UTC+02:00).

## Added

- **One-mission stratagem upgrades at checkout.** Buy extra ammo or health for supported sentries, an extra Eagle use or
  a follow-up run, and a follow-up shot for the Orbital Railcannon Strike.
- **More stratagem choices.** Tune the Orbital Laser for damage, duration, or tracking. Trade fire rate or cooldown on
  the Orbital Gatling Barrage, reinforce supported exosuits, or fit a bolt gun to the Patriot.
- **Slugger ammunition upgrades.** Choose HE, AP, or HP rounds for one mission. HE keeps the 16-round magazine,
  lowers fire rate by 15%, and reduces starting and reserve ammo by 33% by default.
- **Optional co-op settings sharing.** Hosts can share saved prices, exchange rates, kill rewards, and upgrades.
  Guests get their own settings back when sharing ends or they leave. Wallets and local files are never shared.
- **Modded stratagems in the Extra Stratagem Slot.** Supported registered stratagems can fill the fifth slot without
  duplicating a native pick. Checkout stops without charging if HellForge refuses to load the required package.
- **Priced gear is easier to spot or avoid.** Priced stratagems get an amber border and Requisition badge in briefing.
  Use **Hide priced** to filter paid weapons and stratagems without changing ownership or your current selections.
- **Kill reward feedback.** The Requisition card groups kills and appears after a 3-second pause. If a card is
  still visible, the next update waits until it fades. The counter plays the game's menu click as it counts up.

## Changed

- Search settings by name, restore one setting or reset an entire file, and adjust the UI scale and font.
- All four checkout upgrade tabs now use the same button size.
- Set sample prices for individual upgrades. The Hellnaut upgrade now grants armor level 3 instead of 2.
- Expanded the default kill reward list.

## Fixed

- Support weapons and backpacks such as the MG-43 Machine Gun, Stalwart, and Guard Dogs now use their stratagem
  prices in briefing and checkout.

## For mod makers

- Other native mods can adjust the active Spend My Resources wallet and set exchange rates, item prices, and kill rewards
  through the new API.
- Centralized the mod's English text to make translation easier. This update does not ship additional languages.
