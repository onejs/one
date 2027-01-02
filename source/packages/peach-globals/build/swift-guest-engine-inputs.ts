import { existsSync, readFileSync } from 'node:fs'
import { join } from 'node:path'

const STANDALONE_SOURCES = new Set([
  'core/services/helper_memory.cpp',
  'peach/frame/frame_driver_wasm.cpp',
  'peach/frame/shared_uikit_frame.cpp',
  'peach/image/video_frame_publication.cpp',
  'peach/ios_properties.cpp',
  'peach/pdf/pdf_abi_side.cpp',
  'peach/pdf/pdf_host.cpp',
])

// translation units that target non-guest platforms (host shaders / CoreText) and
// are never part of libPeachEngine.a.
const STRUCTURAL_NON_GUEST_SOURCES = new Set([
  'peach/composite/frame_program.cpp',
  'composite/glass_program.cpp',
  'text/core_text_inline.cpp',
])

// only these shell translation units are linked into the Swift guest engine
// (libPeachEngine.a). all other native/shell/*.cpp files belong solely to the
// simulator shell host (Home, switcher, chrome, status bar).
const GUEST_SHELL_SOURCES = new Set(['shell/frame_policy.cpp', 'shell/runtime_core.cpp'])

// shell headers included directly or transitively by guest engine sources.
// scripts/build/peach-guest-engine.ts checks every compiled object's .d file
// against isGuestEngineNativeInput so a new guest #include fails loudly.
const GUEST_SHELL_HEADERS = new Set([
  'shell/animation_timeline.h',
  'shell/app_content_readiness.h',
  'shell/capsule_morph.h',
  'shell/gesture_intent.h',
  'shell/gesture_regions.h',
  'shell/home_indicator.h',
  'shell/host_object.h',
  'shell/hosted_semantics.h',
  'shell/inspect_text.h',
  'shell/mirror_props.h',
  'shell/mirror_styles.h',
  'shell/paint_presentation_history.h',
  'shell/pull_down.h',
  'shell/scene_queries.h',
  'shell/scroll_drive_command.h',
  'shell/scroll_drive_packet.h',
  'shell/scroll_drives.h',
  'shell/shell_chrome_scene.h',
  'shell/status_bar.h',
  'shell/surface_programs.h',
  'shell/tag_programs.h',
  'shell/transition_lifecycle.h',
])

const normalizeRelPath = (file: string) => file.replaceAll('\\', '/')

function stripBalancedParens(expr: string): string {
  let trimmed = expr.trim()
  while (trimmed.startsWith('(') && trimmed.endsWith(')')) {
    let depth = 0
    let wrapsWhole = true
    for (let i = 0; i < trimmed.length; i++) {
      const ch = trimmed[i]
      if (ch === '(') depth++
      else if (ch === ')') {
        depth--
        if (depth === 0 && i < trimmed.length - 1) {
          wrapsWhole = false
          break
        }
      }
    }
    if (!wrapsWhole || depth !== 0) break
    trimmed = trimmed.slice(1, -1).trim()
  }
  return trimmed
}

function isFalseUnderPeachGuestDirective(directive: string): boolean {
  const trimmed = directive.trim()
  if (/^#\s*ifndef\s+PEACH_GUEST(?:\s|$)/.test(trimmed)) return true
  if (/^#\s*ifdef\s+(?:__EMSCRIPTEN__|PEACH_HOST_DIRECT_DISPATCH)(?:\s|$)/.test(trimmed))
    return true
  const ifMatch = /^#\s*if\s+(.+)$/.exec(trimmed)
  if (!ifMatch) return false
  const expr = ifMatch[1]!.trim()
  // fail closed on disjunctions or ternary expressions; only evaluate top-level && terms.
  if (expr.includes('||') || expr.includes('?') || expr.includes(':')) return false
  const terms: string[] = []
  let depth = 0
  let start = 0
  for (let i = 0; i < expr.length; i++) {
    const ch = expr[i]
    if (ch === '(') depth++
    else if (ch === ')') depth--
    else if (depth === 0 && ch === '&' && expr[i + 1] === '&') {
      terms.push(expr.slice(start, i))
      start = i + 2
      i++
    }
  }
  if (depth !== 0) return false
  terms.push(expr.slice(start))
  return terms.some((raw) => {
    const term = stripBalancedParens(raw)
    return (
      /^!defined\s*\(\s*PEACH_GUEST\s*\)$/.test(term) ||
      /^!defined\s+PEACH_GUEST$/.test(term) ||
      /^defined\s*\(\s*(?:__EMSCRIPTEN__|PEACH_HOST_DIRECT_DISPATCH)\s*\)$/.test(term) ||
      /^defined\s+(?:__EMSCRIPTEN__|PEACH_HOST_DIRECT_DISPATCH)$/.test(term)
    )
  })
}

function skipLeadingTrivia(src: string, start: number): number {
  let i = start
  while (i < src.length) {
    const ch = src[i]!
    if (ch === ' ' || ch === '\t' || ch === '\r' || ch === '\n' || ch === '\f') {
      i++
      continue
    }
    if (ch === '/' && src[i + 1] === '/') {
      i += 2
      while (i < src.length && src[i] !== '\n') i++
      continue
    }
    if (ch === '/' && src[i + 1] === '*') {
      const end = src.indexOf('*/', i + 2)
      if (end < 0) return -1
      i = end + 2
      continue
    }
    break
  }
  return i
}

// fail-closed check: returns true only when every non-comment token in `source`
// is enclosed in top-level preprocessor blocks that evaluate false under
// `-DPEACH_GUEST` (with `__EMSCRIPTEN__` and `PEACH_HOST_DIRECT_DISPATCH` unset).
export function isSourceGuardedOutForGuest(source: string): boolean {
  const firstToken = skipLeadingTrivia(source, 0)
  if (firstToken < 0) return false
  if (firstToken >= source.length) return true
  if (source[firstToken] !== '#') return false

  const src =
    source.includes('\\\n') || source.includes('\\\r\n')
      ? source.replace(/\\\r?\n/g, '')
      : source
  let depth = 0
  let atLineStart = true
  let i = 0
  while (i < src.length) {
    const ch = src[i]!
    if (ch === '\n') {
      atLineStart = true
      i++
      continue
    }
    if (ch === ' ' || ch === '\t' || ch === '\r' || ch === '\f') {
      i++
      continue
    }
    if (ch === '/' && src[i + 1] === '/') {
      i += 2
      while (i < src.length && src[i] !== '\n') i++
      continue
    }
    if (ch === '/' && src[i + 1] === '*') {
      const end = src.indexOf('*/', i + 2)
      if (end < 0) return false
      if (src.slice(i + 2, end).includes('\n')) atLineStart = false
      i = end + 2
      continue
    }
    if (atLineStart && ch === '#') {
      let lineEnd = src.indexOf('\n', i)
      if (lineEnd < 0) lineEnd = src.length
      let directive = ''
      let j = i
      while (j < lineEnd) {
        if (src[j] === '/' && src[j + 1] === '/') break
        if (src[j] === '/' && src[j + 1] === '*') {
          const end = src.indexOf('*/', j + 2)
          if (end < 0) return false
          j = end + 2
          if (j > lineEnd) {
            lineEnd = src.indexOf('\n', j)
            if (lineEnd < 0) lineEnd = src.length
          }
          directive += ' '
          continue
        }
        directive += src[j]!
        j++
      }
      const trimmed = directive.trim()
      if (/^#\s*(?:if|ifdef|ifndef)\b/.test(trimmed)) {
        if (depth === 0 && !isFalseUnderPeachGuestDirective(trimmed)) return false
        depth++
      } else if (/^#\s*(?:else|elif)\b/.test(trimmed)) {
        if (depth <= 1) return false
      } else if (/^#\s*endif\b/.test(trimmed)) {
        if (depth === 0) return false
        depth--
      } else if (depth === 0) {
        return false
      }
      i = lineEnd
      atLineStart = false
      continue
    }
    if (depth === 0) return false
    atLineStart = false
    if (ch === 'R' && src[i + 1] === '"') {
      const openParen = src.indexOf('(', i + 2)
      if (openParen < 0 || openParen - (i + 2) > 16) return false
      const delim = src.slice(i + 2, openParen)
      const closeSeq = `)${delim}"`
      const closeAt = src.indexOf(closeSeq, openParen + 1)
      if (closeAt < 0) return false
      i = closeAt + closeSeq.length
      continue
    }
    if (ch === '"' || ch === "'") {
      const quote = ch
      i++
      while (i < src.length && src[i] !== quote) {
        if (src[i] === '\\') i += 2
        else if (src[i] === '\n') break
        else i++
      }
      if (i < src.length && src[i] === quote) i++
      continue
    }
    i++
  }
  return depth === 0
}

function isDerivedExcludedTranslationUnit(
  normalized: string,
  nativeRoot?: string,
): boolean {
  if (!nativeRoot || !/\.(cpp|cc)$/.test(normalized)) return false
  const absPath = join(nativeRoot, normalized)
  if (!existsSync(absPath)) return false
  return isSourceGuardedOutForGuest(readFileSync(absPath, 'utf8'))
}

export function isStandaloneSource(file: string): boolean {
  return STANDALONE_SOURCES.has(normalizeRelPath(file))
}

export function isGuestEngineSource(file: string, nativeRoot?: string): boolean {
  const normalized = normalizeRelPath(file)
  if (
    STANDALONE_SOURCES.has(normalized) ||
    STRUCTURAL_NON_GUEST_SOURCES.has(normalized) ||
    normalized.startsWith('third_party/') ||
    normalized.startsWith('canvaskit/') ||
    (normalized.startsWith('peach/gif/') &&
      normalized !== 'peach/gif/archive-inflate.cpp')
  )
    return false
  if (normalized.startsWith('shell/')) return GUEST_SHELL_SOURCES.has(normalized)
  if (isDerivedExcludedTranslationUnit(normalized, nativeRoot)) return false
  return true
}

// whether a file under packages/peach-engine/native/ can affect libPeachEngine.a.
// derives host/browser-only C++ exclusions from actual PEACH_GUEST preprocessor guards
// so adding a guest symbol to any file immediately re-includes it in digest and build.
export function isGuestEngineNativeInput(file: string, nativeRoot?: string): boolean {
  const normalized = normalizeRelPath(file)
  if (normalized.startsWith('canvaskit/')) return false
  if (normalized.startsWith('shell/'))
    return GUEST_SHELL_SOURCES.has(normalized) || GUEST_SHELL_HEADERS.has(normalized)
  if (normalized.startsWith('third_party/'))
    return (
      normalized.startsWith('third_party/yoga/') ||
      normalized.startsWith('third_party/md4c/')
    )
  if (/\.(cpp|cc)$/.test(normalized)) return isGuestEngineSource(normalized, nativeRoot)
  return true
}
