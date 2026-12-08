export interface ViewHandle {
  measure(
    callback: (
      x: number,
      y: number,
      width: number,
      height: number,
      pageX: number,
      pageY: number,
    ) => void,
  ): void
  measureInWindow(
    callback: (x: number, y: number, width: number, height: number) => void,
  ): void
  measureLayout(
    relativeToNativeNode: ViewHandle | HTMLElement,
    onSuccess: (left: number, top: number, width: number, height: number) => void,
    onFail?: () => void,
  ): void
  focus(): void
  blur(): void
}
