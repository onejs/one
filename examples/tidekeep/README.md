# Tidekeep

A 3D tower-defense game built with `one/game`. Every wave is a night. Creatures come out of the sea in the dark, and towers can only fight what the light touches, so you steer the lighthouse beam while they come. Build by day, keep the lamp lit for twelve nights, and watch the tide take the low ground.

## Run locally

Install [Bun](https://bun.sh/) and the One CLI, and use a browser with WebGPU enabled:

```sh
curl -fsSL https://onestack.dev/install.sh | sh
cd examples/tidekeep
bun install
bun run dev
```

Open the address printed by One. Pick a tide and choose **Light the lamp**. Select a tower and tap a tile to place it, then choose **Begin the first night**. By night, drag anywhere to turn the beam.

Run `bun run check` to check the source, `bun run build` to build the production server, or `bun run export` to write a static site to `dist/static/`.

The routes and HUD are in `app/` and `components/`. The world, the light, tower and wave rules, and water shaders are in `game/`. You can also play it on the [One examples page](https://onestack.dev/examples).
