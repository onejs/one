import type { BuildEnvironment, CompilerPlugin } from './types'

type Guard = 'server-only' | 'client-only' | 'native-only' | 'web-only'

function guardAllows(guard: Guard, environment: BuildEnvironment) {
  switch (guard) {
    case 'server-only':
      return environment.consumer === 'server'
    case 'client-only':
      return environment.consumer === 'client'
    case 'native-only':
      return environment.platform !== 'web'
    case 'web-only':
      return environment.platform === 'web'
  }
}

export function environmentGuard(options?: {
  disabled?: boolean
  disableGuards?: readonly Guard[]
}): CompilerPlugin {
  const prefix = 'one-env-guard:'
  return {
    name: 'one:environment-guard',
    resolve(specifier, importer, environment) {
      switch (specifier) {
        case 'server-only':
        case 'client-only':
        case 'native-only':
        case 'web-only':
          if (
            options?.disabled !== true &&
            !options?.disableGuards?.includes(specifier) &&
            !guardAllows(specifier, environment)
          )
            throw new Error(
              `${specifier} cannot be imported in the "${environment.name}" environment (imported by ${importer})`,
            )
          return { kind: 'virtual', id: `${prefix}${specifier}` }
      }
    },
    load: {
      filter: /^one-env-guard:(?:server-only|client-only|native-only|web-only)$/,
      run: () => ({ contents: 'export {}', loader: 'js' }),
    },
  }
}
