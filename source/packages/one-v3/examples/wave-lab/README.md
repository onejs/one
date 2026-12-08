# Wave Lab

A One v3 Swift route runs a Metal shader over a scrollable native form. Drag **Strength** to bend the track and the surrounding controls. Switch to **Fog** or **Both**, then scroll the colored cards behind the fixed glass bar. **Save preset** shows the name, palette and strength.

From the repository root, generate the routes and open the project in Xcode.

```sh
demo=packages/one-v3/examples/wave-lab
bun run one generate --root "$demo/native"
xcodegen generate --spec "$demo/project.yml"
open "$demo/WaveLab.xcodeproj"
```

Run the WaveLab scheme on an iPhone simulator or My Mac. For a physical iPhone, select your development team in Signing & Capabilities.

The shader in `native/Graphics/Wave.metal` samples the app's hosted view on the display clock. The live view handles input and accessibility. On iOS, the shader bends the resting thumb and the track. UIKit presents the raised glass lens separately during a drag.
