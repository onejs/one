import { GPU, Scene } from 'one/game'
import { oceanShoal, oceanSurface, seabedCaustics } from './water'

const { prism, box, sphere, torus, plane, merge, place } = Scene.geometry
const beamLength = 19
const beamRadius = 3.1

export const palette = {
  stone: '#8d8a86',
  stoneDark: '#6d6b6a',
  sand: '#dbbf92',
  sandSide: '#b99266',
  grass: '#73934f',
  earth: '#916b4b',
  wood: '#8a5a35',
  red: '#d6463c',
  cream: '#f4ead8',
  brass: '#d8a63c',
  coral: '#f07a8a',
  seabed: '#8e8067',
  glow: '#ffd27a',
  eye: '#ffffff',
}

const column = (side: string, cap: string) =>
  prism({ sides: 6, radius: 0.98, height: 1, paint: side, cap })

const eyes = (y: number, z: number, x = 0.09, radius = 0.04) => [
  place(sphere({ radius, segments: 5, rings: 4, paint: palette.eye }), {
    position: [x, y, z],
  }),
  place(sphere({ radius, segments: 5, rings: 4, paint: palette.eye }), {
    position: [-x, y, z],
  }),
]

function seaGrid(segments: number, floor = false) {
  const grid = plane({ size: 56, segments, paint: floor ? palette.seabed : '#ffffff' })
  const { vertices } = grid
  const stretch = (p: number) =>
    p + Math.sign(p) * 202 * (Math.max(0, Math.abs(p) - 15) / 13) ** 3
  const axis = Array.from({ length: segments + 1 }, (_, i) => stretch(vertices[i * 9]))
  let i = 0
  for (const z of axis) {
    for (const x of axis) {
      vertices[i] = x
      vertices[i + 2] = z
      if (floor) {
        const coast =
          Math.max(Math.abs(z), Math.abs(x * 0.8660254) + Math.abs(z) * 0.5) - 9.8
        const slope = Math.max(0, coast)
        const contour = Math.sin(x * 1.21 + z * 0.31) * Math.cos(z * 1.17 - x * 0.45)
        vertices[i + 1] =
          -0.17 - Math.min(13, 0.21 * slope + 0.077 * slope ** 2) + 0.074 * contour
      }
      i += 9
    }
  }
  grid.radius = 327
  return grid
}

export const meshes = {
  grass: Scene.mesh(column(palette.earth, palette.grass)),
  sand: Scene.mesh(column(palette.sandSide, palette.sand)),
  reef: Scene.mesh(column(palette.stoneDark, palette.stone)),
  rock: Scene.mesh(
    merge(
      place(
        sphere({ radius: 0.32, segments: 6, rings: 4, paint: palette.stone, flat: true }),
        {
          position: [0.1, 0.12, -0.1],
          scale: [1, 0.7, 1],
        },
      ),
      place(
        sphere({
          radius: 0.2,
          segments: 6,
          rings: 4,
          paint: palette.stoneDark,
          flat: true,
        }),
        {
          position: [-0.22, 0.08, 0.15],
        },
      ),
    ),
  ),
  gate: Scene.mesh(
    merge(
      place(box({ size: [0.22, 1.5, 0.22], paint: palette.stoneDark }), {
        position: [-0.62, 0.75, 0],
      }),
      place(box({ size: [0.22, 1.5, 0.22], paint: palette.stoneDark }), {
        position: [0.62, 0.75, 0],
      }),
      place(box({ size: [1.5, 0.22, 0.3], paint: palette.stone }), {
        position: [0, 1.55, 0],
      }),
    ),
  ),
  portal: Scene.mesh(
    torus({ radius: 0.45, tube: 0.06, segments: 20, sides: 6, paint: '#9ff1ff' }),
  ),
  lighthouse: Scene.mesh(
    merge(
      ...Array.from({ length: 5 }, (_, i) =>
        place(
          prism({
            sides: 10,
            radius: 0.62 - i * 0.06,
            top: 0.62 - (i + 1) * 0.06,
            height: 0.5,
            paint: i % 2 ? palette.red : palette.cream,
            smooth: true,
          }),
          { position: [0, i * 0.5, 0] },
        ),
      ),
      place(prism({ sides: 10, radius: 0.5, height: 0.08, paint: palette.stoneDark }), {
        position: [0, 2.5, 0],
      }),
      place(prism({ sides: 8, radius: 0.42, top: 0, height: 0.4, paint: palette.red }), {
        position: [0, 3.0, 0],
      }),
      place(sphere({ radius: 0.08, segments: 8, rings: 6, paint: palette.brass }), {
        position: [0, 3.45, 0],
      }),
      place(box({ size: [0.62, 0.42, 0.5], paint: palette.cream }), {
        position: [0.55, 0.21, 0.42],
        rotation: [0, -0.5, 0],
      }),
      place(
        prism({
          sides: 4,
          radius: 0.5,
          top: 0,
          height: 0.32,
          paint: palette.red,
          angle: Math.PI / 4,
        }),
        {
          position: [0.55, 0.42, 0.42],
          rotation: [0, -0.5, 0],
          scale: [1, 1, 0.8],
        },
      ),
    ),
  ),
  lamp: Scene.mesh(
    prism({ sides: 8, radius: 0.28, height: 0.42, paint: palette.glow, smooth: true }),
  ),
  /** a cone lying along +z from its tip, so the beam turns with the entity's rotation */
  beam: Scene.mesh(
    place(
      prism({
        sides: 24,
        radius: beamRadius,
        top: 0,
        height: beamLength,
        paint: '#ffd98a',
        smooth: true,
      }),
      {
        position: [0, 0, beamLength],
        rotation: [-Math.PI / 2, 0, 0],
      },
    ),
  ),
  water: Scene.mesh(seaGrid(144)),
  floor: Scene.mesh(seaGrid(88, true)),
  bar: Scene.mesh(box({ size: [0.82, 0.125, 0.07] })),
  bolt: Scene.mesh(
    merge(
      place(box({ size: [0.105, 0.105, 0.78], paint: '#efa451' }), {
        position: [0, 0, -0.42],
      }),
      place(box({ size: [0.16, 0.16, 0.23], paint: '#fff3dc' }), {
        position: [0, 0, -0.11],
      }),
    ),
  ),
  rocket: Scene.mesh(
    merge(
      place(prism({ sides: 6, radius: 0.13, height: 0.48, paint: '#ec9a54' }), {
        position: [0, 0, -0.48],
        rotation: [Math.PI / 2, 0, 0],
      }),
      place(prism({ sides: 6, radius: 0.13, top: 0, height: 0.24, paint: '#fff5df' }), {
        rotation: [Math.PI / 2, 0, 0],
      }),
    ),
  ),
  streak: Scene.mesh(box({ size: [0.13, 0.13, 1] })),
  flash: Scene.mesh(sphere({ radius: 1, segments: 12, rings: 8 })),
  spark: Scene.mesh(box({ size: [0.1, 0.1, 0.1] })),
  ring: Scene.mesh(torus({ radius: 1, tube: 0.05, segments: 32, sides: 4 })),
}

/** tower bodies in towerKinds order, plus a head where the tower turns to aim */
export const towerMeshes: { base: number; head?: number }[] = [
  {
    base: Scene.mesh(
      merge(
        prism({ sides: 6, radius: 0.42, top: 0.34, height: 0.7, paint: palette.stone }),
        place(
          torus({
            radius: 0.36,
            tube: 0.05,
            segments: 12,
            sides: 6,
            paint: palette.wood,
          }),
          { position: [0, 0.45, 0] },
        ),
        place(
          prism({ sides: 6, radius: 0.3, top: 0, height: 0.22, paint: palette.wood }),
          { position: [0, 1.07, 0] },
        ),
      ),
    ),
    head: Scene.mesh(
      place(prism({ sides: 6, radius: 0.22, height: 0.32, paint: palette.glow }), {
        position: [0, -0.16, 0],
      }),
    ),
  },
  {
    base: Scene.mesh(
      merge(
        prism({ sides: 7, radius: 0.42, top: 0.36, height: 0.42, paint: palette.stone }),
        place(prism({ sides: 6, radius: 0.09, height: 0.36, paint: palette.wood }), {
          position: [0, 0.42, 0],
        }),
      ),
    ),
    head: Scene.mesh(
      merge(
        place(box({ size: [0.16, 0.14, 0.8], paint: palette.brass }), {
          position: [0, 0, 0.05],
        }),
        place(
          torus({
            radius: 0.42,
            tube: 0.035,
            segments: 16,
            sides: 5,
            paint: '#c46643',
          }),
          {
            position: [0, 0, 0.3],
            scale: [1, 1, 0.35],
          },
        ),
        place(
          prism({
            sides: 5,
            radius: 0.07,
            top: 0,
            height: 0.2,
            paint: palette.stoneDark,
          }),
          {
            position: [0, 0, 0.45],
            rotation: [Math.PI / 2, 0, 0],
          },
        ),
      ),
    ),
  },
  {
    base: Scene.mesh(
      merge(
        prism({
          sides: 6,
          radius: 0.6,
          top: 0.5,
          height: 0.18,
          paint: palette.stoneDark,
        }),
        ...Array.from({ length: 6 }, (_, i) => {
          const a = (i / 6) * Math.PI * 2
          const h = 0.4 + ((i * 37) % 5) * 0.08
          return place(
            merge(
              prism({
                sides: 5,
                radius: 0.1,
                top: 0.06,
                height: h,
                paint: palette.coral,
              }),
              place(
                sphere({ radius: 0.08, segments: 6, rings: 5, paint: palette.coral }),
                { position: [0, h, 0] },
              ),
            ),
            {
              position: [Math.cos(a) * 0.38, 0.1, Math.sin(a) * 0.38],
              rotation: [Math.sin(a) * 0.3, 0, -Math.cos(a) * 0.3],
            },
          )
        }),
      ),
    ),
  },
  {
    base: Scene.mesh(
      merge(
        place(box({ size: [0.12, 1.1, 0.12], paint: palette.wood }), {
          position: [-0.38, 0.55, 0],
        }),
        place(box({ size: [0.12, 1.1, 0.12], paint: palette.wood }), {
          position: [0.38, 0.55, 0],
        }),
        place(box({ size: [0.95, 0.12, 0.14], paint: palette.wood }), {
          position: [0, 1.1, 0],
        }),
      ),
    ),
    head: Scene.mesh(
      merge(
        place(
          prism({
            sides: 10,
            radius: 0.3,
            top: 0.12,
            height: 0.38,
            paint: palette.brass,
            smooth: true,
          }),
          {
            position: [0, -0.4, 0],
          },
        ),
        place(sphere({ radius: 0.06, segments: 6, rings: 5, paint: palette.stoneDark }), {
          position: [0, -0.42, 0],
        }),
      ),
    ),
  },
]

/** enemy bodies in enemyKinds order */
export const enemyMeshes: number[] = [
  Scene.mesh(
    merge(
      place(sphere({ radius: 0.28, segments: 10, rings: 7, paint: '#48b6cc' }), {
        position: [0, 0.22, 0],
        scale: [1.2, 0.6, 1],
      }),
      place(sphere({ radius: 0.11, segments: 6, rings: 5, paint: '#f87248' }), {
        position: [0.3, 0.2, 0.22],
      }),
      place(sphere({ radius: 0.11, segments: 6, rings: 5, paint: '#f87248' }), {
        position: [-0.3, 0.2, 0.22],
      }),
      ...eyes(0.34, 0.22),
      ...[-1, 1].flatMap((side) =>
        [0, 1, 2].map((i) =>
          place(box({ size: [0.22, 0.04, 0.04], paint: '#d0503f' }), {
            position: [side * 0.32, 0.1, -0.12 + i * 0.12],
            rotation: [0, 0, side * -0.5],
          }),
        ),
      ),
    ),
  ),
  Scene.mesh(
    merge(
      place(sphere({ radius: 0.2, segments: 10, rings: 8, paint: '#bff6ff' }), {
        position: [0, 0.9, 0],
      }),
      place(prism({ sides: 8, radius: 0.16, top: 0, height: 0.45, paint: '#bff6ff' }), {
        position: [0, 0.85, -0.05],
        rotation: [Math.PI, 0, 0],
      }),
      ...eyes(0.95, 0.17, 0.07, 0.035),
    ),
  ),
  Scene.mesh(
    merge(
      place(sphere({ radius: 0.3, segments: 10, rings: 8, paint: '#3f7d3a' }), {
        position: [0, 0.5, 0],
        scale: [1, 1.6, 1],
      }),
      ...Array.from({ length: 5 }, (_, i) => {
        const a = (i / 5) * Math.PI * 2
        return place(
          prism({ sides: 4, radius: 0.07, top: 0, height: 0.6, paint: '#5fa548' }),
          {
            position: [Math.cos(a) * 0.24, 0.6, Math.sin(a) * 0.24],
          },
        )
      }),
      ...eyes(0.72, 0.26, 0.1, 0.06),
    ),
  ),
  Scene.mesh(
    merge(
      ...Array.from({ length: 7 }, (_, i) =>
        place(
          sphere({ radius: 0.62 - i * 0.07, segments: 12, rings: 9, paint: '#305a8c' }),
          {
            position: [0, 0.5 + Math.sin(i * 0.9) * 0.2, -i * 0.55],
            scale: [1, 0.8, 1],
          },
        ),
      ),
      place(
        prism({ sides: 6, radius: 0.18, top: 0, height: 0.5, paint: palette.cream }),
        {
          position: [0.3, 0.8, 0.25],
          rotation: [0, 0, -0.5],
        },
      ),
      place(
        prism({ sides: 6, radius: 0.18, top: 0, height: 0.5, paint: palette.cream }),
        {
          position: [-0.3, 0.8, 0.25],
          rotation: [0, 0, 0.5],
        },
      ),
      ...eyes(0.75, 0.5, 0.25, 0.09),
    ),
  ),
]

const terrain = GPU.fn(
  [Scene.SurfaceInput],
  Scene.Surface,
)`(input: SurfaceInput) -> Surface {
  let p = input.world.xz;
  let vegetation =
    0.5 * sin(dot(p, vec2f(2.1, 1.4)) + sin(p.y * 2.1)) +
    0.3 * cos(dot(p, vec2f(-1.8, 3.2)) + 1.7 * sin(p.x * 1.3)) +
    0.2 * sin(dot(p, vec2f(3.92, -3.27)));
  let grain = sin(dot(p, vec2f(16.1, 8.3)) + 1.8 * sin(dot(p, vec2f(-9.5, 11.1))));
  let strata =
    sin(input.world.y * 19.0 + 1.8 * sin(p.x * 2.4 + p.y)) +
    0.35 * sin(input.world.y * 33.0 - p.x * 3.0 + p.y * 1.7);
  let upward = smoothstep(0.15, 0.85, input.normal.y);
  let cap = 1.0 + vegetation * 0.16 + grain * 0.029;
  let cliff = 0.91 + vegetation * 0.071 + strata * 0.069;
  let brightness = mix(cliff, cap, upward);
  return Surface(vec4f(input.color.rgb * brightness, input.color.a), input.normal, input.roughness, input.metalness, input.emissive, input.occlusion);
}`

const scatterBeam = GPU.fn(
  [GPU.vec4f, GPU.vec3f, GPU.vec3f, GPU.f32],
  GPU.vec4f,
)`(color: vec4f, entry: vec3f, ray: vec3f, time: f32) -> vec4f {
  let low = vec3f(-${beamRadius}, -${beamRadius}, 0.0);
  let high = vec3f(${beamRadius}, ${beamRadius}, ${beamLength}.0);
  let positive = ray >= vec3f(0.0);
  let reciprocal = select(vec3f(-1.0), vec3f(1.0), positive) / max(abs(ray), vec3f(0.0001));
  let exit = (select(low, high, positive) - entry) * reciprocal;
  let travel = clamp(min(exit.x, min(exit.y, exit.z)), 0.0, 16.0);
  let stepSize = travel / 12.0;
  var illumination = 0.0;
  var transmission = 1.0;
  for (var i = 0; i < 12; i++) {
    let p = entry + ray * (f32(i) + 0.5) * stepSize;
    let radius = max(0.025, p.z * ${beamRadius / beamLength});
    let silhouette = 1.0 - smoothstep(0.18, 1.0, dot(p.xy, p.xy) / (radius * radius));
    let distanceFade = smoothstep(0.02, 0.36, p.z) * (1.0 - smoothstep(9.0, ${beamLength}.0, p.z));
    let haze = 0.81 + 0.11 * sin(dot(p, vec3f(2.3, 3.4, 1.5)) + time * 0.74)
      + 0.08 * sin(dot(p, vec3f(-3.8, 2.7, 0.2)) - time * 1.24);
    let thickness = silhouette * distanceFade * haze * stepSize;
    illumination += transmission * thickness / (1.0 + 0.16 * p.z);
    transmission *= exp(-0.19 * thickness);
  }
  let phase = 0.88 / pow(1.12 + 0.68 * ray.z, 1.5);
  return vec4f(color.rgb * 2.8, min(0.90, illumination * color.a * phase));
}`

/** dust and spray hanging in the beam: soft dots drifting through the cone, in the beam's own space */
export const Mote = GPU.struct({
  position: GPU.vec3f,
  velocity: GPU.vec3f,
  size: GPU.f32,
  color: GPU.vec4f,
})

const moteHash = GPU.fn([GPU.u32], GPU.f32)`(seed: u32) -> f32 {
  var h = seed * 747796405u + 2891336453u;
  h = ((h >> ((h >> 28u) + 4u)) ^ h) * 277803737u;
  return f32((h >> 22u) ^ h) / 4294967295.0;
}`

export const spawnMote = GPU.fn(
  [GPU.u32, GPU.u32],
  Mote,
)`(index: u32, seed: u32) -> Mote {
  let along = 1.2 + 13.0 * pow(moteHash(seed), 0.8);
  let spread = along * ${beamRadius / beamLength} * sqrt(moteHash(seed + 1u)) * 0.95;
  let angle = moteHash(seed + 2u) * 6.2831853;
  let drift = vec3f(moteHash(seed + 3u) - 0.5, moteHash(seed + 4u) * 0.3 - 0.1, moteHash(seed + 5u) - 0.5) * 0.22;
  let size = 0.035 + 0.05 * moteHash(seed + 6u);
  return Mote(vec3f(cos(angle) * spread, sin(angle) * spread, along), drift, size, vec4f(1.0, 0.9, 0.7, 0.0));
}`.$uses({ moteHash, Mote })

export const stepMote = GPU.fn(
  [Mote, GPU.f32, GPU.f32],
  Mote,
)`(mote: Mote, dt: f32, age: f32) -> Mote {
  var next = mote;
  next.position = mote.position + mote.velocity * dt;
  // brightest mid-life and nearer the lamp
  next.color = vec4f(mote.color.rgb, sin(age * 3.14159) * (1.0 - mote.position.z / 16.0) * 0.9);
  return next;
}`.$uses({ Mote })

export const materials = {
  solid: Scene.standard,
  terrain: Scene.material({ surface: terrain }),
  water: Scene.materials.ocean({
    ocean: oceanShoal,
    liquid: oceanSurface,
  }),
  floor: Scene.material({ shading: 'unlit', surface: seabedCaustics }),
  beam: Scene.materials.volume({ alpha: 'add', volume: scatterBeam }),
  glow: Scene.material({ shading: 'unlit' }),
  mote: Scene.material({
    shading: 'unlit',
    alpha: 'add',
    surface: GPU.fn(
      [Scene.SurfaceInput],
      Scene.Surface,
    )`(input: SurfaceInput) -> Surface {
        let d = length(input.uv - vec2f(0.5)) * 2.0;
        let soft = 1.0 - smoothstep(0.0, 1.0, d);
        return Surface(vec4f(input.color.rgb * 2.2, input.color.a * soft * soft), input.normal, input.roughness, input.metalness, input.emissive, input.occlusion);
      }`,
  }),
  health: Scene.material({ shading: 'unlit' }),
  ring: Scene.material({ shading: 'unlit', alpha: 'add' }),
  flash: Scene.material({
    shading: 'unlit',
    alpha: 'add',
    surface: GPU.fn(
      [Scene.SurfaceInput],
      Scene.Surface,
    )`(input: SurfaceInput) -> Surface {
        let face = max(0.0, dot(input.normal, input.view));
        return Surface(vec4f(input.color.rgb * (1.0 + face), input.color.a * face * face), input.normal, input.roughness, input.metalness, input.emissive, input.occlusion);
      }`,
  }),
}
