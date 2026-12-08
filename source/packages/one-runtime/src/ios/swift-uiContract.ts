// One's ColorValue props on its SwiftUI controls, processed as React Native's codegen does
export const swiftColorProps = new Set([
  'fill',
  'strokeBorder',
  'tint',
  'presentationBackground',
])

// controls whose single line of content sizes the host's width, as their Fabric shadow nodes do
export const intrinsicWidthControls = new Set([
  'OneNativeButton',
  'OneNativeText',
  'OneNativeLabel',
  'OneNativeImage',
])
