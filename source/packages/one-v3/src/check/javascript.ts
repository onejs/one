import manifest from '../capabilities/manifest.generated.json'
import { conditionalString } from '../style/atomic'
import { containerChildren } from './containers'
import { checkDeclaration, checkStylesheet } from './css'
import type { FileTarget, Report, Target, SourceParsers } from './types'
import type { Node } from '@one/bundler/oxc'

const tags = new Set([...manifest.htmlTags, ...manifest.svgTags])
const svg = new Set(manifest.svgTags)
const attributes = new Set(manifest.attributes)
const portableGlobals = new Set(manifest.globals)
const iosGlobals = new Set(manifest.iosGlobals)
const androidGlobals = new Set(manifest.androidGlobals)
const missingExports: Partial<Record<Target | 'all', readonly string[]>> =
  manifest.missingExports
const browserGlobals = new Set([
  'Animation',
  'Audio',
  'CacheStorage',
  'CSS',
  'CSSStyleSheet',
  'DataTransfer',
  'Document',
  'DOMParser',
  'FileReader',
  'HTMLAudioElement',
  'HTMLIFrameElement',
  'MutationEvent',
  'NodeList',
  'Notification',
  'OffscreenCanvas',
  'Range',
  'Selection',
  'ServiceWorker',
  'SharedWorker',
  'TextTrack',
  'XPathEvaluator',
  'alert',
  'caches',
  'cancelIdleCallback',
  'confirm',
  'customElements',
  'frames',
  'history',
  'indexedDB',
  'location',
  'open',
  'opener',
  'print',
  'prompt',
  'requestIdleCallback',
  'screen',
  'sessionStorage',
  'visualViewport',
])
const browserDocument = new Set([
  'adoptNode',
  'append',
  'appendChild',
  'cookie',
  'createAttribute',
  'createComment',
  'createDocumentFragment',
  'createElement',
  'createElementNS',
  'createEvent',
  'createNodeIterator',
  'createTextNode',
  'createTreeWalker',
  'domain',
  'execCommand',
  'exitFullscreen',
  'fonts',
  'fullscreenElement',
  'getElementsByClassName',
  'getElementsByTagName',
  'head',
  'implementation',
  'importNode',
  'location',
  'onreadystatechange',
  'referrer',
  'scripts',
  'styleSheets',
  'write',
  'writeln',
])
const browserWindow = new Set([
  'close',
  'closed',
  'documentPictureInPicture',
  'frameElement',
  'getSelection',
  'HTMLAnchorElement',
  'HTMLDivElement',
  'HTMLImageElement',
  'HTMLSelectElement',
  'HTMLVideoElement',
  'moveBy',
  'moveTo',
  'parent',
  'postMessage',
  'resizeBy',
  'resizeTo',
  'scroll',
  'scrollBy',
  'top',
])
const replacements = new Map([
  ['object', 'Use <img> for an image or put embedded web content in a browser file.'],
  ['embed', 'Use <video> for video, or keep the embed in a browser file.'],
  ['audio', 'Use One Audio for native playback and <audio> in a browser file.'],
  ['font', 'Use a <span> and set color, fontFamily or fontSize in style.'],
  ['marquee', 'Use <div> and animate transform with One motion or CSS keyframes.'],
])
const svgAttributes = new Set(manifest.svgAttributes)
const eventAliases = new Map([
  ['class', 'className'],
  ['for', 'htmlFor'],
  ['tabindex', 'tabIndex'],
])
const platformSuffix =
  /\.(web|native|desktop|ios|android|macos|linux|windows)(?:\.[cm]?[jt]sx?)?$/
const sourceFile = /\.[cm]?[jt]sx?$/
const apiFile = /\+api(?:\.web)?\.[cm]?[jt]sx?$/
const httpMethod = /^(?:GET|HEAD|POST|PUT|DELETE|CONNECT|OPTIONS|TRACE|PATCH)$/
const valueFactories = new Map([
  ['value', 'Use useValue.'],
  ['derive', 'Use useDerive, or useDeriveFields when it feeds several styles.'],
  ['interpolate', 'Use useInterpolate.'],
  ...[
    'add',
    'subtract',
    'multiply',
    'divide',
    'min',
    'max',
    'clamp',
    'exp',
    'abs',
    'greaterThan',
    'atLeast',
  ].map((name): [string, string] => [name, 'Build it inside useMemo.']),
])
const renderName = /^(?:[A-Z]|use[A-Z0-9])/

export function platformOf(path: string): FileTarget | undefined {
  const platform = platformSuffix.exec(path)?.[1]
  switch (platform) {
    case 'web':
    case 'native':
    case 'desktop':
    case 'ios':
    case 'android':
    case 'macos':
    case 'linux':
    case 'windows':
      return platform
  }
}

export function includesTarget(target: Target | 'all', platform: FileTarget | undefined) {
  return (
    !platform ||
    target === 'all' ||
    target === platform ||
    (target === 'native' && platform !== 'web') ||
    ((target === 'macos' || target === 'linux' || target === 'windows') &&
      platform === 'desktop') ||
    (target !== 'web' && target !== 'shared' && platform === 'native')
  )
}

function nameOf(node: Node | null | undefined) {
  if (node?.type === 'Identifier' || node?.type === 'JSXIdentifier') return node.name
  if (node?.type === 'Literal' && typeof node.value === 'string') return node.value
}

function memberName(node: Node) {
  if (node.type !== 'MemberExpression') return
  if (node.computed && node.property.type !== 'Literal') return
  return nameOf(node.property)
}

function isFunction(node: Node) {
  return (
    node.type === 'FunctionDeclaration' ||
    node.type === 'FunctionExpression' ||
    node.type === 'ArrowFunctionExpression'
  )
}

// the function whose body runs a call; a function called inline runs in the body around it.
function enclosingBody(parents: readonly Node[]) {
  let at = parents.findLastIndex(isFunction)
  while (at > 0) {
    let call = at - 1
    while (parents[call]?.type === 'ParenthesizedExpression') call--
    const parent = parents[call]
    if (parent?.type !== 'CallExpression' || parent.callee !== parents[call + 1]) break
    at = parents.slice(0, call).findLastIndex(isFunction)
  }
  return at
}

// a component or hook body runs on every render; callbacks inside it do not.
function rendersEachTime(fn: Node, parent: Node | undefined) {
  if ((fn.type === 'FunctionDeclaration' || fn.type === 'FunctionExpression') && fn.id)
    return renderName.test(fn.id.name)
  if (parent?.type === 'VariableDeclarator')
    return parent.id.type === 'Identifier' && renderName.test(parent.id.name)
  if (parent?.type !== 'CallExpression') return false
  const wrapper =
    parent.callee.type === 'Identifier' ? parent.callee.name : memberName(parent.callee)
  return wrapper === 'memo' || wrapper === 'forwardRef'
}

function child(node: unknown): node is Node {
  return Boolean(
    node &&
    typeof node === 'object' &&
    'type' in node &&
    'start' in node &&
    'end' in node,
  )
}

type Scope = {
  parent?: Scope
  bindings: Map<string, Node | undefined>
  functionScope: boolean
}
type Access = {
  name: string
  root: string
  scope: Scope
  node: Node
  parents: readonly Node[]
  target?: Target | 'all'
  platforms?: ReadonlySet<string>
}

function binds(node: Node | null | undefined, scope: Scope) {
  switch (node?.type) {
    case 'Identifier':
      scope.bindings.set(node.name, undefined)
      break
    case 'AssignmentPattern':
      binds(node.left, scope)
      break
    case 'RestElement':
      binds(node.argument, scope)
      break
    case 'ObjectPattern':
      for (const property of node.properties)
        binds(property.type === 'Property' ? property.value : property, scope)
      break
    case 'ArrayPattern':
      for (const part of node.elements) binds(part, scope)
      break
    case 'TSParameterProperty':
      binds(node.parameter, scope)
      break
  }
}

function bindingScope(scope: Scope | undefined, name: string) {
  while (scope && !scope.bindings.has(name)) scope = scope.parent
  return scope
}

function expressionPath(node: Node): string | undefined {
  if (node.type === 'Identifier') return node.name
  if (node.type === 'MetaProperty') return `${node.meta.name}.${node.property.name}`
  if (node.type !== 'MemberExpression') return
  const owner = expressionPath(node.object)
  const member = memberName(node)
  if (owner && member) return `${owner}.${member}`
}

function readsPlatform(path: string | undefined, access: Access) {
  return (
    path === 'process.env.ONE_PLATFORM' ||
    path === 'import.meta.env.ONE_PLATFORM' ||
    (!access.target && path === 'One.platform') ||
    (path &&
      access.platforms?.has(path) &&
      !bindingScope(access.scope, path.split('.')[0]!)?.parent) ||
    path === 'Platform.OS'
  )
}

function guard(test: Node, yes: boolean, access: Access): boolean {
  if (yes && expressionPath(test) === access.name) return true
  if (test.type === 'Identifier') {
    const scope = bindingScope(access.scope, test.name)
    const value = scope?.bindings.get(test.name)
    return (
      !!scope &&
      !!value &&
      value.end <= test.start &&
      guard(value, yes, { ...access, scope })
    )
  }
  if (test.type === 'UnaryExpression' && test.operator === '!')
    return guard(test.argument, !yes, access)
  if (test.type === 'LogicalExpression' && test.operator !== '??') {
    const left = guard(test.left, yes, access)
    return (test.operator === '&&') === yes
      ? left || guard(test.right, yes, access)
      : left && guard(test.right, yes, access)
  }
  if (test.type !== 'BinaryExpression') return false
  if (test.operator === 'in' && yes)
    return expressionPath(test.right) + '.' + nameOf(test.left) === access.name
  const equal = test.operator === '===' || test.operator === '=='
  const unequal = test.operator === '!==' || test.operator === '!='
  if (!equal && !unequal) return false
  const [left, right] =
    test.left.type === 'Literal' ? [test.right, test.left] : [test.left, test.right]
  const value = right.type === 'Literal' ? right.value : undefined
  const path = expressionPath(left)
  if (
    access.target &&
    path === access.name &&
    ((value === null && (test.operator === '!=' || test.operator === '==')) ||
      expressionPath(right) === 'undefined')
  )
    return yes === unequal
  if (typeof value === 'string' && readsPlatform(path, access))
    return access.target
      ? (yes === equal) !== (value === access.target)
      : yes === equal && value === 'web'
  if (left.type !== 'UnaryExpression' || left.operator !== 'typeof') return false
  if (expressionPath(left.argument) !== access.name) return false
  return value === 'undefined'
    ? yes === unequal
    : typeof value === 'string' && yes === equal
}

function isGuarded(access: Access) {
  let branch = access.node
  for (const parent of access.parents) {
    if (
      access.target &&
      parent.type === 'SwitchStatement' &&
      branch.type === 'SwitchCase' &&
      readsPlatform(expressionPath(parent.discriminant), access)
    ) {
      // an earlier case may fall through into the one containing the call
      let reachable = false
      for (const item of parent.cases) {
        if (item.test?.type !== 'Literal' || item.test.value === access.target)
          reachable = true
        if (item === branch) {
          if (!reachable) return true
          break
        }
        const end = item.consequent.at(-1)?.type
        if (
          end === 'BreakStatement' ||
          end === 'ReturnStatement' ||
          end === 'ThrowStatement'
        )
          reachable = false
      }
    }
    if (access.target && parent.type === 'BlockStatement') {
      for (const statement of parent.body) {
        if (statement === branch) break
        if (statement.type !== 'IfStatement') continue
        const exit =
          statement.consequent.type === 'BlockStatement'
            ? statement.consequent.body.at(-1)
            : statement.consequent
        if (
          (exit?.type === 'ReturnStatement' || exit?.type === 'ThrowStatement') &&
          guard(statement.test, false, access)
        )
          return true
      }
    }
    if (
      !access.target &&
      parent.type === 'UnaryExpression' &&
      parent.operator === 'typeof'
    )
      return true
    if (
      !access.target &&
      parent.type === 'IfStatement' &&
      parent.test === branch &&
      guard(branch, true, access)
    )
      return true
    if (
      (parent.type === 'IfStatement' || parent.type === 'ConditionalExpression') &&
      (parent.consequent === branch || parent.alternate === branch) &&
      guard(parent.test, parent.consequent === branch, access)
    )
      return true
    if (
      parent.type === 'LogicalExpression' &&
      parent.right === branch &&
      parent.operator !== '??' &&
      guard(parent.left, parent.operator === '&&', access)
    )
      return true
    branch = parent
  }
  return false
}

function propertyValue(node: Node) {
  if (
    node.type === 'Literal' &&
    (typeof node.value === 'string' || typeof node.value === 'number')
  )
    return node.value
  if (node.type === 'TemplateLiteral' && node.expressions.length === 0)
    return node.quasis[0]?.value.cooked ?? undefined
}

type ImportEdge = {
  name: string
  start: number
  scope: ModuleInfo['boundary']
  serverUse?: 'component' | 'value'
}

export type ModuleInfo = {
  platform?: FileTarget
  browser: boolean
  dom: boolean
  boundary: 'server' | 'client' | 'shared' | 'island'
  imports: ImportEdge[]
}

export function checkJavaScript(
  file: string,
  source: string,
  target: Target | 'all',
  emit: Report | undefined,
  platform: FileTarget | undefined,
  { parseSync, visitorKeys, scanStylesheet }: SourceParsers,
  condition?: (text: string) => unknown,
): ModuleInfo | undefined {
  const parsed = parseSync(
    file,
    source,
    /\.[cm]?js$/.test(file) ? { lang: 'jsx' } : undefined,
  )
  if (parsed.errors.length) {
    for (const error of parsed.errors)
      emit?.('parse', error.labels[0]?.start ?? 0, error.message)
    return
  }
  const { program, module, comments } = parsed
  const directives = new Set(
    program.body.flatMap((node) =>
      node.type === 'ExpressionStatement' && typeof node.directive === 'string'
        ? [node.directive]
        : [],
    ),
  )
  const dom = directives.has('use dom')
  const browser = platform === 'web' || dom || target === 'web'
  const api = apiFile.test(file)
  const imports = module.staticImports.filter(
    ({ entries }) => !entries.length || entries.some((entry) => !entry.isType),
  )
  const boundary =
    api ||
    /^(?:server|scripts)\//.test(file) ||
    /\.server\.[cm]?[jt]sx?$/.test(file) ||
    directives.has('use server') ||
    imports.some(({ moduleRequest }) => moduleRequest.value === 'server-only')
      ? 'server'
      : /\.client\.[cm]?[jt]sx?$/.test(file) ||
          imports.some(({ moduleRequest }) => moduleRequest.value === 'client-only')
        ? 'client'
        : directives.has('use client')
          ? 'island'
          : 'shared'
  if (!emit) return { platform, browser, dom, boundary, imports: [] }
  const report = emit
  const shared = platform === undefined
  // whether a statement can leave the function around it
  const exits = (node: Node): boolean =>
    node.type === 'ReturnStatement' ||
    node.type === 'ThrowStatement' ||
    (!isFunction(node) &&
      Object.values(node)
        .flat()
        .some((value) => child(value) && exits(value)))
  const checkCondition = (text: string, at: number) => {
    try {
      condition?.(text)
    } catch (error) {
      if (!(error instanceof Error)) throw error
      report('style-condition', at, error.message)
    }
  }
  // style() takes conditions in its values; an inline style does not
  const checkStyle = (node: Node, conditional: boolean) => {
    if (node.type !== 'ObjectExpression') return
    for (const field of node.properties) {
      if (field.type !== 'Property') continue
      const { value } = field
      const text = propertyValue(value)
      const conditions =
        conditional && typeof text === 'string' ? conditionalString(text) : undefined
      for (const name in conditions) checkCondition(name, value.start)
      if (conditional && value.type === 'ObjectExpression')
        for (const entry of value.properties) {
          if (entry.type !== 'Property' || entry.computed) continue
          const name = nameOf(entry.key)
          if (name) checkCondition(name, entry.key.start)
        }
      if (field.computed && field.key.type !== 'Literal') continue
      const name = nameOf(field.key)
      if (name)
        checkDeclaration(
          name,
          conditions ? undefined : text,
          field.key.start,
          report,
          shared,
          scanStylesheet,
        )
    }
  }

  const reactJSX = comments.some(({ value }) =>
    /@jsxImportSource\s+react(?:\s|$)/.test(value),
  )
  const exported = new Set(
    module.staticExports.flatMap(({ entries }) =>
      entries.flatMap(({ exportName, isType }) => {
        if (isType) return []
        if (exportName.kind === 'Default') return ['default']
        return exportName.name ? [exportName.name] : []
      }),
    ),
  )
  if (
    api &&
    !exported.has('default') &&
    ![...exported].some((name) => httpMethod.test(name)) &&
    !program.body.some((node) => node.type === 'ExportAllDeclaration')
  ) {
    report(
      'api-handler',
      0,
      'This +api route has no request handler.',
      'Export GET, POST, another HTTP method, or a default handler.',
    )
  }
  if (
    /^app\/.+\+(?:ssr|ssg|spa)(?:\.\w+)?\.[jt]sx?$/.test(file) &&
    !exported.has('default')
  )
    report(
      'route-component',
      0,
      'This route has no default component.',
      'Export the route component as default.',
    )
  const loader = exported.has('loader')
  const loaderBodies = new Set<Node>()
  for (const declaration of program.body) {
    const node =
      declaration.type === 'ExportNamedDeclaration'
        ? declaration.declaration
        : declaration
    if (node?.type === 'FunctionDeclaration' && node.id?.name === 'loader')
      loaderBodies.add(node)
    if (node?.type === 'VariableDeclaration')
      for (const binding of node.declarations) {
        if (
          binding.id.type !== 'Identifier' ||
          binding.id.name !== 'loader' ||
          !binding.init
        )
          continue
        loaderBodies.add(binding.init)
        if (loader && binding.init.type === 'Literal')
          report(
            'loader-function',
            binding.init.start,
            'A route loader must be a function.',
            'Export a function that returns the loader data.',
          )
      }
  }
  const edges: ImportEdge[] = []
  // a loader may pass a client component to JSX or Markdown without running it
  type Usage = ImportEdge['scope'] | 'component'
  const references =
    (loader && loaderBodies.size) || boundary === 'server'
      ? new Map<string, Set<Usage>>()
      : undefined
  if (references)
    for (const { entries } of imports)
      for (const entry of entries)
        if (!entry.isType) references.set(entry.localName.value, new Set())
  function importUses(name: string, scope: Scope) {
    const uses = references?.get(name)
    if (uses && !bindingScope(scope, name)?.parent) return uses
  }
  const missingImports: { name: string; source: string; local: string; start: number }[] =
    []
  const host = browser
    ? 'web'
    : platform && platform !== 'desktop' && platform !== 'native'
      ? platform
      : target
  const missing = missingExports[host]
  const styleNames = new Set<string>()
  const styleNamespaces = new Set<string>()
  const valueNames = new Set<string>()
  const oneNames = new Set<string>()
  const uiNames = new Set<string>()
  const platforms = new Set<string>()
  for (const statement of program.body) {
    if (
      statement.type !== 'ImportDeclaration' ||
      !/^one(?:\/(?:style|ui))?$/.test(statement.source.value) ||
      statement.importKind === 'type'
    )
      continue
    for (const entry of statement.specifiers) {
      if (entry.type === 'ImportSpecifier' && entry.importKind === 'type') continue
      const source = statement.source.value
      const imported = entry.type === 'ImportSpecifier' && nameOf(entry.imported)
      if (
        imported &&
        source !== 'one/style' &&
        missing?.includes(source === 'one/ui' ? 'UI.' + imported : imported)
      )
        missingImports.push({
          name: imported,
          source,
          local: entry.local.name,
          start: entry.start,
        })
      if (source === 'one/ui') {
        if (entry.type === 'ImportNamespaceSpecifier') uiNames.add(entry.local.name)
        continue
      }
      if (imported === 'style') styleNames.add(entry.local.name)
      if (imported === 'Values') valueNames.add(entry.local.name)
      if (imported === 'platform') platforms.add(entry.local.name)
      if (imported === 'One') {
        oneNames.add(entry.local.name)
        platforms.add(entry.local.name + '.platform')
      }
      if (entry.type === 'ImportNamespaceSpecifier') styleNamespaces.add(entry.local.name)
    }
  }
  const valueFactory = (node: Node) => {
    if (node.type !== 'CallExpression' || node.callee.type !== 'MemberExpression') return
    const owner = node.callee.object
    if (
      !(owner.type === 'Identifier' && valueNames.has(owner.name)) &&
      !(
        owner.type === 'MemberExpression' &&
        owner.object.type === 'Identifier' &&
        oneNames.has(owner.object.name) &&
        memberName(owner) === 'Values'
      )
    )
      return
    const name = memberName(node.callee)
    return name && valueFactories.has(name) ? name : undefined
  }
  const access: Access[] = []
  const stateSetters = new Map<Node, Set<string>>()
  const parents: Node[] = []
  const strict = !browser && boundary !== 'server'
  const isPortableGlobal = (name: string) =>
    portableGlobals.has(name) ||
    ((platform === 'ios' || target === 'ios') && iosGlobals.has(name)) ||
    ((platform === 'android' || target === 'android') && androidGlobals.has(name))
  const containerChild =
    !browser && includesTarget(target, 'ios')
      ? containerChildren(program, report)
      : undefined
  function walk(node: Node, scope: Scope, usage: ImportEdge['scope']) {
    const parent = parents.at(-1)
    containerChild?.(node)
    if (loader && loaderBodies.has(node)) usage = 'server'
    switch (node.type) {
      case 'FunctionDeclaration':
      case 'FunctionExpression':
      case 'ArrowFunctionExpression': {
        if (node.type === 'FunctionDeclaration') binds(node.id, scope)
        scope = { parent: scope, bindings: new Map(), functionScope: true }
        if (node.type === 'FunctionExpression') binds(node.id, scope)
        for (const param of node.params) binds(param, scope)
        break
      }
      case 'BlockStatement':
      case 'ForStatement':
      case 'ForOfStatement':
      case 'ForInStatement':
      case 'CatchClause':
        scope = { parent: scope, bindings: new Map(), functionScope: false }
        if (node.type === 'CatchClause') binds(node.param, scope)
        break
      case 'ClassDeclaration':
        binds(node.id, scope)
        break
      case 'VariableDeclaration': {
        let owner = scope
        if (node.kind === 'var')
          while (!owner.functionScope && owner.parent) owner = owner.parent
        const at = enclosingBody(parents)
        const fn = parents[at]
        const inRender = !!fn && rendersEachTime(fn, parents[at - 1])
        for (const binding of node.declarations) {
          if (node.kind === 'const' && binding.id.type === 'Identifier')
            owner.bindings.set(binding.id.name, binding.init ?? undefined)
          else binds(binding.id, owner)
          if (
            inRender &&
            binding.id.type === 'ArrayPattern' &&
            binding.id.elements[1]?.type === 'Identifier' &&
            binding.init?.type === 'CallExpression'
          ) {
            const callee = binding.init.callee
            const hook = callee.type === 'Identifier' ? callee.name : memberName(callee)
            if (hook === 'useState') {
              let set = stateSetters.get(fn)
              if (!set) {
                set = new Set()
                stateSetters.set(fn, set)
              }
              set.add(binding.id.elements[1].name)
            }
          }
        }
        break
      }
      case 'ImportDeclaration':
        for (const specifier of node.specifiers) binds(specifier.local, scope)
        return
      case 'ExportNamedDeclaration':
      case 'ExportAllDeclaration':
        if (node.source && node.exportKind !== 'type')
          edges.push({ name: node.source.value, start: node.source.start, scope: usage })
        break
      case 'ImportExpression':
        if (node.source.type === 'Literal' && typeof node.source.value === 'string')
          edges.push({ name: node.source.value, start: node.source.start, scope: usage })
        break
      case 'JSXOpeningElement': {
        const tag = node.name.type === 'JSXIdentifier' ? node.name.name : ''
        if (references || (uiNames.size && missing)) {
          let component = node.name
          while (component.type === 'JSXMemberExpression') {
            const { object, property } = component
            if (
              strict &&
              usage !== 'server' &&
              object.type === 'JSXIdentifier' &&
              uiNames.has(object.name) &&
              missing?.includes('UI.' + property.name)
            )
              access.push({
                name: object.name + '.' + property.name,
                root: object.name,
                target: host,
                platforms,
                node: component,
                scope,
                parents: [...parents].reverse(),
              })
            component = object
          }
          if (component.type === 'JSXIdentifier' && (!tag || /^[A-Z]/.test(tag)))
            importUses(component.name, scope)?.add(
              usage === 'server' ? 'component' : usage,
            )
        }
        if (!strict || reactJSX || !/^[a-z]/.test(tag)) break
        if (!tags.has(tag)) {
          report(
            'jsx-tag',
            node.name.start,
            `<${tag}> is unavailable in shared One JSX.`,
            replacements.get(tag) ??
              'Use a supported intrinsic or move this element to a web-only component.',
          )
          break
        }
        for (const attribute of node.attributes) {
          if (attribute.type !== 'JSXAttribute') continue
          const name = nameOf(attribute.name)
          if (!name) continue
          if (name === 'style' && attribute.value?.type === 'JSXExpressionContainer')
            checkStyle(attribute.value.expression, false)
          if (
            name === 'ref' ||
            name === 'key' ||
            name === 'children' ||
            name.startsWith('data-') ||
            attributes.has(name) ||
            (svg.has(tag) && svgAttributes.has(name))
          )
            continue
          const alias = eventAliases.get(name)
          const canRename =
            alias &&
            !node.attributes.some(
              (other) => other.type === 'JSXAttribute' && nameOf(other.name) === alias,
            )
          report(
            'jsx-attribute',
            attribute.name.start,
            `"${name}" is unavailable on shared <${tag}>.`,
            alias
              ? `Use "${alias}".`
              : name === 'hitSlop'
                ? 'Set style={{ "--one-hit-slop": 8 }}.'
                : name === 'skin'
                  ? 'Render Skinned from one/skin with the skin prop.'
                  : 'Use a supported prop or put this element in a web-only component.',
            canRename
              ? { start: attribute.name.start, end: attribute.name.end, text: alias }
              : undefined,
          )
        }
        break
      }
      case 'CallExpression': {
        const [arg] = node.arguments
        const factory = valueFactory(node)
        if (factory) {
          const at = enclosingBody(parents)
          const fn = parents[at]
          if (
            fn &&
            rendersEachTime(fn, parents[at - 1]) &&
            !parents.slice(at + 1).some((outer) => valueFactory(outer))
          )
            report(
              'perf-value-in-render',
              node.start,
              `Values.${factory} in a component body creates a new value on every render, so bound styles re-attach.`,
              valueFactories.get(factory),
            )
        }
        if (node.callee.type === 'Identifier') {
          const at = enclosingBody(parents)
          const fn = parents[at]
          if (
            fn &&
            rendersEachTime(fn, parents[at - 1]) &&
            stateSetters.get(fn)?.has(node.callee.name) &&
            !parents
              .slice(at + 1)
              .some(
                (outer) =>
                  outer.type === 'IfStatement' ||
                  outer.type === 'ConditionalExpression' ||
                  outer.type === 'LogicalExpression' ||
                  outer.type === 'SwitchCase' ||
                  (outer.type === 'BlockStatement' &&
                    outer.body.some(
                      (statement) => statement.end <= node.start && exits(statement),
                    )),
              )
          )
            report(
              'perf-set-state-in-render',
              node.start,
              `Calling "${node.callee.name}" unconditionally during render triggers extra renders on every update.`,
              'Derive the value during render, or move state updates to an effect or event handler.',
            )
        }
        if (
          node.callee.type === 'Identifier' &&
          node.callee.name === 'require' &&
          arg?.type === 'Literal' &&
          typeof arg.value === 'string'
        )
          edges.push({ name: arg.value, start: arg.start, scope: usage })
        if (!strict) break
        if (
          node.callee.type === 'MemberExpression' &&
          memberName(node.callee) === 'getBoundingClientRect' &&
          parents.some(
            (p) =>
              p.type === 'JSXAttribute' &&
              /^(?:onPointerMove|onTouchMove|onScroll)$/.test(nameOf(p.name) ?? ''),
          )
        ) {
          report(
            'perf-layout-read',
            node.start,
            'This handler reads layout on every input event.',
            'Cache the geometry with ResizeObserver and read the cached value in the handler.',
          )
        }
        if (!arg) break
        if (node.callee.type === 'Identifier' && styleNames.has(node.callee.name))
          checkStyle(arg, true)
        if (
          node.callee.type === 'MemberExpression' &&
          memberName(node.callee) === 'create' &&
          arg.type === 'ObjectExpression' &&
          node.callee.object.type === 'Identifier' &&
          styleNames.has(node.callee.object.name)
        ) {
          for (const field of arg.properties)
            if (field.type === 'Property') checkStyle(field.value, true)
        }
        if (
          node.callee.type === 'MemberExpression' &&
          memberName(node.callee) === 'style' &&
          node.callee.object.type === 'Identifier' &&
          styleNamespaces.has(node.callee.object.name)
        )
          checkStyle(arg, true)
        break
      }
      case 'Identifier': {
        if (
          parent &&
          ((parent.type === 'MemberExpression' &&
            !parent.computed &&
            parent.property === node) ||
            (parent.type === 'Property' &&
              !parent.computed &&
              parent.key === node &&
              parent.value !== node) ||
            (parent.type === 'VariableDeclarator' && parent.id === node) ||
            (parent.type === 'MethodDefinition' &&
              !parent.computed &&
              parent.key === node) ||
            (parent.type === 'PropertyDefinition' &&
              !parent.computed &&
              parent.key === node) ||
            (parent.type === 'ExportSpecifier' && parent.exported === node) ||
            (parent.type === 'LabeledStatement' && parent.label === node))
        )
          break
        const uses = importUses(node.name, scope)
        if (uses) {
          const option = parents.at(-3)
          const component =
            usage === 'server' &&
            parent?.type === 'Property' &&
            parent.value === node &&
            option?.type === 'Property' &&
            nameOf(option.key) === 'components'
          uses.add(component ? 'component' : usage)
        }
        if (
          strict &&
          usage !== 'server' &&
          browserGlobals.has(node.name) &&
          !isPortableGlobal(node.name)
        )
          access.push({
            name: node.name,
            root: node.name,
            node,
            scope,
            parents: [...parents].reverse(),
          })
        break
      }
      case 'MemberExpression': {
        if (!strict || usage === 'server') break
        const name = memberName(node)
        if (!name) break
        // feature checks can read missing services and methods safely.
        if (
          missing &&
          (oneNames.size || uiNames.size) &&
          ((parent?.type === 'MemberExpression' && parent.object === node) ||
            (parent?.type === 'CallExpression' && parent.callee === node)) &&
          !parent.optional
        ) {
          const path = expressionPath(node)
          if (path) {
            const root = path.slice(0, path.indexOf('.'))
            const source = oneNames.has(root)
              ? 'One'
              : uiNames.has(root)
                ? 'UI'
                : undefined
            if (source && missing.includes(source + path.slice(root.length))) {
              access.push({
                name: path,
                root,
                target: host,
                platforms,
                node,
                scope,
                parents: [...parents].reverse(),
              })
              break
            }
          }
        }
        const documentMember = browserDocument.has(name)
        const windowMember = browserGlobals.has(name) || browserWindow.has(name)
        if (!documentMember && !windowMember) break
        const root = expressionPath(node.object)
        if (
          root &&
          ((documentMember && /^(?:(?:globalThis|window|self)\.)?document$/.test(root)) ||
            (windowMember &&
              /^(?:window|self|globalThis)$/.test(root) &&
              !isPortableGlobal(name)))
        ) {
          access.push({
            name: `${root}.${name}`,
            root: root.split('.')[0]!,
            node,
            scope,
            parents: [...parents].reverse(),
          })
        }
        break
      }
      case 'JSXText':
      case 'Literal':
        return
    }
    if (
      node.type.startsWith('TS') &&
      ![
        'TSAsExpression',
        'TSSatisfiesExpression',
        'TSNonNullExpression',
        'TSTypeAssertion',
        'TSInstantiationExpression',
        'TSEnumDeclaration',
        'TSEnumMember',
      ].includes(node.type)
    )
      return
    parents.push(node)
    for (const key of visitorKeys[node.type] ?? []) {
      const value: unknown = Reflect.get(node, key)
      if (Array.isArray(value)) {
        for (const item of value) if (child(item)) walk(item, scope, usage)
      } else if (child(value)) walk(value, scope, usage)
    }
    parents.pop()
  }
  walk(program, { bindings: new Map(), functionScope: true }, boundary)
  for (const read of access) {
    const binding = bindingScope(read.scope, read.root)
    if (read.target) {
      if (!binding?.parent && !isGuarded(read))
        report(
          'platform-export',
          read.node.start,
          `"${read.name}" is unavailable on ${read.target}.`,
          'Guard this use or move it into a file for a platform that has it.',
        )
    } else if (!binding && !isGuarded(read))
      report(
        'browser-global',
        read.node.start,
        `"${read.name}" is unavailable in shared code.`,
        'Use a web-only module or guard the call with process.env.ONE_PLATFORM === "web".',
      )
  }

  const serverOnly = (uses?: Set<Usage>) =>
    uses?.size && [...uses].every((use) => use === 'server' || use === 'component')
  for (const { name, source, local, start } of missingImports) {
    if (boundary === 'server' || serverOnly(references?.get(local))) continue
    report(
      'platform-export',
      start,
      `"${name}" from ${source} is unavailable on ${host}.`,
      'Move the import into a file for the platforms that have it.',
    )
  }

  for (const { moduleRequest, entries } of imports) {
    const edge: ImportEdge = {
      name: moduleRequest.value,
      start: moduleRequest.start,
      scope: boundary,
    }
    if (references) {
      const usages = new Set<Usage>()
      for (const entry of entries)
        if (!entry.isType)
          for (const usage of references.get(entry.localName.value)!) usages.add(usage)
      // the page may also use the same import outside its loader
      if (usages.has('server')) edge.serverUse = 'value'
      else if (usages.has('component')) edge.serverUse = 'component'
      if (serverOnly(usages)) edge.scope = 'server'
    }
    const sdk = /^one\/(ios|macos|android|linux|windows)\//.exec(edge.name)?.[1]
    if (sdk && edge.scope !== 'server' && (missing || host === 'web') && sdk !== host)
      report(
        'platform-export',
        edge.start,
        `"${edge.name}" requires ${sdk} and is unavailable on ${host}.`,
        `Move the import into a .${sdk} file.`,
      )
    edges.push(edge)
  }

  if (strict) {
    // CSS loaded by a web-only module can opt out with a .web.css suffix.
    for (const node of program.body) {
      if (node.type !== 'VariableDeclaration') continue
      for (const declaration of node.declarations) {
        const value = declaration.init
        if (
          value?.type !== 'TaggedTemplateExpression' ||
          value.tag.type !== 'Identifier' ||
          value.tag.name !== 'css' ||
          value.quasi.expressions.length
        )
          continue
        const content = value.quasi.quasis[0]?.value.raw
        if (content && value.quasi.quasis[0])
          checkStylesheet(
            content,
            value.quasi.quasis[0].start,
            report,
            shared,
            scanStylesheet,
          )
      }
    }
  }
  return { platform, browser, dom, boundary, imports: edges }
}

export function checkImport(
  file: string,
  origin: ModuleInfo,
  edge: ImportEdge,
  destination: ModuleInfo | undefined,
  target: Target | 'all',
  report: Report,
) {
  const clientOnly =
    /\.client(?:\.[cm]?[jt]sx?)?$/.test(edge.name) ||
    destination?.boundary === 'client' ||
    (destination?.boundary === 'island' && edge.serverUse !== 'component')
  const platform = platformOf(edge.name) ?? destination?.platform
  const nativeOnly = edge.name === 'native-only' || (platform && platform !== 'web')
  const webOnly = edge.name === 'web-only' || platformOf(edge.name) === 'web'
  if (clientOnly && (edge.scope === 'server' || edge.serverUse)) {
    report(
      'client-import',
      edge.start,
      `"${edge.name}" requires a client.`,
      'Move the import to a client component.',
    )
  } else if (
    nativeOnly &&
    (origin.browser ||
      ((target === 'all' || target === 'shared') &&
        !origin.platform &&
        edge.scope !== 'server'))
  ) {
    report(
      'native-import',
      edge.start,
      `"${edge.name}" requires a native target.`,
      'Move the import into a native platform file.',
    )
  } else if (
    webOnly &&
    !origin.browser &&
    edge.scope !== 'server' &&
    !file.endsWith('.config.ts')
  ) {
    report(
      'web-import',
      edge.start,
      `"${edge.name}" requires a browser.`,
      'Import it from a web-only file or use a platform-specific module.',
    )
  }
}

export { sourceFile }
