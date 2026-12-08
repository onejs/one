import { readFileSync, writeFileSync } from 'node:fs'
import { basename, dirname, join } from 'node:path'
import { maskSwiftCode } from '../../../peach-globals/build/swift-source-mask'

type Part = {
  condition: string
  file: string
  otherwise: string[]
}

type Block = {
  condition: string
  enabled: string
  disabled: string
  start: number
  end: number
  depth: number
  scope: string
}

function conditionalBlocks(code: string, test: (condition: string) => boolean) {
  const lines = code.split('\n')
  const masked = maskSwiftCode(code).split('\n')
  const blocks: Block[] = []
  let depth = 0
  let scope = ''
  for (let index = 0; index < lines.length; index++) {
    const line = masked[index]!
    const condition = /^\s*#if (.+)$/.exec(line)?.[1]?.trim()
    if (condition && test(condition)) {
      const start = index
      let nested = 1
      let alternate = -1
      while (++index < lines.length) {
        const directive = /^\s*#(if|else|elseif|endif)\b/.exec(masked[index]!)?.[1]
        if (directive === 'if') nested++
        else if (directive === 'endif' && --nested === 0) break
        else if (nested === 1 && (directive === 'else' || directive === 'elseif')) {
          if (alternate !== -1 || directive === 'elseif')
            throw new Error('Unsupported One Swift link condition: ' + condition)
          alternate = index
        }
      }
      if (nested !== 0) throw new Error('Unclosed One Swift link condition: ' + condition)
      blocks.push({
        condition,
        enabled: lines.slice(start + 1, alternate === -1 ? index : alternate).join('\n'),
        disabled: alternate === -1 ? '' : lines.slice(alternate + 1, index).join('\n'),
        start,
        end: index,
        depth,
        scope,
      })
      continue
    }
    if (!depth) {
      const declaration = /\b(extension|enum|struct)\s+(\w+)\b/.exec(line)
      if (declaration) scope = `${declaration[1]} ${declaration[2]}`
    }
    for (const character of line) {
      if (character === '{') depth++
      else if (character === '}') depth--
    }
  }
  return { lines, blocks }
}

const condition = (text: string) => /^ONE_GROUP_\w+(?: && ONE_GROUP_\w+)*$/.test(text)
const importLine = /^(?:@_weakLinked\s+)?import\s+\w+\s*$/
const visibleInParts = (source: string) =>
  source.replace(/\b(?:fileprivate|private) (?=(?:enum|struct|class|func|static)\b)/g, '')

export function partitionIOSSwiftStyle(file: string): Part[] {
  const source = visibleInParts(readFileSync(file, 'utf8'))
  const { lines, blocks } = conditionalBlocks(source, condition)
  const imports = blocks.filter(({ enabled }) => importLine.test(enabled.trim()))
  const commonImports = lines.filter(
    (line, index) =>
      /^import \w+$/.test(line) &&
      !imports.some(({ start, end }) => index > start && index < end),
  )
  const groups = new Map<
    string,
    { code: string[]; style: string[]; unavailable: string[] }
  >()
  const declarations: string[] = []
  for (const block of blocks.toReversed()) {
    const { condition, start, end, enabled, disabled, depth, scope } = block
    const group = groups.get(condition) ?? { code: [], style: [], unavailable: [] }
    groups.set(condition, group)
    if (importLine.test(enabled.trim())) {
      lines.splice(start, end - start + 1)
    } else if (scope === 'extension AnyView' && /^\s*case "/.test(enabled)) {
      const label = /^\s*(case "[^"]+"):/m.exec(enabled)?.[1]
      if (!label || !disabled.includes(label))
        throw new Error('Unrecognized One Swift modifier dispatch: ' + enabled)
      const symbol = styleSymbol(condition)
      lines.splice(
        start,
        end - start + 1,
        `      ${label}: view = ${symbol}(view, name, value, emit)`,
      )
      group.style.unshift(enabled)
      group.unavailable.unshift(disabled)
    } else if (depth === 0 && !disabled) {
      group.code.unshift(enabled)
      lines.splice(start, end - start + 1)
    } else if (
      depth === 1 &&
      !disabled &&
      (scope === 'extension View' || scope === 'struct OneNativeRegisteredModifier')
    ) {
      const extension =
        scope === 'extension View' ? scope : 'extension OneNativeRegisteredModifier'
      group.code.unshift(`${extension} {\n${enabled}\n}`)
      lines.splice(start, end - start + 1)
    } else if (
      depth === 2 &&
      scope === 'struct OneNativeRegisteredModifier' &&
      /^\s*case \w+\s*$/.test(enabled)
    ) {
      // enum case tags are shared by the producer and every link selection.
      lines.splice(start, end - start + 1, enabled)
    } else {
      throw new Error(
        `Unsupported One Swift style link block in ${scope}: ${enabled.slice(0, 160)}`,
      )
    }
  }
  const parts: Part[] = []
  for (const [condition, group] of groups) {
    if (!group.code.length && !group.style.length) continue
    const symbol = styleSymbol(condition)
    const otherwise: string[] = []
    const apply =
      '(_ input: AnyView, _ name: String, _ value: String, _ emit: @escaping (String, String) -> Void) -> AnyView'
    if (group.style.length) {
      declarations.push(`@_silgen_name("${symbol}") func ${symbol}${apply}`)
      declarations.push(
        `@_silgen_name("${symbol}_Unavailable") public func ${symbol}_Unavailable${apply} {`,
        '  switch name {',
        ...group.unavailable,
        '  default: preconditionFailure("unknown sdk modifier: \\(name)")',
        '  }',
        '}',
      )
      group.code.push(
        `@MainActor @_silgen_name("${symbol}") public func ${symbol}_Implementation${apply} {`,
        '  var view = input',
        '  switch name {',
        ...group.style,
        '  default: preconditionFailure("unknown sdk modifier: \\(name)")',
        '  }',
        '  return view',
        '}',
      )
      otherwise.push(`-Wl,-alias,_${symbol}_Unavailable,_${symbol}`)
    }
    const path = join(dirname(file), basename(file, '.swift') + '_' + symbol + '.swift')
    writeFileSync(
      path,
      [
        ...commonImports,
        ...imports
          .filter((block) => condition.includes(block.condition))
          .map(({ enabled }) => enabled),
        '',
        ...group.code,
        '',
      ].join('\n'),
    )
    parts.push({ condition, file: path, otherwise })
  }
  writeFileSync(file, [...lines, '', ...declarations, ''].join('\n'))
  return parts
}

function styleSymbol(condition: string) {
  return 'OneLinkStyle_' + condition.replaceAll(' && ', '_')
}

export function partitionIOSSwiftDeclarations(file: string): Part[] {
  const { lines, blocks } = conditionalBlocks(
    visibleInParts(readFileSync(file, 'utf8')),
    condition,
  )
  const commonImports = lines
    .slice(0, blocks[0]?.start)
    .filter((line) => /^import \w+$/.test(line))
  const fragments = new Map<string, string[]>()
  for (const block of blocks.toReversed()) {
    const { condition, enabled, disabled, depth, scope, start, end } = block
    const code = fragments.get(condition) ?? []
    fragments.set(condition, code)
    if (depth === 0 && !disabled) code.unshift(enabled)
    else if (depth === 1 && !disabled && /^(extension|enum) /.test(scope))
      code.unshift(`${scope.replace(/^enum /, 'extension ')} {\n${enabled}\n}`)
    else
      throw new Error(
        `Unsupported One Swift link declaration in ${file}: ${enabled.slice(0, 160)}`,
      )
    lines.splice(start, end - start + 1)
  }
  writeFileSync(file, lines.join('\n'))
  return [...fragments].map(([condition, code]) => {
    const path = join(
      dirname(file),
      basename(file, '.swift') + '_' + condition.replaceAll(' && ', '_') + '.swift',
    )
    writeFileSync(path, [...commonImports, '', ...code, ''].join('\n'))
    return { condition, file: path, otherwise: [] }
  })
}

export function partitionIOSSwiftSlots(file: string): Part[] {
  const { lines, blocks } = conditionalBlocks(readFileSync(file, 'utf8'), condition)
  const commonImports = lines
    .slice(0, blocks[0]?.start)
    .filter((line) => /^import \w+$/.test(line))
  const groups = new Map<
    string,
    { imports: string[]; slots: string[]; unavailable: string[]; placements: string[] }
  >()
  for (const block of blocks.toReversed()) {
    const { condition, enabled, disabled, start, end } = block
    const group = groups.get(condition) ?? {
      imports: [],
      slots: [],
      unavailable: [],
      placements: [],
    }
    groups.set(condition, group)
    const suffix = condition.replaceAll(' && ', '_')
    if (importLine.test(enabled.trim())) {
      lines.splice(start, end - start + 1)
      group.imports.unshift(enabled)
      continue
    }
    const slot = /^\s*(case OneNativeViewSlotName\.\w+):/.exec(enabled)?.[1]
    if (slot && disabled.includes(slot)) {
      lines.splice(
        start,
        end - start + 1,
        `    ${slot}: return OneLinkSlot_${suffix}(self, name, values, emit, content)`,
      )
      group.slots.unshift(enabled.replace(/(?<!\.)\bself\b/g, 'view'))
      group.unavailable.unshift(disabled)
      continue
    }
    const placement =
      /^\s*(case "[^"]+"): return SwiftUI\.ContainerBackgroundPlacement\.\w+\s*$/.exec(
        enabled,
      )?.[1]
    if (placement && !disabled) {
      lines.splice(
        start,
        end - start + 1,
        `          ${placement}: return OneLinkSlotPlacement_${suffix}(decoded[0])`,
      )
      group.placements.unshift(enabled)
      continue
    }
    throw new Error('Unsupported One Swift link slot: ' + enabled.slice(0, 160))
  }
  const declarations: string[] = []
  const parts: Part[] = []
  for (const [condition, group] of groups) {
    const suffix = condition.replaceAll(' && ', '_')
    const code: string[] = []
    const otherwise: string[] = []
    const dispatch = (
      prefix: string,
      signature: string,
      input: string,
      cases: string[],
      unavailable: string[],
    ) => {
      const symbol = prefix + suffix
      declarations.push(
        `@MainActor @_silgen_name("${symbol}") func ${symbol}${signature}`,
      )
      const emit = (name: string, linkage: string, items: string[]) => [
        `@MainActor @_silgen_name("${linkage}") public func ${name}${signature} {`,
        `  switch ${input} {`,
        ...items,
        '  default: preconditionFailure("invalid view slot")',
        '  }',
        '}',
      ]
      declarations.push(
        ...emit(symbol + '_Unavailable', symbol + '_Unavailable', unavailable),
      )
      code.push(...emit(symbol + '_Implementation', symbol, cases))
      otherwise.push(`-Wl,-alias,_${symbol}_Unavailable,_${symbol}`)
    }
    if (group.slots.length)
      dispatch(
        'OneLinkSlot_',
        '<V: View>(_ view: V, _ name: String, _ values: String, _ emit: @escaping (String, String) -> Void, _ content: @escaping () -> AnyView) -> AnyView',
        'name',
        group.slots,
        group.unavailable,
      )
    if (group.placements.length)
      dispatch(
        'OneLinkSlotPlacement_',
        '(_ name: String?) -> SwiftUI.ContainerBackgroundPlacement',
        'name',
        group.placements,
        [],
      )
    if (!code.length) continue
    const path = join(dirname(file), basename(file, '.swift') + '_' + suffix + '.swift')
    writeFileSync(path, [...commonImports, ...group.imports, '', ...code, ''].join('\n'))
    parts.push({ condition, file: path, otherwise })
  }
  writeFileSync(file, [...lines, '', ...declarations, ''].join('\n'))
  return parts
}
