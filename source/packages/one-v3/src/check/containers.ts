import type { Report } from './types'
import type { ArrowFunctionExpression, Function, Node, Program } from '@one/bundler/oxc'

// the one/ios views whose children SwiftUI composes; anything else among them
// makes the native host raise OneNativeInvalidChild
const containers = new Set([
  'Button',
  'ControlGroup',
  'DisclosureGroup',
  'Form',
  'GeometryReader',
  'GlassEffect',
  'GlassEffectContainer',
  'Grid',
  'GridRow',
  'Group',
  'GroupBox',
  'HStack',
  'LabeledContent',
  'LazyHGrid',
  'LazyHStack',
  'LazyVGrid',
  'LazyVStack',
  'Link',
  'List',
  'Map',
  'OutlineGroup',
  'Overlay',
  'PhaseAnimator',
  'Picker',
  'Popover',
  'ScrollView',
  'ScrollViewReader',
  'Section',
  'SwipeActions',
  'Table',
  'TimelineView',
  'ToolbarItem',
  'ToolbarItemGroup',
  'ViewSlot',
  'ViewThatFits',
  'VStack',
  'ZStack',
])

// the react-native primitives the native host cannot compose
const reactNativeViews = new Set(['View', 'Text', 'Image', 'ScrollView', 'TextInput'])

type Ordinary = { at: number; what: string; via?: string }

// reports ordinary content (an element, text, a react-native view, or a component
// in this file that renders one) placed directly in a SwiftUI container
export function containerChildren(program: Program, report: Report) {
  const ios = new Set<string>()
  const ordinaryViews = new Map<string, string>()
  const components = new Map<string, Function | ArrowFunctionExpression>()
  for (const statement of program.body) {
    if (statement.type === 'ImportDeclaration') {
      const source = statement.source.value
      for (const entry of statement.specifiers) {
        if (entry.type !== 'ImportSpecifier' || entry.imported.type !== 'Identifier')
          continue
        if (source === 'one/ios' && entry.imported.name === 'iOS')
          ios.add(entry.local.name)
        if (
          (source === 'react-native' && reactNativeViews.has(entry.imported.name)) ||
          (source === 'contrast-ui' && entry.imported.name === 'Text')
        )
          ordinaryViews.set(entry.local.name, source)
      }
      continue
    }
    const declaration =
      statement.type === 'ExportNamedDeclaration' ||
      statement.type === 'ExportDefaultDeclaration'
        ? statement.declaration
        : statement
    if (declaration?.type === 'FunctionDeclaration' && declaration.id)
      components.set(declaration.id.name, declaration)
    if (declaration?.type === 'VariableDeclaration')
      for (const binding of declaration.declarations)
        if (
          binding.id.type === 'Identifier' &&
          (binding.init?.type === 'ArrowFunctionExpression' ||
            binding.init?.type === 'FunctionExpression')
        )
          components.set(binding.id.name, binding.init)
  }
  if (!ios.size) return

  const iosName = (node: Node) =>
    node.type === 'JSXMemberExpression' &&
    node.object.type === 'JSXIdentifier' &&
    ios.has(node.object.name)
      ? node.property.name
      : undefined

  // the first ordinary node a component's returns produce, seen once per component
  const rendered = new Map<string, Ordinary | null>()
  function renders(name: string): Ordinary | null {
    if (rendered.has(name)) return rendered.get(name)!
    rendered.set(name, null)
    const fn = components.get(name)!
    const returns: Node[] = []
    if (!fn.body) return null
    if (fn.body.type !== 'BlockStatement') returns.push(fn.body)
    else
      (function collect(node: Node) {
        if (node.type === 'ReturnStatement') {
          if (node.argument) returns.push(node.argument)
          return
        }
        if (
          node.type === 'FunctionDeclaration' ||
          node.type === 'FunctionExpression' ||
          node.type === 'ArrowFunctionExpression'
        )
          return
        for (const value of Object.values(node))
          if (Array.isArray(value)) {
            for (const item of value) if (item?.type) collect(item)
          } else if (value?.type) collect(value)
      })(fn.body)
    let found: Ordinary | null = null
    for (const node of returns) {
      found = ordinary(node)
      if (found) break
    }
    rendered.set(name, found)
    return found
  }

  function ordinary(node: Node): Ordinary | null {
    switch (node.type) {
      case 'JSXText':
        return node.value.trim()
          ? {
              at: node.start + node.value.length - node.value.trimStart().length,
              what: 'raw text',
            }
          : null
      case 'Literal':
        return typeof node.value === 'string' || typeof node.value === 'number'
          ? { at: node.start, what: 'raw text' }
          : null
      case 'TemplateLiteral':
        return { at: node.start, what: 'raw text' }
      case 'JSXExpressionContainer':
        return ordinary(node.expression)
      case 'LogicalExpression':
        return ordinary(node.right)
      case 'ConditionalExpression':
        return ordinary(node.consequent) ?? ordinary(node.alternate)
      case 'ParenthesizedExpression':
        return ordinary(node.expression)
      case 'CallExpression': {
        const callback = node.arguments[0]
        if (
          node.callee.type === 'MemberExpression' &&
          node.callee.property.type === 'Identifier' &&
          node.callee.property.name === 'map' &&
          callback &&
          (callback.type === 'ArrowFunctionExpression' ||
            callback.type === 'FunctionExpression') &&
          callback.body &&
          callback.body.type !== 'BlockStatement'
        )
          return ordinary(callback.body)
        return null
      }
      case 'JSXFragment':
        for (const child of node.children) {
          const found = ordinary(child)
          if (found) return found
        }
        return null
      case 'JSXElement': {
        const name = node.openingElement.name
        if (name.type !== 'JSXIdentifier') return null
        if (/^[a-z]/.test(name.name)) return { at: name.start, what: `<${name.name}>` }
        const source = ordinaryViews.get(name.name)
        if (source) return { at: name.start, what: `${source} <${name.name}>` }
        const inner = components.has(name.name) ? renders(name.name) : null
        return inner && { at: name.start, what: inner.what, via: `<${name.name}>` }
      }
    }
    return null
  }

  return (node: Node) => {
    if (node.type !== 'JSXElement') return
    const container = iosName(node.openingElement.name)
    if (!container || !containers.has(container)) return
    for (const child of node.children) {
      const found = ordinary(child)
      if (found)
        report(
          'ios-container-child',
          found.at,
          `${found.via ? `${found.via} renders ${found.what}, which` : `${found.what}`} is not a One Native view, so iOS.${container} cannot compose it and the iOS app crashes.`,
          `Use one/ios views inside iOS.${container}, or put this content in iOS.Slot with a height or outside the container.`,
        )
    }
  }
}
