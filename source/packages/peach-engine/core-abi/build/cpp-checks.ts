export type SanitizerMode = 'asan,ubsan' | 'tsan'

export function parseSanitize(value?: string): SanitizerMode | null {
  if (!value) return null
  const set = new Set(
    value
      .split(',')
      .map((part) => part.trim())
      .filter(Boolean),
  )
  if (set.size === 1 && set.has('tsan')) return 'tsan'
  if (set.size === 2 && set.has('asan') && set.has('ubsan')) return 'asan,ubsan'
  throw new Error(`unsupported --sanitize=${value} (expected asan,ubsan or tsan)`)
}

export function cppChecks(debug = false, compiler: 'clang' | 'gcc' = 'clang') {
  if (compiler === 'gcc') return ['-Werror=return-type']
  return [
    '-D_LIBCPP_HARDENING_MODE=_LIBCPP_HARDENING_MODE_' + (debug ? 'EXTENSIVE' : 'FAST'),
    '-ftrivial-auto-var-init=' + (debug ? 'pattern' : 'zero'),
    '-Werror=return-type',
    '-Werror=dangling',
    '-Wno-error=return-stack-address',
    '-Wthread-safety',
    ...(debug ? ['-DPEACH_CHECKED=1'] : []),
  ]
}

export function sanitizerCompileFlags(
  sanitize: SanitizerMode | null,
  {
    noRtti = false,
    fuzzCoverage = false,
  }: { noRtti?: boolean; fuzzCoverage?: boolean } = {},
): string[] {
  if (!sanitize) return []
  if (sanitize === 'tsan') return ['-fsanitize=thread', '-fno-omit-frame-pointer', '-g']
  return [
    '-fsanitize=address,undefined',
    ...(fuzzCoverage ? ['-fsanitize=fuzzer-no-link'] : []),
    ...(noRtti ? ['-fno-sanitize=vptr'] : []),
    '-fno-sanitize-recover=undefined',
    '-fno-omit-frame-pointer',
    '-fno-optimize-sibling-calls',
    '-g',
  ]
}

export function sanitizerLinkFlags(
  sanitize: SanitizerMode | null,
  { noRtti = false }: { noRtti?: boolean } = {},
): string[] {
  if (!sanitize) return []
  if (sanitize === 'tsan') return ['-fsanitize=thread']
  return ['-fsanitize=address,undefined', ...(noRtti ? ['-fno-sanitize=vptr'] : [])]
}
