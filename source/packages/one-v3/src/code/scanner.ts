import type { CodeHighlighter, CodeLine, CodeScope } from './types'

const kHash = 1 << 0
const kSlash = 1 << 1
const kDash = 1 << 2
const kTick = 1 << 3
const kJs = 1 << 4
const kJsx = 1 << 5
const kJson = 1 << 6
const kCss = 1 << 7
const kMarkup = 1 << 8
const kConfig = 1 << 9
const kDiff = 1 << 10
const kMd = 1 << 11
const kSql = 1 << 12
const kTriple = 1 << 13
const kRust = 1 << 14
const kGraphQL = 1 << 15
const kObjC = 1 << 16
const kBlock = 1 << 17

const SPECS: readonly (readonly [string, number])[] = [
  ['ts typescript mts cts', kSlash | kTick | kJs],
  ['tsx js jsx javascript mjs cjs', kSlash | kTick | kJs | kJsx],
  ['swift kt kts kotlin java', kSlash | kTriple],
  ['rs rust', kSlash | kRust],
  ['c h cpp c++ cc cxx hpp hxx', kSlash],
  ['m mm objc objective-c objectivec', kSlash | kObjC],
  ['go golang', kSlash | kTick],
  ['zig', kSlash],
  ['py python', kHash | kTriple],
  ['rb ruby', kHash],
  ['graphql gql', kHash | kGraphQL | kTriple],
  ['sh bash zsh shell shellscript shellsession', kHash | kTick],
  ['json jsonc json5', kSlash | kJson],
  ['css', kBlock | kCss],
  ['scss sass less', kSlash | kCss],
  ['html xml svg markup', kMarkup],
  ['sql sqlite postgres postgresql', kDash | kSql],
  ['yaml yml toml', kHash | kConfig],
  ['diff patch', kDiff],
  ['md markdown mdx', kMd],
]

const LANGUAGES = new Map<string, number>(
  SPECS.flatMap(([names, flags]) =>
    names.split(' ').map((name): [string, number] => [name, flags]),
  ),
)
const KEYWORDS = new Set(
  'None and as async await break case catch class const continue create data def default defer delete do done drop elif else end enum export extends extern false fi fn for from fun func function go guard if impl import in insert interface is join let local match mod move mut namespace new nil none not null on or order override package primary private protected protocol pub public readonly return select set static struct super suspend switch table then this throw trait true try type undefined update use using val values var void when where while with yield False True'.split(
    ' ',
  ),
)
const JS_KEYWORDS = new Set(
  'abstract as async await break case catch class const continue debugger declare default delete do else enum export extends false finally for from function get if implements import in infer instanceof interface is keyof let namespace new null of override private protected public readonly return satisfies set static super switch this throw true try type typeof undefined using var void while with yield'.split(
    ' ',
  ),
)
const GRAPHQL_KEYWORDS = new Set(
  'directive enum extend false fragment implements input interface mutation null on query scalar schema subscription true type union'.split(
    ' ',
  ),
)
const BOOL_KEYWORDS = new Set([
  'true',
  'false',
  'null',
  'yes',
  'no',
  'on',
  'off',
  'important',
])
const BUILTIN_TYPES = new Set(
  'any bigint bool boolean byte char double f32 f64 float i8 i16 i32 i64 int int8 int16 int32 int64 isize long never number object rune short size_t str string symbol text u8 u16 u32 u64 uint uint8 uint16 uint32 uint64 unknown usize varchar void'.split(
    ' ',
  ),
)
const FN_KEYWORDS = new Set(['function', 'fn', 'func', 'def', 'fun'])
const START_EXPRESSION = new Set([
  '',
  '=',
  '(',
  '[',
  '{',
  ',',
  ';',
  ':',
  '?',
  '!',
  '|',
  '&',
  '>',
  'return',
  'yield',
  'throw',
  'case',
])
const WORD = /[$_\p{ID_Start}][$\u200c\u200d\p{ID_Continue}]*/uy
const DASHED_WORD = /[-$_\p{ID_Start}][-$\p{ID_Continue}]*/uy
const SPACE = /\s*/y
const NUMBER =
  /(?:0(?:x[\da-f_]+|b[01_]+|o[0-7_]+)|(?:\d[\d_]*(?:\.[\d_]*)?|\.\d[\d_]*)(?:e[+-]?[\d_]+)?)[\w%]*/iy
const REGEXP = /\/(?:\\.|\[(?:\\.|[^\]\\])*\]|[^/\\[])+\/[a-z]*/y
const RUST_RAW = /(?:br|r)(#*)"/y
const RUST_LIFETIME = /'[_\p{ID_Start}][\p{ID_Continue}]*(?!['\p{ID_Continue}])/uy
const TAG_START = /<\/?(?:[$_\p{ID_Start}]|>)|<!(?:doctype\b|\[CDATA\[)|<\?xml\b/iuy
const TAG_NAME =
  /[$_\p{ID_Start}][-$\p{ID_Continue}]*(?:[.:][$_\p{ID_Start}][-$\p{ID_Continue}]*)*/uy
const GENERIC_ARROW = /<[\w$ \t]+(?:,|\bextends\b)[^<>]*>\s*\(/y
const MD_MARKER = /^ {0,3}(?:#{1,6}(?=\s|$)|>|(?:[-+*]|\d+[.)])(?=\s))/
const MD_INLINE = /\x60+[^\x60]+\x60+|!?\[|\]\(|[)\]]|\*{1,3}|_{1,3}|~~/g

function flagsFor(language?: string) {
  const name = language?.trim().split(/[\s{]/, 1)[0]?.toLowerCase() ?? ''
  return LANGUAGES.get(name) ?? 0
}

function matchAt(pattern: RegExp, source: string, index: number) {
  pattern.lastIndex = index
  return pattern.exec(source)
}

function skipSpace(source: string, index: number) {
  SPACE.lastIndex = index
  SPACE.test(source)
  return SPACE.lastIndex
}

function pushToken(line: CodeLine, text: string, scope: CodeScope) {
  if (!text) return
  const prev = line[line.length - 1]
  if (prev?.scope === scope) prev.text += text
  else line.push({ text, scope })
}

function plainLine(source: string): CodeLine {
  return source ? [{ text: source, scope: 'plain' }] : []
}

function diffLine(source: string): CodeLine {
  if (!source) return []
  const scope = source.startsWith('@@')
    ? 'attribute'
    : source[0] === '+'
      ? 'inserted'
      : source[0] === '-'
        ? 'deleted'
        : /^(?:diff |index )/.test(source)
          ? 'keyword'
          : 'plain'
  return [{ text: source, scope }]
}

function createMarkdownScanner(): (source: string) => CodeLine {
  let fence:
    | { marker: string; length: number; scan: (source: string) => CodeLine }
    | undefined
  const scanMarkup = createLineScanner(kMarkup)
  return (source) => {
    const marker = /^ {0,3}(\x60{3,}|~{3,})(.*)$/.exec(source)
    if (fence) {
      if (
        !marker ||
        marker[1]![0] !== fence.marker ||
        marker[1]!.length < fence.length ||
        marker[2]!.trim()
      ) {
        return fence.scan(source)
      }
      fence = undefined
      return [{ text: source, scope: 'punctuation' }]
    }
    if (marker) {
      const flags = flagsFor(marker[2])
      fence = {
        marker: marker[1]![0]!,
        length: marker[1]!.length,
        scan: flags & kMd ? plainLine : createLineScanner(flags),
      }
      return [{ text: source, scope: 'punctuation' }]
    }
    if (/^\s*<\/?[\w]|\s*<!--/.test(source)) return scanMarkup(source)

    const line: CodeLine = []
    const prefix = MD_MARKER.exec(source)?.[0] ?? ''
    pushToken(line, prefix, 'punctuation')
    let start = prefix.length
    MD_INLINE.lastIndex = start
    for (const match of source.matchAll(MD_INLINE)) {
      pushToken(line, source.slice(start, match.index), 'plain')
      pushToken(line, match[0], match[0][0] === '\x60' ? 'string' : 'punctuation')
      start = match.index + match[0].length
    }
    pushToken(line, source.slice(start), 'plain')
    return line
  }
}

type Literal = {
  end: string
  scope: 'comment' | 'string'
  raw?: boolean
  multiline?: boolean
}

type Tag = { closing: boolean; first: boolean }

function createLineScanner(flags: number): (source: string) => CodeLine {
  if (!flags) return plainLine
  if (flags & kDiff) return diffLine
  if (flags & kMd) return createMarkdownScanner()

  const words = flags & (kCss | kConfig) ? DASHED_WORD : WORD
  const keywords =
    flags & (kJson | kCss | kConfig)
      ? BOOL_KEYWORDS
      : flags & kJs
        ? JS_KEYWORDS
        : flags & kGraphQL
          ? GRAPHQL_KEYWORDS
          : KEYWORDS
  let brace = 0
  let literal: Literal | undefined
  let jsxDepth = 0
  let tag: Tag | undefined
  const expressions: {
    brace: number
    jsxDepth: number
    tag: Tag | undefined
    literal?: Literal
  }[] = []

  return (source) => {
    const line: CodeLine = []
    const n = source.length
    let previous = ''
    tokens: for (let i = 0; i < n; ) {
      const start = i
      const ch = source[i]!
      const next = source[i + 1]
      const jsxText = jsxDepth > (expressions[expressions.length - 1]?.jsxDepth ?? 0)
      const inText = !tag && (flags & kMarkup || jsxText)
      let scope: CodeScope = 'plain'

      if (!literal && !tag && flags & kMarkup && source.startsWith('<!--', i)) {
        literal = { end: '-->', scope: 'comment', raw: true, multiline: true }
        i += 4
      } else if (
        !literal &&
        !tag &&
        flags & kMarkup &&
        source.startsWith('<![CDATA[', i)
      ) {
        literal = { end: ']]>', scope: 'string', raw: true, multiline: true }
        i += 9
      } else if (
        !literal &&
        !inText &&
        !tag &&
        flags & (kSlash | kDash | kBlock) &&
        ch === '/' &&
        next === '*'
      ) {
        literal = { end: '*/', scope: 'comment', raw: true, multiline: true }
        i += 2
      } else if (
        !literal &&
        !inText &&
        !tag &&
        flags & kRust &&
        (ch === 'r' || ch === 'b')
      ) {
        const raw = matchAt(RUST_RAW, source, i)
        if (raw) {
          literal = { end: '"' + raw[1], scope: 'string', raw: true, multiline: true }
          i += raw[0].length
        }
      }

      if (!literal && !inText && ch === "'" && flags & kRust) {
        const lifetime = matchAt(RUST_LIFETIME, source, i)
        if (lifetime) {
          pushToken(line, lifetime[0], 'attribute')
          previous = lifetime[0]
          i += lifetime[0].length
          continue
        }
      }

      if (
        !literal &&
        !inText &&
        (ch === '"' ||
          ch === "'" ||
          (ch === '\x60' && flags & kTick) ||
          (ch === '@' && next === '"' && flags & kObjC))
      ) {
        if (ch === '@') i++
        const quote = source[i]!
        const triple = flags & kTriple && source.startsWith(quote.repeat(3), i)
        const end = triple ? quote.repeat(3) : quote
        literal = {
          end,
          scope: 'string',
          multiline: !!(
            triple ||
            quote === '\x60' ||
            flags & (kMarkup | kConfig | kSql | kHash)
          ),
          raw: !!(flags & kMarkup || (quote === '\x60' && !(flags & (kHash | kJs)))),
        }
        i += end.length
      }

      if (literal) {
        const { end, raw, multiline } = literal
        scope = literal.scope
        let escapedNewline = false
        while (i < n) {
          if (source.startsWith(end, i)) {
            i += end.length
            literal = undefined
            break
          }
          if (!raw && source[i] === '\\') {
            escapedNewline = i + 1 === n
            i = Math.min(i + 2, n)
          } else if (
            end === '\x60' &&
            flags & kJs &&
            source[i] === '$' &&
            source[i + 1] === '{'
          ) {
            pushToken(line, source.slice(start, i), 'string')
            pushToken(line, source.slice(i, i + 2), 'punctuation')
            expressions.push({ brace: brace++, jsxDepth, tag, literal })
            tag = literal = undefined
            previous = '{'
            i += 2
            continue tokens
          } else {
            i++
          }
        }
        if (!multiline && !escapedNewline) literal = undefined
        if (
          !literal &&
          flags & kJson &&
          scope === 'string' &&
          source[skipSpace(source, i)] === ':'
        ) {
          scope = 'property'
        }
        pushToken(line, source.slice(start, i), scope)
        previous = 'literal'
        continue
      }

      if (
        !tag &&
        ch === '<' &&
        (inText ||
          (flags & kJsx &&
            START_EXPRESSION.has(previous) &&
            !matchAt(GENERIC_ARROW, source, i))) &&
        matchAt(TAG_START, source, i)
      ) {
        i += next === '/' || next === '!' || next === '?' ? 2 : 1
        tag = { closing: next === '/', first: true }
        scope = 'punctuation'
      } else if (
        tag &&
        (ch === '>' || (ch === '/' && next === '>') || (ch === '?' && next === '>'))
      ) {
        if (flags & kJsx) {
          if (tag.closing && jsxDepth > 0) jsxDepth--
          else if (!tag.closing && ch === '>') jsxDepth++
        }
        tag = undefined
        i += ch === '>' ? 1 : 2
        scope = 'punctuation'
      } else if (flags & kJsx && (tag || jsxText) && ch === '{') {
        expressions.push({ brace: brace++, jsxDepth, tag })
        tag = undefined
        i++
        scope = 'punctuation'
      } else if (inText) {
        i++
        while (i < n && source[i] !== '<' && (!(flags & kJsx) || source[i] !== '{')) i++
      } else if (/\s/.test(ch)) {
        i = skipSpace(source, i)
        pushToken(line, source.slice(start, i), 'plain')
        continue
      } else if (
        !tag &&
        ((flags & kHash && ch === '#') ||
          (flags & kSlash && ch === '/' && next === '/') ||
          (flags & kDash && ch === '-' && next === '-'))
      ) {
        i = n
        scope = 'comment'
      } else {
        const regex =
          !tag && flags & kJs && ch === '/' && START_EXPRESSION.has(previous)
            ? matchAt(REGEXP, source, i)
            : null
        const numberStart = ch === '-' && flags & (kJson | kCss) ? i + 1 : i
        const digit = source.charCodeAt(
          source[numberStart] === '.' ? numberStart + 1 : numberStart,
        )
        const number =
          !regex && digit >= 48 && digit <= 57 && matchAt(NUMBER, source, numberStart)
        if (regex) {
          i += regex[0].length
          scope = 'string'
        } else if (number) {
          i = NUMBER.lastIndex
          scope = tag ? 'string' : 'number'
        } else if (ch === '#' || ch === '@' || (flags & kHash && ch === '$')) {
          const name = matchAt(DASHED_WORD, source, i + 1)?.[0] ?? ''
          i += name.length + 1
          scope =
            flags & kCss
              ? ch === '@'
                ? 'keyword'
                : brace
                  ? 'number'
                  : 'tag'
              : ch === '#' ||
                  (flags & kObjC &&
                    /^(?:interface|implementation|protocol|property|end|selector|class)$/.test(
                      name,
                    ))
                ? 'keyword'
                : 'attribute'
        } else {
          const selector =
            flags & kCss && ch === '.' && !brace && matchAt(DASHED_WORD, source, i + 1)
          const word = selector
            ? undefined
            : matchAt(tag?.first ? TAG_NAME : tag ? DASHED_WORD : words, source, i)?.[0]
          if (selector) {
            i += selector[0].length + 1
            scope = 'tag'
          } else if (word) {
            i += word.length
            const lookup = flags & (kSql | kConfig) ? word.toLowerCase() : word
            const after = source[skipSpace(source, i)]
            if (tag) {
              scope = tag.first
                ? 'tag'
                : previous === '=' && flags & kMarkup
                  ? 'string'
                  : 'attribute'
              tag.first = false
            } else if (flags & kCss) {
              if (after === '(') scope = 'function'
              else if (brace && after === ':') scope = 'property'
              else if (word.startsWith('--')) scope = 'attribute'
              else if (!brace) scope = previous === ':' ? 'attribute' : 'tag'
              else if (keywords.has(lookup)) scope = 'keyword'
            } else if (flags & kConfig) {
              scope =
                after === ':' || after === '='
                  ? 'property'
                  : keywords.has(lookup)
                    ? 'keyword'
                    : 'string'
            } else if (keywords.has(lookup) && previous !== '.') scope = 'keyword'
            else if (FN_KEYWORDS.has(previous) || after === '(') scope = 'function'
            else if (
              previous === '.' ||
              (after === ':' && (previous === '{' || previous === ',')) ||
              (flags & kGraphQL && brace && /^[a-z]/.test(word))
            )
              scope = 'property'
            else if (BUILTIN_TYPES.has(lookup) || /^[A-Z](?:[a-z]|$)/.test(word))
              scope = 'type'
          } else {
            if (ch === '{') brace++
            else if (ch === '}' && brace > 0) {
              brace--
              const expr = expressions[expressions.length - 1]
              if (expr?.brace === brace) {
                expressions.pop()
                tag = expr.tag
                literal = expr.literal
              }
            }
            i++
            if (tag || '{}()[],;.:'.includes(ch)) scope = 'punctuation'
            else if ('=+-*/%!&|^~<>?'.includes(ch)) scope = 'operator'
          }
        }
      }

      const text = source.slice(start, i)
      pushToken(line, text, scope)
      previous = text
    }
    return line
  }
}

export function scanCodeLines(source: string, language?: string): CodeLine[] {
  const scan = createLineScanner(flagsFor(language))
  return source.split(/\r?\n/).map(scan)
}

export function createScannerHighlighter(language?: string): CodeHighlighter {
  const flags = flagsFor(language)
  let scan: ((source: string) => CodeLine) | undefined = createLineScanner(flags)
  let pending = ''

  function dispose() {
    scan = undefined
    pending = ''
  }

  return {
    push(chunk: string) {
      if (!scan) return []
      const end = chunk.lastIndexOf('\n')
      if (end === -1) {
        pending += chunk
        return []
      }
      const lines = (pending + chunk.slice(0, end + 1)).split(/\r?\n/)
      pending = chunk.slice(end + 1)
      lines.pop()
      return lines.map(scan)
    },
    flush() {
      if (!scan) return []
      const last = scan(pending)
      dispose()
      return [last]
    },
    reset() {
      scan = createLineScanner(flags)
      pending = ''
    },
    dispose,
  }
}
