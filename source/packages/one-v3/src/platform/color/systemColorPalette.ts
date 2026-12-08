import type { IOSBaseColor } from './ios.types'

export function systemColorPalette<Value>(
  value: (keyword: string, light: string, dark: string) => Value,
) {
  return {
    label: value('-apple-system-label', '#000', '#fff'),
    secondaryLabel: value(
      '-apple-system-secondary-label',
      'rgb(60 60 67 / 60%)',
      'rgb(235 235 245 / 60%)',
    ),
    tertiaryLabel: value(
      '-apple-system-tertiary-label',
      'rgb(60 60 67 / 29.8%)',
      'rgb(235 235 245 / 29.8%)',
    ),
    quaternaryLabel: value(
      '-apple-system-quaternary-label',
      'rgb(60 60 67 / 17.647%)',
      'rgb(235 235 245 / 15.686%)',
    ),
    placeholderText: value(
      '-apple-system-placeholder-text',
      'rgb(60 60 67 / 29.8%)',
      'rgb(235 235 245 / 29.8%)',
    ),
    separator: value(
      '-apple-system-separator',
      'rgb(60 60 67 / 12%)',
      'rgb(84 84 88 / 50%)',
    ),
    opaqueSeparator: value('-apple-system-opaque-separator', '#e7e7e8', '#2a2a2c'),
    systemBackground: value('-apple-system-background', '#fff', '#000'),
    secondarySystemBackground: value(
      '-apple-system-secondary-background',
      '#f2f2f7',
      '#1c1c1e',
    ),
    tertiarySystemBackground: value(
      '-apple-system-tertiary-background',
      '#fff',
      '#2c2c2e',
    ),
    systemGroupedBackground: value('-apple-system-grouped-background', '#f2f2f7', '#000'),
    secondarySystemGroupedBackground: value(
      '-apple-system-secondary-grouped-background',
      '#fff',
      '#1c1c1e',
    ),
    tertiarySystemGroupedBackground: value(
      '-apple-system-tertiary-grouped-background',
      '#f2f2f7',
      '#2c2c2e',
    ),
    systemFill: value(
      '-apple-system-fill',
      'rgb(120 120 128 / 20%)',
      'rgb(120 120 128 / 36%)',
    ),
    secondarySystemFill: value(
      '-apple-system-secondary-fill',
      'rgb(120 120 128 / 16%)',
      'rgb(120 120 128 / 32%)',
    ),
    tertiarySystemFill: value(
      '-apple-system-tertiary-fill',
      'rgb(118 118 128 / 12%)',
      'rgb(118 118 128 / 24%)',
    ),
    quaternarySystemFill: value(
      '-apple-system-quaternary-fill',
      'rgb(116 116 128 / 8%)',
      'rgb(118 118 128 / 18%)',
    ),
    link: value('-apple-system-link', '#007aff', '#0984ff'),
    darkText: value('-apple-system-dark-text', '#000', '#000'),
    lightText: value(
      '-apple-system-light-text',
      'rgb(255 255 255 / 60%)',
      'rgb(255 255 255 / 60%)',
    ),
    systemBlue: value('-apple-system-blue', '#08f', '#0091ff'),
    systemBrown: value('-apple-system-brown', '#ac7f5e', '#b78a66'),
    systemCyan: value('-apple-system-cyan', '#00c0e8', '#3cd3fe'),
    systemGray: value('-apple-system-gray', '#8e8e93', '#8e8e93'),
    systemGray2: value('-apple-system-gray-2', '#aeaeb2', '#636366'),
    systemGray3: value('-apple-system-gray-3', '#c7c7cc', '#48484a'),
    systemGray4: value('-apple-system-gray-4', '#d1d1d6', '#3a3a3c'),
    systemGray5: value('-apple-system-gray-5', '#e5e5ea', '#2c2c2e'),
    systemGray6: value('-apple-system-gray-6', '#f2f2f7', '#1c1c1e'),
    systemGreen: value('-apple-system-green', '#34c759', '#30d158'),
    systemIndigo: value('-apple-system-indigo', '#6155f5', '#6d7cff'),
    systemMint: value('-apple-system-mint', '#00c8b3', '#00dac3'),
    systemOrange: value('-apple-system-orange', '#ff8d28', '#ff9230'),
    systemPink: value('-apple-system-pink', '#ff2d55', '#ff375f'),
    systemPurple: value('-apple-system-purple', '#cb30e0', '#db34f2'),
    systemRed: value('-apple-system-red', '#ff383c', '#ff4245'),
    systemTeal: value('-apple-system-teal', '#00c3d0', '#00d2e0'),
    systemYellow: value('-apple-system-yellow', '#ffcc00', '#ffd600'),
  } satisfies Record<keyof IOSBaseColor, Value>
}

export function systemColorLightDark(light: string, dark: string) {
  return light === dark ? light : `light-dark(${light}, ${dark})`
}
