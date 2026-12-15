export type TowerKind = 'lantern' | 'harpoon' | 'coral' | 'bell'
export type EnemyKind = 'crab' | 'wisp' | 'lurker' | 'leviathan'

export type TowerSpec = {
  name: string
  cost: number
  range: number
  damage: number
  cooldown: number
  slow?: number
  splash?: number
  blast?: number
  blocks?: boolean
  blurb: string
}

export const towers: Record<TowerKind, TowerSpec> = {
  lantern: {
    name: 'Lantern',
    cost: 40,
    range: 2.6,
    damage: 4,
    cooldown: 0.25,
    slow: 0.45,
    blurb: 'A pool of warm light that reveals and slows what walks in it.',
  },
  harpoon: {
    name: 'Harpoon',
    cost: 55,
    range: 4.1,
    damage: 48,
    cooldown: 1.45,
    blast: 2.85,
    blurb: 'Fires a rocket at whatever the light reveals.',
  },
  coral: {
    name: 'Coral Wall',
    cost: 12,
    range: 0,
    damage: 0,
    cooldown: 0,
    blocks: true,
    blurb: 'Living reef. Walkers must go around it.',
  },
  bell: {
    name: 'Storm Bell',
    cost: 85,
    range: 2.8,
    damage: 27,
    cooldown: 1.95,
    splash: 2.8,
    blurb: 'Rings a shockwave that finds foes even in the dark.',
  },
}

export type EnemySpec = {
  name: string
  hp: number
  speed: number
  armor: number
  reward: number
  flies?: boolean
  leak: number
}

export const enemies: Record<EnemyKind, EnemySpec> = {
  crab: { name: 'Brine Crab', hp: 20, speed: 0.92, armor: 2, reward: 1, leak: 1 },
  wisp: {
    name: 'Fog Wisp',
    hp: 15,
    speed: 1.32,
    armor: 0,
    reward: 1,
    flies: true,
    leak: 1,
  },
  lurker: { name: 'Kelp Lurker', hp: 142, speed: 0.62, armor: 8, reward: 9, leak: 3 },
  leviathan: {
    name: 'Tide Leviathan',
    hp: 1200,
    speed: 0.35,
    armor: 14,
    reward: 200,
    leak: 20,
  },
}

export const upgradeCost = (kind: TowerKind, level: number) =>
  Math.round(towers[kind].cost * (0.7 + level * 0.5))

/** coins the island earns when dawn ends a wave */
export const clearReward = (wave: number) => 20 + wave * 6

export const levelScale = (level: number) => 1 + (level - 1) * 0.55

type Group = {
  kind: EnemyKind
  count: number
  every: number
  pack: number
  delay?: number
}

const wave = (...groups: Group[]) => groups

export const waves: Group[][] = [
  wave({ kind: 'crab', count: 150, every: 1.65, pack: 30 }),
  wave(
    { kind: 'crab', count: 162, every: 1.6, pack: 27 },
    { kind: 'wisp', count: 36, every: 1.7, pack: 12, delay: 4 },
  ),
  wave({ kind: 'wisp', count: 240, every: 1.4, pack: 30 }),
  wave(
    { kind: 'crab', count: 240, every: 1.45, pack: 30 },
    { kind: 'lurker', count: 12, every: 2.7, pack: 3, delay: 4 },
  ),
  wave(
    { kind: 'lurker', count: 18, every: 2.3, pack: 3 },
    { kind: 'wisp', count: 255, every: 1.2, pack: 30, delay: 3 },
  ),
  wave(
    { kind: 'crab', count: 240, every: 1.45, pack: 30 },
    { kind: 'wisp', count: 108, every: 1.4, pack: 27, delay: 4 },
  ),
  wave(
    { kind: 'lurker', count: 30, every: 1.9, pack: 6 },
    { kind: 'crab', count: 336, every: 1.3, pack: 42, delay: 2 },
  ),
  wave({ kind: 'wisp', count: 378, every: 1.27, pack: 42 }),
  wave(
    { kind: 'lurker', count: 30, every: 1.6, pack: 6 },
    { kind: 'wisp', count: 352, every: 1.3, pack: 42, delay: 4 },
  ),
  wave(
    { kind: 'crab', count: 360, every: 1.35, pack: 45 },
    { kind: 'lurker', count: 36, every: 1.3, pack: 6, delay: 3 },
  ),
  wave(
    { kind: 'wisp', count: 396, every: 1.25, pack: 45 },
    { kind: 'lurker', count: 39, every: 1.27, pack: 6, delay: 2 },
  ),
  wave(
    { kind: 'leviathan', count: 1, every: 1, pack: 1 },
    { kind: 'crab', count: 480, every: 1.3, pack: 48, delay: 2 },
  ),
]

export const waveHp = (index: number) => 1 + index * 0.115
