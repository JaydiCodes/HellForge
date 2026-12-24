# JedsDead's Strategem Jammer Overhaul 1.1.0

Changes since [1.0.0](CHANGELOG-1.0.0.md).

## Added

- **Maximum hard-block radius.** Set how far the hard block reaches separately from the scramble range. It defaults to
  300 m and cannot exceed the base range. Each additional active tower still adds its extra range.
- **Pulse outward.** An optional mode grows the hard block from the minimum to the maximum each interval, then resets.
  It is off by default, which keeps the random pulses.

## Changed

- **Pulse interval.** The allowed range is now **1,000 to 10,000 ms**, up from 250 to 5,000 ms. The default stays at
  1,000 ms.
- **Saved settings.** Your settings carry over. The maximum hard-block radius starts at your base range, and an interval
  below 1,000 ms is raised to 1,000 ms.
