export class DOMRectReadOnly {
  constructor(
    readonly x = 0,
    readonly y = 0,
    readonly width = 0,
    readonly height = 0,
  ) {}

  static fromRect(
    rect: { x?: number; y?: number; width?: number; height?: number } = {},
  ) {
    return new this(rect.x, rect.y, rect.width, rect.height)
  }

  get top() {
    return Math.min(this.y, this.y + this.height)
  }

  get right() {
    return Math.max(this.x, this.x + this.width)
  }

  get bottom() {
    return Math.max(this.y, this.y + this.height)
  }

  get left() {
    return Math.min(this.x, this.x + this.width)
  }

  toJSON() {
    const { x, y, width, height, top, right, bottom, left } = this
    return { x, y, width, height, top, right, bottom, left }
  }
}

export interface DOMRect {
  x: number
  y: number
  width: number
  height: number
}
export class DOMRect extends DOMRectReadOnly {}
