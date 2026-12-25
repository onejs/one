# Native imported files check

Run `tests/native-imported-files/run.sh` with Bun installed, after `bun install` in `source`.

A native build takes an imported file as the web build does. The check asks the bundler's pipeline for files of several kinds and holds that

- a file no loader and no plugin takes, such as `animation.riv` or `LICENSE`, ships as an asset;
- source, and a file a plugin of the app loads, never does;
- a virtual module, or a build without a plugin for assets, still stops on what nothing loads;
- an asset without an extension is packaged as `.bin`, as a file in `public/` is.
