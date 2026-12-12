TODO:
Change strategem jammers:
- Increase range to 250
- Within 50 meters, we have the same jamming happening as vanilla "Strategems blocked"
- Within 250 meters, we have the same jamming happening as other scramblers "Strategem codes jumbled"
- Within 100 meters, we have a 20% chance that strategems do not trigger when thrown

# Test Stratagem Jammer Scramble

<!-- diataxis: how-to -->

Test in a solo Automaton mission with a Stratagem Jammer. The mod uses the native Illuminate Scrambler status within
250 m in 3D. It reduces the tower's normal hard-block radius to 1 cm rather than setting it to zero.

1. Copy this folder into `<installation>\mods` and enable it in HellForge.
2. Turn off Unbalance Pass or any other mod that changes the jammer radius for this test.
3. Approach an active jammer from outside 250 m. Near the outer edge, verify that the stratagem codes become scrambled.
4. Walk within 50 m. Verify that a scrambled code can still call in a stratagem. There is no random throw failure.
5. Walk back out past 250 m, then approach again and switch the jammer off at its terminal. In both cases the
   scrambling should clear when the one-second status expires.
6. If the codes stay normal inside 250 m, check `mod-jedsdead.jammer-scramble.log` in the session's logs. It reports
   whether the mod detected the jammer and whether the local Helldiver received the native status.
