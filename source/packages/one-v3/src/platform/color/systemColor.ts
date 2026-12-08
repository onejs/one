import { systemColorLightDark, systemColorPalette } from './systemColorPalette'

export const systemColor = systemColorPalette((_, light, dark) =>
  systemColorLightDark(light, dark),
)
