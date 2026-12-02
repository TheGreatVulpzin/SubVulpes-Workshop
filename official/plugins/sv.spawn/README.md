# Spawn Selector

An official plugin of the Workshop. Made by murilopime (MIT license).

Players who join the World mode appear at a place that you choose. The default place is the car dealership.

## How it works

The World mode puts a new body at the world spawn point. The plugin API has no write for that point, so this plugin
waits for the spawn event and moves the new body with `teleport` at the same safe point. The clients see the old place
for one tick.

- Only the World mode spawn (team 7) moves. Bots are never moved.
- A random spread around the point keeps players who spawn together from standing inside each other.

## Settings

| Setting | Default | Meaning |
| --- | --- | --- |
| `x`, `y`, `z` | 485, 26, 655 | The point. `y` is the height. The ground of the city is near 25. |
| `spread` | 3 | Random distance around the point, 0 to 16 game units. 0 puts every player on the exact point. |
| `announce` | off | Writes each move to the server log. |

## Test

`tests/scenario.svtest` runs with the plugin test runner of the SDK (`tools/run_plugin_test.ps1`).

## Origin

A port of the "spawn at the dealership" memory patch of an older server manager to the public plugin API.

## License

MIT. See `LICENSE`.
