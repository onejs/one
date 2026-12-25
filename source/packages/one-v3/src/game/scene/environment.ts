import * as d from 'typegpu/data'
import { assetField, enumField, renderComponent } from '../world'

export const Skybox = renderComponent(
  { texture: assetField, intensity: d.f32, rotation: d.f32 },
  { intensity: 1, rotation: 0 },
  'Skybox',
)

export const Atmosphere = renderComponent(
  {
    rayleigh: d.vec3f,
    mie: d.f32,
    mieAnisotropy: d.f32,
    ozone: d.vec3f,
    groundAlbedo: d.vec3f,
    planetRadius: d.f32,
    height: d.f32,
  },
  {
    rayleigh: [5.8e-6, 13.5e-6, 33.1e-6],
    mie: 3.4e-6,
    mieAnisotropy: 0.76,
    ozone: [0.65e-6, 1.88e-6, 0.085e-6],
    groundAlbedo: [0.23, 0.24, 0.22],
    planetRadius: 6_371_000,
    height: 80_000,
  },
  'Atmosphere',
)

export const ReflectionProbe = renderComponent(
  {
    extent: d.vec3f,
    blend: d.f32,
    intensity: d.f32,
    size: d.u32,
    update: enumField('always', 'moved', 'once'),
    layers: d.u32,
    volumes: d.u32,
  },
  {
    extent: [4, 4, 4],
    blend: 1,
    intensity: 1,
    size: 128,
    update: 'once',
    layers: 0xffffffff,
    volumes: 0xffffffff,
  },
  'ReflectionProbe',
)

/** a box of probes that carries light bounced between the surfaces around them */
export const LightProbes = renderComponent(
  {
    counts: d.vec3f,
    extent: d.vec3f,
    blend: d.f32,
    intensity: d.f32,
    update: enumField('always', 'moved', 'once'),
    layers: d.u32,
  },
  {
    counts: [8, 4, 8],
    extent: [4, 4, 4],
    blend: 1,
    intensity: 1,
    update: 'moved',
    layers: 0xffffffff,
  },
  'LightProbes',
)
