## What's changed

### Features

- Answer an app's fetch calls on the iOS simulator and Android #1797
- Package and update apps as MSIX #1784
- Throw typed errors with a class for each kind of failure #1795
- Trace scene lighting and reflections through geometry
- Hand apps live microphone audio with Audio.startMicrophone
- Add forward SSR, projected decals, detail normal maps, and Scene.motion primitives
- Upgrade PBR multi-scattering, bilateral GTAO with contacts, 5-mip bloom, DoF, and Mie fog
- Compose diffuse scattering and GGX lighting

### Fixes

- Send the right codes for calendar, reminders and attestation errors
- Match a heading or button once by its text on Android
- Size a sheet's content in headless iOS tests #1800
- Start sentences with a capital in text fields #1729
- Open pages that redirect on the iOS simulator #1798
- Run pages with menus and popovers in headless tests #1799 by @tanishqkancharla
- Build again after building into a folder of the project
- Preserve staged rows through temporary table rebuilds
- Scope recorded Swift package imports by platform
- Narrow error codes without declare fields, which React Native's compiler rejects
- Let migrations drop temporary tables and name a query replace
- Start no transition from a style that was never shown #1783
- Resolve movement at multisampled silhouettes
- Report lost Play connections as ConnectionError and keep native causes
- Separate sky misses from probe visibility moments
- Keep grazing reflections continuous and reject near misses
- Go back to the working version at once when an update throws at startup #1793
- Link the iOS document picker only for apps with a file input #1794
- Keep the GPU device alive until a shader effect's last read ends #1792
- Preserve guarded backfills and temporary child rows
- Keep the floor lit when a low camera looks up
- Keep grazing receivers clear of their own voxel shadows
- Retire textures after the compositor switches targets
- Write data camera values before emissive and color shading
- Keep probe and integer cameras working with projected decals
- Reclaim superseded dev SSR outputs between edits

### Performance

- Reuse impact generator code across feedback styles
- Compile apps a third faster on Linux and Windows PCs #1728 by @YevheniiKotyrlo
- Reproject stationary surfaces from depth
- Reuse reflection pipelines and release shader compiler data
- Halve index storage for meshes that fit
- Find a page's field labels in one walk #1796 by @YevheniiKotyrlo
- Save motion history in the last camera submission
- Keep downloaded images on disk and fetch six at a time by @YevheniiKotyrlo
- Group visible meshes without scanning every material pair
- Start iOS world draws before UIKit mounts overlays

### Docs

- Say which open options each test target takes #1797
- Live microphone audio
- Specify geometric normal orientation on back faces

### Contributors

- @tanishqkancharla
- @YevheniiKotyrlo

**Full changelog**: https://github.com/onejs/one/compare/v3.28.0...v3.29.0
