import { useEffect, useState } from 'react'
import { rethrowNativeError } from '../nativeError'
import type { OneFonts } from '../specs/OneFonts.nitro'
import type { FontMap, Fonts as FontsApi, FontSource, UseFontsResult } from './types'

const fontListeners = new Set<() => void>()

export function observeNativeFontLoads(listener: () => void) {
  fontListeners.add(listener)
  return () => {
    fontListeners.delete(listener)
  }
}

export function createNativeFonts(
  getModule: () => Pick<OneFonts, 'load' | 'isLoaded'> | undefined,
  resolveFontUri: (name: string, source: FontSource) => string,
) {
  async function load(fonts: FontMap): Promise<void> {
    const module = getModule()
    if (!module) {
      throw new Error('fonts need a native build')
    }
    const entries = Object.entries(fonts).map(([name, source]) => ({
      name,
      uri: resolveFontUri(name, source),
    }))
    await Promise.all(
      entries.map(async ({ name, uri }) => {
        const loaded = module.isLoaded(name)
        await module.load(name, uri).catch(rethrowNativeError)
        if (!loaded) for (const listener of fontListeners) listener()
      }),
    )
  }

  function isLoaded(name: string): boolean {
    const module = getModule()
    if (!module) {
      return false
    }
    return module.isLoaded(name)
  }

  const Fonts: FontsApi = {
    load,
    isLoaded,
  }

  function useFonts(fonts: FontMap): UseFontsResult {
    // seeded from the platform so a map that is already usable never
    // flashes unloaded. the effect runs once on mount, like expo-font: a
    // literal map is a new object every render, so [fonts] would reload
    // forever.
    const [initialFonts] = useState(fonts)
    const [loaded, setLoaded] = useState(() => Object.keys(initialFonts).every(isLoaded))
    const [error, setError] = useState<Error | null>(null)

    useEffect(() => {
      if (loaded) {
        return
      }
      let cancelled = false
      load(initialFonts).then(
        () => {
          if (!cancelled) {
            setLoaded(true)
          }
        },
        (reason) => {
          if (!cancelled) {
            setError(reason instanceof Error ? reason : new Error(String(reason)))
          }
        },
      )
      return () => {
        cancelled = true
      }
    }, [initialFonts, loaded])

    return [loaded, error]
  }
  return { Fonts, useFonts }
}
