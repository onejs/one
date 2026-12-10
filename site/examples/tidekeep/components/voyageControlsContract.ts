type Level = { id: string; title: string; subtitle: string }

export type VoyageControlsProps = {
  levels: readonly Level[]
  level: Level
  onSelect: (id: string) => void
  onStart: () => void
}
