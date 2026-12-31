import { existsSync, readFileSync, writeFileSync } from 'node:fs'
import { createRequire } from 'node:module'
import { dirname, join, resolve } from 'node:path'
import { enumMembers, isStyleKey } from '@one/runtime/core/style/schema'
import { EVENT_CLASSES, REACT_PROPS } from '@one/runtime/web/dom-events'
import { parseSync, Visitor } from '../../../packages/one-bundler/src/oxc'
import {
  nativeSubpaths,
  nativeVariant,
} from '../../../packages/one-v3/src/build/subpaths'
import { htmlTags } from '../../../packages/peach-engine/core-abi/web/dom-html'
import {
  collectLoadedRepoFiles,
  tryHitRecordedHostCheck,
  writeRecordedHostCheck,
} from '../../lib/host-check-stamp'
import { applySections, stylingSections } from './styling-reference'
import { webGlobals } from './web-globals'

const repo = resolve(import.meta.dir, '../../..')
const engine = 'packages/peach-engine/'
const runtime = 'packages/one-runtime/src/'
const web = runtime + 'core/web/'
const cascade = engine + 'native/core/style/cascade/'
const output = 'packages/one-v3/src/capabilities/'
const reference = 'packages/one-v3/docs/styling-reference.md'

const OUTPUT_FILES = [
  output + 'manifest.generated.json',
  output + 'manifest.generated.d.ts',
  'packages/one-v3/env/web-globals.d.ts',
  reference,
] as const

const stampOptions = {
  cacheName: 'one-capabilities-v2',
  repoRoot: repo,
  scanPaths: ['scripts/ops/one-v3-release/generate-capabilities.ts', ...OUTPUT_FILES],
  includeUntracked: false,
} as const

// native apps take headers where browsers take only protocols
function nativeWebSocket(globals: string) {
  const web = '    new(url: string | URL, protocols?: string | string[]): WebSocket;\n'
  const declaration = 'declare var WebSocket: {\n'
  if (!globals.includes(web) || !globals.includes(declaration))
    throw new Error('lib.dom.d.ts changed its WebSocket constructor')
  return globals
    .replace(
      declaration,
      `interface WebSocketOptions {
  /** Sent with the request that opens the connection. */
  headers?: Record<string, string>;
  protocols?: string | string[];
}
${declaration}`,
    )
    .replace(
      web,
      `${web}    /** Native apps only. Browsers throw, because they accept only protocols here. */
    new(url: string | URL, options: WebSocketOptions): WebSocket;
`,
    )
}

export function generateCapabilities(check = false) {
  if (tryHitRecordedHostCheck(stampOptions)) {
    return
  }
  const readFiles = new Set<string>()
  const read = (path: string) => {
    readFiles.add(path)
    return readFileSync(resolve(repo, path), 'utf8')
  }

  function parse(path: string, visitor: ConstructorParameters<typeof Visitor>[0]) {
    const result = parseSync(path, read(path))
    if (result.errors.length)
      throw new Error(result.errors.map(({ message }) => message).join('\n'))
    new Visitor(visitor).visit(result.program)
  }

  function keys(path: string, types: readonly string[], arrays: readonly string[] = []) {
    const keys = new Set<string>()
    parse(path, {
      TSTypeAliasDeclaration(node) {
        if (!types.includes(node.id.name)) return
        for (const type of node.typeAnnotation.type === 'TSIntersectionType'
          ? node.typeAnnotation.types
          : [node.typeAnnotation]) {
          if (type.type !== 'TSTypeLiteral') continue
          for (const member of type.members) {
            if (member.type !== 'TSPropertySignature') continue
            if (member.key.type === 'Identifier') keys.add(member.key.name)
            else if (
              member.key.type === 'Literal' &&
              typeof member.key.value === 'string'
            )
              keys.add(member.key.value)
          }
        }
      },
      VariableDeclarator(node) {
        if (node.id.type !== 'Identifier' || !arrays.includes(node.id.name)) return
        const init = node.init
        const array = init?.type === 'TSSatisfiesExpression' ? init.expression : init
        const elements = array?.type === 'TSAsExpression' ? array.expression : array
        if (elements?.type !== 'ArrayExpression')
          throw new Error(`expected an array in ${node.id.name}`)
        for (const element of elements.elements)
          if (element?.type === 'Literal' && typeof element.value === 'string')
            keys.add(element.value)
      },
    })
    if (!keys.size) throw new Error(`no capability names in ${path}`)
    return [...keys]
  }

  function installed(
    paths: string | string[],
    receiver: string,
    names: readonly string[],
  ) {
    const globals = new Set<string>()
    const visitor: ConstructorParameters<typeof Visitor>[0] = {
      AssignmentExpression({ left }) {
        if (
          left.type === 'MemberExpression' &&
          !left.computed &&
          left.object.type === 'Identifier' &&
          left.object.name === receiver &&
          left.property.type === 'Identifier'
        )
          globals.add(left.property.name)
      },
      CallExpression({ callee, arguments: args }) {
        if (
          callee.type !== 'MemberExpression' ||
          callee.object.type !== 'Identifier' ||
          callee.object.name !== 'Object' ||
          callee.property.type !== 'Identifier' ||
          args[0]?.type !== 'Identifier' ||
          args[0].name !== receiver
        )
          return
        if (
          callee.property.name === 'defineProperty' &&
          args[1]?.type === 'Literal' &&
          typeof args[1].value === 'string'
        )
          globals.add(args[1].value)
        if (!names.includes(callee.property.name) || args[1]?.type !== 'ObjectExpression')
          return
        for (const property of args[1].properties)
          if (property.type === 'Property' && property.key.type === 'Identifier')
            globals.add(property.key.name)
      },
      VariableDeclarator(node) {
        if (
          node.id.type !== 'Identifier' ||
          node.id.name !== 'elementInterfaces' ||
          node.init?.type !== 'ObjectExpression'
        )
          return
        for (const property of node.init.properties)
          if (property.type === 'Property' && property.key.type === 'Identifier')
            globals.add(property.key.name)
      },
    }
    for (const path of typeof paths === 'string' ? [paths] : paths) parse(path, visitor)
    if (!globals.size) throw new Error(`no global installs in ${paths}`)
    return [...globals]
  }

  const app = 'packages/one-v3/src/app/'
  const exported = new Map<string, Set<string>>()
  function exportsOf(path: string): Set<string> {
    const known = exported.get(path)
    if (known) return known
    const names = new Set<string>()
    exported.set(path, names)
    for (const { entries } of parseSync(path, read(path)).module.staticExports)
      for (const { isType, exportName, importName, moduleRequest } of entries) {
        if (isType) continue
        if (exportName.name) names.add(exportName.name)
        else if (moduleRequest?.value.startsWith('.')) {
          const base = join(dirname(path), moduleRequest.value)
          const file = [base, base + '.ts', base + '.tsx', base + '/index.ts'].find(
            (candidate) =>
              /\.tsx?$/.test(candidate) && existsSync(resolve(repo, candidate)),
          )
          if (!file)
            throw new Error(`${path} exports from a missing ${importName.kind} ${base}`)
          for (const name of exportsOf(file)) names.add(name)
        }
      }
    return names
  }
  // One is a namespace on ios and an object assembled from shared services elsewhere.
  function services(path: string, name = 'One') {
    const names = new Set<string>()
    const imports = new Map<string, string>()
    parse(path, {
      ImportDeclaration(node) {
        for (const specifier of node.specifiers)
          imports.set(specifier.local.name, node.source.value)
      },
      VariableDeclarator({ id, init }) {
        if (id.type !== 'Identifier' || id.name !== name) return
        const factory =
          init?.type === 'CallExpression' &&
          init.callee.type === 'ParenthesizedExpression'
            ? init.callee.expression
            : undefined
        const value = factory?.type === 'ArrowFunctionExpression' ? factory.body : init
        const object = value?.type === 'CallExpression' ? value.arguments[0] : value
        if (object?.type !== 'ObjectExpression')
          throw new Error(`expected ${name} in ${path}`)
        for (const member of object.properties) {
          if (member.type === 'Property' && member.key.type === 'Identifier')
            names.add(member.key.name)
          else if (
            member.type === 'SpreadElement' &&
            member.argument.type === 'Identifier'
          ) {
            const key = member.argument.name
            const source = imports.get(key)
            if (!source) throw new Error(`unknown service group ${key} in ${path}`)
            for (const entry of services(join(dirname(path), source + '.ts'), key))
              names.add(entry)
          } else throw new Error(`unknown member of ${name} in ${path}`)
        }
      },
    })
    if (!names.size) throw new Error(`no members of ${name} in ${path}`)
    return names
  }
  const platform = 'packages/one-v3/src/platform/'
  function appExports(target: Parameters<typeof nativeVariant>[0] | 'web') {
    const path =
      target === 'web'
        ? 'packages/one-v3/src/index.tsx'
        : app + (target === 'ios' ? 'app.platform.ios.ts' : `app.ui.${target}.ts`)
    const names = new Set(exportsOf(path))
    const members =
      target === 'ios'
        ? exportsOf(platform + 'oneNamespace.ios.ts')
        : services(target === 'web' ? platform + 'namespace.web.ts' : path)
    for (const name of members) if (/^[A-Z]/.test(name)) names.add('One.' + name)
    // one check can run before a native runtime is chosen. only flag a control absent from both.
    const ui =
      target === 'web'
        ? ['src/ui/index.ts']
        : [true, false].map(
            (plain) => nativeSubpaths(nativeVariant(target, plain))['one/ui'],
          )
    for (const file of ui)
      for (const name of exportsOf('packages/one-v3/' + file)) names.add('UI.' + name)
    return names
  }
  const targetExports = {
    ios: appExports('ios'),
    android: appExports('android'),
    macos: appExports('macos'),
    linux: appExports('linux'),
    windows: appExports('windows'),
  }
  const publicExports = appExports('web')
  const desktopLinking = services(platform + 'linking.desktop.ts', 'Linking')
  const missingLinks = [...services(platform + 'linking.web.ts', 'Linking')]
    .filter((method) => !desktopLinking.has(method))
    .map((method) => 'One.Linking.' + method)

  const hostLoop = read(engine + 'core-abi/native/PeachHostLoop.cpp')
  const hostAttach = /^void attach\(Loop\* loop\) \{([\s\S]+?)^\}/m.exec(hostLoop)
  if (!hostAttach?.[1]) throw new Error('no global installs in the native host loop')
  const hostGlobals = [
    ...hostAttach[1].matchAll(/\binstall\(context, global, "(\w+)"/g),
  ].flatMap((match) => (match[1] ? [match[1]] : []))

  const sorted = (names: readonly string[]) => [...new Set(names)].sort()
  const css = new Map<string, readonly string[]>()
  for (const [, name, field] of read(cascade + 'value_properties.inc').matchAll(
    /^CSS_(?:PROPERTY|ENUM)\("([^"]+)", (\w+),/gm,
  )) {
    if (!name || !field || !isStyleKey(field))
      throw new Error(`unknown CSS field ${field}`)
    css.set(name, enumMembers(field))
  }
  if (!css.size) throw new Error('no native CSS properties')
  const nativeProperties = read(cascade + 'value_properties.cpp')
  const computed = read(cascade + 'computed_style.cpp')
  const shorthands = nativeProperties.slice(
    nativeProperties.indexOf('const Shorthand* shorthandFor'),
  )
  for (const [, name] of shorthands.matchAll(/^    \{"([\w-]+)", \{/gm))
    if (name && !css.has(name)) css.set(name, [])
  const scroll = read(cascade + 'value_scroll.cpp')
  const animation = read(cascade + 'value_animation.cpp')
  const background = read(cascade + 'value_background.cpp')
  const effects = read(cascade + 'value_effects.cpp')
  for (const handlers of [
    computed.slice(computed.indexOf('std::string_view physicalProperty')),
    scroll,
    animation,
    effects.slice(effects.indexOf('bool transitionProperty')),
    background,
  ])
    for (const [, name] of handlers.matchAll(/\b(?:name|property) == "([a-z-]+)"/g))
      if (name && !css.has(name)) css.set(name, [])
  // each table must still match its engine source, or the manifest would silently
  // drop the properties it lists
  const table = (source: string, pattern: RegExp) => {
    const body = pattern.exec(source)?.[1]
    if (!body) throw new Error(`no native CSS table matches ${pattern}`)
    return body
  }
  for (const body of [
    table(computed, /Logical edges\[\] = \{([\s\S]+?)\n  \};/),
    table(computed, /string_view transforms\[\]\{([^}]+)\}/),
    table(computed, /std::array<BorderSide, 4> sides\{\{([\s\S]+?)\}\};/),
    table(animation, /string_view properties\[\] = \{([^}]+)\}/),
    table(animation, /string_view rangeNames\[\]\{([^}]+)\}/),
    table(background, /backgroundProperties\{([^}]+)\}/),
    table(background, /maskProperties\{([^}]+)\}/),
  ])
    for (const [, name] of body.matchAll(/"([\w-]+)"/g))
      if (name && !css.has(name)) css.set(name, [])
  // the border handler reads every stroke keyword before the enum field would
  const strokes = [
    ...table(
      computed,
      /std::optional<Stroke> strokeStyle\(ValueView value\) \{([\s\S]+?)\n\}/,
    ).matchAll(/word\(value, "([\w-]+)"\)/g),
  ].flatMap((match) => (match[1] ? [match[1]] : []))
  for (const name of ['border-style', 'outline-style']) css.set(name, strokes)
  // keywords a dedicated handler reads before the enum field would
  for (const [, name, words] of computed.matchAll(
    /\bname == "([\w-]+)" && \(?((?:word\(value, "[\w-]+"\)(?: \|\| )?)+)/g,
  ))
    for (const [, keyword] of words?.matchAll(/"([\w-]+)"/g) ?? [])
      if (name && keyword && css.get(name)?.length)
        css.set(name, [...new Set([...(css.get(name) ?? []), keyword])])
  css.set(
    'container-type',
    [
      ...table(computed, /for \(const auto keyword : \{([^}]+)\}\)/).matchAll(
        /"([\w-]+)"/g,
      ),
    ].flatMap((match) => (match[1] ? [match[1]] : [])),
  )
  // keywords the keyword handler reads beyond each property's enum members
  for (const [, name, keyword] of table(
    nativeProperties,
    /\} keywordAliases\[\] = \{([\s\S]+?)\n\};/,
  ).matchAll(/\{"([\w-]+)", "([\w -]+)"/g))
    if (name && keyword) css.set(name, [...(css.get(name) ?? []), keyword])
  for (const prefix of ['scroll-padding', 'scroll-margin'])
    for (const suffix of [
      '',
      ...[...scroll.matchAll(/side == "(-[\w-]+)"/g)].map((match) => match[1]),
    ])
      css.set(prefix + suffix, [])
  for (const [, name] of nativeProperties.matchAll(
    /if \(result == "([\w-]+)"\) return "/g,
  ))
    if (name && !css.has(name)) css.set(name, [])

  const selectorSource = read(web + 'dom-stylesheet.ts')
  const atRules = table(
    selectorSource,
    /function readRules\(([\s\S]+?)\n  for \(const source of sources\)/,
  )
  const svgStyle = computed.match(/void Compute::svgStyle\([\s\S]+?\n\}/)?.[0] ?? ''
  const svgGeometry = computed.match(
    /\bSvgPaint::GeometryCount>\s+\w+\s*\{([^}]+)\}/,
  )?.[1]
  if (!svgGeometry) throw new Error('no native SVG geometry attributes')
  const selectorCompiler = selectorSource.slice(
    selectorSource.indexOf('function compileSelector'),
    selectorSource.indexOf('function declarationName'),
  )
  // names universal.d.ts declares itself; the extracted web globals fill in the rest
  const universal = read('packages/one-v3/env/universal.d.ts')
  const owned = new Set(
    [...universal.matchAll(/^  (?:interface|var|function|type) (\w+)/gm)].flatMap(
      (match) => (match[1] ? [match[1]] : []),
    ),
  )
  const typescript = dirname(
    createRequire(import.meta.url).resolve(
      `@typescript/typescript-${process.platform}-${process.arch}/package.json`,
    ),
  )
  const builtins = webGlobals(owned, typescript)
  const browserProperties = new Set([
    ...Array.from(
      table(
        readFileSync(resolve(typescript, 'lib/lib.dom.d.ts'), 'utf8'),
        /^interface CSSStyleProperties\b[^\n]*\{([\s\S]+?)^\}/m,
      ).matchAll(/^    (\w+): string;/gm),
      ([, name]) => name,
    ),
    // already accepted CSS properties not listed in lib.dom.d.ts
    'appRegion',
    'cornerShape',
    'initialLetter',
    'lineClamp',
    'textSizeAdjust',
  ])
  const manifest = {
    missingExports: Object.fromEntries(
      Object.entries(targetExports).map(([target, names]) => [
        target,
        sorted([
          ...[...publicExports].filter((name) => !names.has(name)),
          ...(target === 'linux' || target === 'windows' ? missingLinks : []),
        ]),
      ]),
    ),
    atRules: sorted(
      [...atRules.matchAll(/\bname === '([a-z-]+)'/g)].flatMap((match) =>
        match[1] ? [match[1]] : [],
      ),
    ),
    css: Object.fromEntries([...css].sort(([a], [b]) => (a < b ? -1 : a === b ? 0 : 1))),
    nativeOnlyProperties: sorted(
      [...css.keys()].filter(
        (name) => !name.startsWith('-') && !browserProperties.has(camelCase(name)),
      ),
    ),
    htmlTags: sorted(htmlTags),
    svgTags: sorted(keys(web + 'dom-svg.ts', [], ['svgTags'])),
    svgAttributes: sorted([
      ...[...svgGeometry.matchAll(/"([\w-]+)"/g)].flatMap((match) =>
        match[1] ? [match[1]] : [],
      ),
      ...[
        ...svgStyle.matchAll(/\bname == "((?:fill|stroke|stop|clip|mask)[\w-]*)"/g),
      ].flatMap((match) => (match[1] ? [camelCase(match[1])] : [])),
      ...keys(
        runtime + 'web/react-client.ts',
        [],
        ['svgRootSourceKeys', 'svgSourceKeys'],
      ),
      ...[
        'clipPath',
        'clipPathUnits',
        'gradientUnits',
        'mask',
        'maskContentUnits',
        'maskUnits',
        'opacity',
        'pathLength',
      ],
    ]),
    pseudoClasses: sorted([
      ...keys(web + 'pcssContract.ts', [], ['pseudoStates']),
      ...[...selectorCompiler.matchAll(/\bname [!=]== '([a-z-]+)'/g)].flatMap((match) =>
        match[1] ? [match[1]] : [],
      ),
      ...['child', 'of-type'].flatMap((name) =>
        ['nth-', 'nth-last-', 'first-', 'last-', 'only-'].map((prefix) => prefix + name),
      ),
    ]),
    pseudoElements: sorted(
      [...selectorSource.matchAll(/\['([a-z-]+)', GeneratedPseudo\./g)].flatMap(
        (match) => (match[1] ? [match[1]] : []),
      ),
    ),
    attributes: sorted(
      [
        ...keys(runtime + 'web/react-client.ts', ['DOMProps']),
        ...keys(web + 'dom-accessibility.ts', ['AriaStateProps']),
        ...keys(web + 'dom-video.ts', ['VideoFlags']),
        ...Object.values(REACT_PROPS).flatMap(({ bubble, capture }) => [bubble, capture]),
      ].filter((key) => key !== 'peachStylesheet' && key !== 'children'),
    ),
    globals: sorted([
      ...builtins.names,
      ...installed(runtime + 'web/dom-window.ts', 'window', [
        'assign',
        'defineProperties',
      ]),
      ...installed(runtime + 'web/dom-window.ts', 'ownWindow', [
        'assign',
        'defineProperties',
      ]),
      ...installed(web + 'dom-storage.ts', 'globalThis', ['defineProperties']),
      ...Object.keys(EVENT_CLASSES),
    ]),
    iosGlobals: sorted([
      ...hostGlobals,
      ...installed(engine + 'core-abi/ios/globals.ts', 'globalThis', ['assign']).filter(
        (name) => !name.startsWith('__'),
      ),
    ]),
    androidGlobals: sorted(
      installed(
        [runtime + 'android/root.ts', runtime + 'android/navigation.ts'],
        'globalThis',
        [],
      ),
    ),
  }
  const union = (values: readonly string[]) =>
    values.map((name) => JSON.stringify(name)).join(' | ')
  function camelCase(name: string) {
    return name.replace(/-([a-z])/g, (_, letter: string) => letter.toUpperCase())
  }
  const atomic = read('packages/one-v3/src/style/atomic.ts')
  const states = table(atomic, /const states: [^=]+= \{([^}]+)\}/)
  const conditions = new Set(
    [
      ...[...states.matchAll(/^\s+'?([a-z-]+)'?: \[/gm)],
      ...atomic.matchAll(/\batom === '([a-z-]+)'/g),
    ].flatMap((match) => (match[1] ? [match[1]] : [])),
  )
  const outputs = {
    [output + 'manifest.generated.json']: JSON.stringify(manifest) + '\n',
    [output + 'manifest.generated.d.ts']: [
      '// generated by scripts/ops/one-v3-release/generate-capabilities.ts',
      `export type CSSProperty = ${union(sorted(Object.keys(manifest.css).map(camelCase)))}`,
      `export type HTMLTag = ${union(manifest.htmlTags)}`,
      `export type SVGTag = ${union(manifest.svgTags)}`,
      `export type SVGAttribute = ${union(manifest.svgAttributes)}`,
      `export type Attribute = ${union(manifest.attributes)}`,
      `export type DOMGlobal = ${union(manifest.globals)}`,
      '',
    ].join('\n'),
    'packages/one-v3/env/web-globals.d.ts': [
      '// generated by scripts/ops/one-v3-release/generate-capabilities.ts from lib.dom.d.ts',
      nativeWebSocket(builtins.text),
      '',
    ].join('\n'),
    [reference]: applySections(read(reference), stylingSections(manifest, conditions)),
  }

  for (const [file, source] of Object.entries(outputs)) {
    const path = resolve(repo, file)
    if (!check) writeFileSync(path, source)
    else if (readFileSync(path, 'utf8') !== source)
      throw new Error(
        `stale ${file}. Run bun scripts/ops/one-v3-release/generate-capabilities.ts`,
      )
  }
  writeRecordedHostCheck(stampOptions, {
    files: [...readFiles, ...OUTPUT_FILES, ...collectLoadedRepoFiles(repo)],
  })
}

if (import.meta.main) generateCapabilities(process.argv.includes('--check'))
