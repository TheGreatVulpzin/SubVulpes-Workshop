# Death Rules

An official plugin of the Workshop. Made by murilopime (MIT license).

Three rules for deaths, each one on or off: instant death, no respawn wait, and death messages.

## Instant death

In the game a body falls at health 0 or less, bleeds, and dies only below -4, about 20 seconds later. This plugin sets
the health of a fallen body to -5, so the game runs its normal death at the next simulation pass: the death tax, the
body that stays, and the death event with the last attacker.

- A body dies only when it is fallen on two plugin ticks in a row. An admin "immortal" command that puts the health back
  on each tick keeps working, whatever the order of the plugins.
- A body whose player has god mode is spared.
- `kill_health` moves the limit up, for example to 9 for the very weak bodies that look fallen.

## No respawn wait

After a death the game keeps the player in the dead body for about 15 seconds before the respawn menu. This plugin
writes the death timer (`human.despawn`) so the game releases the player on the next pass, with its normal death tax.
It waits until the body is at rest, so a body that still slides is not released into a second hit.
`human.despawn` exists from SubVulpes 0.3.0. On an older server the respawn wait stays.

## Death messages

One server message for each death: `KILLER killed VICTIM` when the game knows the attacker, or `VICTIM died`.
Deaths with no real player in them (a bot that kills a bot) give no message unless `bot_deaths` is on.

## Settings

| Setting | Default | Meaning |
| --- | --- | --- |
| `instant_death` | on | A fallen body dies at once. |
| `kill_health` | 0 | Instant death at this health or less (0 to 50). |
| `skip_respawn_wait` | on | A dead player can respawn at once. |
| `death_messages` | on | Who killed whom, or who died. |
| `bot_deaths` | off | Also announce deaths with no real player. |
| `log_kills` | off | Writes each instant death to the server log. |

The console command `deaths` writes the state and the counts to the log.

## Test

`tests/scenario.svtest` runs with the plugin test runner of the SDK (`tools/run_plugin_test.ps1`). The runner does not
run the simulation, so it checks the instant death and the settings. The messages and the respawn need the real server.

## Origin

A port of the "death messages and instant death" module of an older server manager to the public plugin API.

## License

MIT. See `LICENSE`.
