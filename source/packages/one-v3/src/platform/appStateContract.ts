export type ApplicationState =
  | 'active'
  | 'background'
  | 'inactive'
  | 'unknown'
  | 'extension'

export type AppStateService = {
  current(): ApplicationState | null
  get(): Promise<ApplicationState | null>
  subscribe(listener: (state: ApplicationState) => void): () => void
}
