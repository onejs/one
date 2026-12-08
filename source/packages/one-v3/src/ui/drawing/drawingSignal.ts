export type DrawingSignal =
  | { subscribe(listener: () => void): () => void }
  | {
      addListener(id: number, redraw: () => void): void
      removeListener(id: number): void
    }
