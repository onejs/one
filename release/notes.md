## What's changed

### Features

- Physics on Android, loaded on first use
- KTX2 textures on Android
- Skip models hidden behind others
- KTX2 textures in Scene.texture and Scene.glb
- Antialias 'taa' smooths edges and upscales
- Mesh LODs for Instances
- Mesh LODs picked by how large a model appears to each camera
- Scene.LightProbes, light bounced between surfaces inside a box of probes
- The scene's lights and shadows in kernels and effects
- Cameras that draw with one material, and render target formats
- Effects that change the scene's light before fog and transparents
- Compute kernels that run inside a camera's frame

### Fixes

- Keep drawing objects in the webgpu runtime group
- Keep an ended layer animation until the layer has its value
- Draw the rows a fast scroll reveals in the scroll's own turn
- A lost connection leaves the page as it stands #1612
- Wrap text again after the switch to small text data
- Keep a list's rows in view during a fast scroll
- Pointing at a link after a deploy leaves the page as it stands #1611
- Keep a stylesheet's images and fonts as files in native apps
- Ignore a frame's display time when android has none to give #1602 by @YevheniiKotyrlo
- Let a control inside a selectable iPhone row keep its own tap
- Tell a simulator the app's name and microphone text
- New bundles draw on published engines again
- Let scene effects draw on an engine that gives them a smaller frame
- Keep motion even while the display changes its rate #1602 by @YevheniiKotyrlo
- Give a checkbox or radio the page draws its role again #1608
- Say in the types which iOS version a SwiftUI setting needs #1609
- Compile a Swift package's linked sources
- Compile CSS motion events on windows

### Performance

- Lay out rows rendered between frames before the next frame
- Draw a scroll area with android's own views unless it holds an effect
- Keep the code of an app's next screens together too
- Compile static style() calls at build time, as on iPhone
- Link only the native parts a Mac app uses
- Keep the engine code a launch runs together
- Let text views read a font's own bytes
- Read a stylesheet's fonts in place from the app
- Load engine code with the one feature that calls it
- Keep the code a launch runs together in the library
- Load the runtime while android sets up the process
- Keep the frame thread attached to java
- Render new list rows between a scroll's frames
- Paint only what a scroll brings into view
- Tell a simulator which folder the dev server runs in
- Submit and present each frame off the main thread
- Answer a simulator without building the device engine first
- Send only changed views while a list with its own color scheme scrolls
- Repaint only the rows that changed while a list scrolls
- Ask the system for fonts instead of opening every one at launch

### Docs

- Install one and build apps on windows

### Contributors

- @YevheniiKotyrlo

**Full changelog**: https://github.com/onejs/one/compare/v3.22.0...v3.23.0
