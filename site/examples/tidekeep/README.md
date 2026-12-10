# Tidekeep

A 3D tower-defense game built with `one/game`. Place towers on the island and protect the lighthouse through each wave.

## Run locally

From the One repository, `cd site/examples/tidekeep`. Install [Bun](https://bun.sh/) and use a browser with WebGPU enabled. The example pins One 3.2.5.

```sh
curl -fsSL https://onestack.dev/install.sh | ONE_VERSION=3.2.5 sh
bun install --frozen-lockfile
bun run dev
```

Open the address printed by One. Pick a tide, choose **Light the lamp**, then select a tower and click a tile to place it. Use **Send the first wave** to start.

Run `bun run check` to check the source, `bun run build` to build the production server, or `bun run export` to write a static site to `dist/static/`.

The routes and HUD are in `app/` and `components/`. The world, tower and wave rules, and water shaders are in `game/`. You can also play from the [One examples page](https://onestack.dev/examples).
