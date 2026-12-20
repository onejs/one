export type AnimatedEndResult = { finished: boolean }
export type AnimatedEndCallback = (result: AnimatedEndResult) => void

export type CompositeAnimation = {
  start(callback?: AnimatedEndCallback, isLooping?: boolean): void
  stop(): void
  reset(): void
  _startNativeLoop?(iterations?: number, callback?: AnimatedEndCallback): void
  _isUsingNativeDriver?(): boolean
}

export function sequence(animations: readonly CompositeAnimation[]): CompositeAnimation {
  let current = 0
  return {
    start(callback, isLooping) {
      const complete: AnimatedEndCallback = (result) => {
        if (!result.finished) {
          callback?.(result)
          return
        }
        if (++current === animations.length) {
          current = 0
          callback?.(result)
          return
        }
        animations[current]?.start(complete, isLooping)
      }
      if (animations.length === 0) callback?.({ finished: true })
      else animations[current]?.start(complete, isLooping)
    },
    stop() {
      animations[current]?.stop()
    },
    reset() {
      for (let index = 0; index <= current && index < animations.length; index++)
        animations[index]?.reset()
      current = 0
    },
    _startNativeLoop() {
      throw new Error(
        'Loops run using the native driver cannot contain Animated.sequence animations',
      )
    },
    _isUsingNativeDriver: () => false,
  }
}

export function parallel(
  animations: readonly (CompositeAnimation | null)[],
  config?: { stopTogether?: boolean },
): CompositeAnimation {
  let completed = 0
  const ended = new Set<number>()
  const group: CompositeAnimation = {
    start(callback, isLooping) {
      if (completed === animations.length) {
        callback?.({ finished: true })
        return
      }
      if (completed === 0) ended.clear()
      animations.forEach((animation, index) => {
        const complete: AnimatedEndCallback = (result) => {
          if (ended.has(index)) return
          ended.add(index)
          if (++completed === animations.length) {
            completed = 0
            callback?.(result)
          } else if (!result.finished && config?.stopTogether !== false) group.stop()
        }
        if (animation) animation.start(complete, isLooping)
        else complete({ finished: true })
      })
    },
    stop() {
      animations.forEach((animation, index) => {
        if (!ended.has(index)) animation?.stop()
        ended.add(index)
      })
    },
    reset() {
      for (const animation of animations) animation?.reset()
      ended.clear()
      completed = 0
    },
    _startNativeLoop() {
      throw new Error(
        'Loops run using the native driver cannot contain Animated.parallel animations',
      )
    },
    _isUsingNativeDriver: () => false,
  }
  return group
}
