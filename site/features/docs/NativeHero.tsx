// a component's composited device captures, made by tests/native-features/scripts/docs-composite.ts.
export function NativeHero({ src, alt }: { src: string; alt: string }) {
  return (
    <div className="docs-native-hero">
      <img
        src={src}
        alt={alt}
        style={{ display: 'block', width: '100%', aspectRatio: '16 / 10' }}
      />
    </div>
  )
}
