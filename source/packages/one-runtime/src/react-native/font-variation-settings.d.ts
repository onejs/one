declare module 'react-native/Libraries/StyleSheet/processFontVariationSettings' {
  export default function processFontVariationSettings(
    settings: string | Readonly<Record<string, number>>,
  ): string
}
