---
title: "one serve"
description: "Run a compiled One production web build locally or in production on Bun or Node."
---

`one serve` runs the server that `one build` wrote:

```bash
one build
one serve
```

It loads the server entry from `dist/` and prints the URL it listens on.

## Options

```bash
one serve [options]

--root <directory>    # project root (default: current directory)
--outdir <directory>  # build output directory (default: dist)
--port <number>       # port to listen on (0 to 65535; 0 picks an open port)
```

## Port and host resolution

The port is the first of:

1. `--port <number>`
2. `PORT`
3. `ONE_PORT`
4. `3000`

Set `HOST` to change the bind address (default `0.0.0.0`).

```bash
HOST=127.0.0.1 PORT=4000 one serve
```

## Running dist/server/serve.mjs directly

The default build writes a standalone server, `dist/server/serve.mjs`. A container or process manager can run it without the CLI:

```bash
bun dist/server/serve.mjs
# or
node dist/server/serve.mjs
```

A site with only `+ssg` and `+spa` routes, and no middleware or `+api.ts` endpoints, needs no server: run `one export` and upload `dist/static/` to any static host.
