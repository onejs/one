import {
  parseSync,
  visitorKeys,
  type ArrowFunctionExpression,
  type Function as OxcFunction,
  type Node,
} from './oxc'
import { SourceEdits } from './sourceEdits'
import { SourceMapTrace } from './sourceMap'

type FnNode = OxcFunction | ArrowFunctionExpression

interface OriginalFnInfo {
  node: FnNode
  typeParams: ReadonlySet<string>
  localTypes: ReadonlySet<string>
}

interface OriginalVarInfo {
  name: string
  typeAnnotation: Node
  localTypes: ReadonlySet<string>
}

interface OriginalCallInfo {
  kind: 'CallExpression' | 'NewExpression'
  calleeName: string | null
  typeArguments: Node
  localTypes: ReadonlySet<string>
}

interface LineIndex {
  starts: number[]
}

function buildLineIndex(source: string): LineIndex {
  const starts = [0]
  for (let i = source.indexOf('\n'); i !== -1; i = source.indexOf('\n', i + 1)) {
    starts.push(i + 1)
  }
  return { starts }
}

function offsetToLineCol(index: LineIndex, offset: number): [number, number] {
  let low = 0
  let high = index.starts.length
  while (low + 1 < high) {
    const mid = (low + high) >>> 1
    if (index.starts[mid]! > offset) high = mid
    else low = mid
  }
  return [low, offset - index.starts[low]!]
}

function mapOffset(
  map: SourceMapTrace,
  originalLines: LineIndex,
  compiledLines: LineIndex,
  compiledOffset: number,
): number {
  const [line, column] = offsetToLineCol(compiledLines, compiledOffset)
  const point = map.position(line, column)
  const start = point && originalLines.starts[point.line]
  return start === undefined || !point ? -1 : start + point.column
}

function isAstNode(value: unknown): value is Node {
  return (
    typeof value === 'object' &&
    value !== null &&
    'type' in value &&
    typeof value.type === 'string'
  )
}

function forEachChild(node: Node, visit: (child: Node, key: string) => void) {
  const keys = visitorKeys[node.type]
  if (!keys) return
  for (const key of keys) {
    const value: unknown = Reflect.get(node, key)
    if (Array.isArray(value)) {
      for (const item of value) {
        if (isAstNode(item)) visit(item, key)
      }
    } else if (isAstNode(value)) {
      visit(value, key)
    }
  }
}

function calleeNameOf(callee: Node): string | null {
  if (callee.type === 'Identifier') return callee.name
  if (
    callee.type === 'MemberExpression' &&
    !callee.computed &&
    callee.property.type === 'Identifier'
  ) {
    return callee.property.name
  }
  return null
}

function collectTypeParamNames(node: Node | null | undefined): string[] {
  if (!node || node.type !== 'TSTypeParameterDeclaration') return []
  const names: string[] = []
  for (const param of node.params) {
    if (param.name.type === 'Identifier') names.push(param.name.name)
  }
  return names
}

function collectBodyLocalTypes(body: Node | null | undefined): string[] {
  if (!body || body.type !== 'BlockStatement') return []
  const names: string[] = []
  for (const stmt of body.body) {
    if (
      stmt.type === 'TSTypeAliasDeclaration' ||
      stmt.type === 'TSInterfaceDeclaration'
    ) {
      names.push(stmt.id.name)
    }
  }
  return names
}

// verify that a copied type AST does not refer to any function-local type name
// that is out of scope at the target location (e.g. an outlined _temp function)
function isAnnotationInScope(
  annotation: Node,
  originLocalTypes: ReadonlySet<string>,
  targetInScopeTypes: ReadonlySet<string>,
): boolean {
  if (originLocalTypes.size === 0) return true
  let ok = true
  const bound = new Set<string>()
  const walk = (node: Node) => {
    if (!ok) return
    const added: string[] = []
    if (
      node.type === 'TSFunctionType' ||
      node.type === 'TSConstructorType' ||
      node.type === 'TSMethodSignature' ||
      node.type === 'TSCallSignatureDeclaration' ||
      node.type === 'TSConstructSignatureDeclaration'
    ) {
      for (const name of collectTypeParamNames(node.typeParameters)) {
        if (!bound.has(name)) {
          bound.add(name)
          added.push(name)
        }
      }
    } else if (node.type === 'TSMappedType') {
      const name = node.key.name
      if (!bound.has(name)) {
        bound.add(name)
        added.push(name)
      }
    } else if (node.type === 'TSInferType') {
      const name = node.typeParameter.name.name
      if (!bound.has(name)) {
        bound.add(name)
        added.push(name)
      }
    } else if (node.type === 'TSTypeReference') {
      let head: Node = node.typeName
      while (head.type === 'TSQualifiedName') head = head.left
      if (
        head.type === 'Identifier' &&
        originLocalTypes.has(head.name) &&
        !bound.has(head.name) &&
        !targetInScopeTypes.has(head.name)
      ) {
        ok = false
        return
      }
    } else if (node.type === 'TSTypeQuery') {
      let head: Node = node.exprName
      while (head.type === 'TSQualifiedName') head = head.left
      if (
        head.type === 'Identifier' &&
        originLocalTypes.has(head.name) &&
        !bound.has(head.name) &&
        !targetInScopeTypes.has(head.name)
      ) {
        ok = false
        return
      }
    }
    forEachChild(node, (child) => walk(child))
    for (const name of added) bound.delete(name)
  }
  walk(annotation)
  return ok
}

function isFnNode(node: Node): node is FnNode {
  return (
    node.type === 'FunctionDeclaration' ||
    node.type === 'FunctionExpression' ||
    node.type === 'ArrowFunctionExpression'
  )
}

function paramAnnotation(param: Node): {
  annotation: Node | null
  optional: boolean
  hasDefault: boolean
  isRest: boolean
  isThis: boolean
} {
  if (param.type === 'RestElement') {
    return {
      annotation: param.typeAnnotation ?? null,
      optional: false,
      hasDefault: false,
      isRest: true,
      isThis: false,
    }
  }
  if (param.type === 'AssignmentPattern') {
    const left = param.left
    return {
      annotation: 'typeAnnotation' in left ? (left.typeAnnotation ?? null) : null,
      optional: 'optional' in left ? Boolean(left.optional) : false,
      hasDefault: true,
      isRest: false,
      isThis: false,
    }
  }
  return {
    annotation: 'typeAnnotation' in param ? (param.typeAnnotation ?? null) : null,
    optional: 'optional' in param ? Boolean(param.optional) : false,
    hasDefault: false,
    isRest: false,
    isThis: param.type === 'Identifier' && param.name === 'this',
  }
}

function hasAnyParamAnnotation(fn: FnNode): boolean {
  for (const p of fn.params) {
    if (paramAnnotation(p).annotation) return true
  }
  return false
}

function isSimpleArrowUnparenthesized(
  compiled: string,
  fn: ArrowFunctionExpression,
): boolean {
  if (fn.params.length !== 1) return false
  const first = fn.params[0]!
  if (first.type !== 'Identifier') return false
  const prefix = compiled.slice(fn.start, first.start)
  return !prefix.includes('(')
}

function findOpeningParen(text: string, from: number, limit: number): number {
  let i = from
  while (i < limit) {
    const ch = text.charCodeAt(i)
    if (ch === 40) return i // '('
    if (ch === 32 || ch === 9 || ch === 10 || ch === 13 || ch === 63 || ch === 46) {
      // whitespace, '?', '.' (for optional call foo?.())
      i++
      continue
    }
    break
  }
  return -1
}

function findParamsCloseParen(text: string, from: number, limit: number): number {
  let depth = 0
  for (let i = from; i < limit; i++) {
    const ch = text.charCodeAt(i)
    if (ch === 40) depth++
    else if (ch === 41) {
      depth--
      if (depth === 0) return i
    }
  }
  return -1
}

export function restoreReactCompilerTypes(
  filename: string,
  originalSource: string,
  compiledCode: string,
  sourceMap: { mappings: string },
): { code: string; map: string } | null {
  if (!sourceMap.mappings) return null
  const origParsed = parseSync(filename, originalSource)
  if (origParsed.errors.length) return null
  const compParsed = parseSync(filename, compiledCode)
  if (compParsed.errors.length) return null

  const origLines = buildLineIndex(originalSource)
  const compLines = buildLineIndex(compiledCode)
  const map = new SourceMapTrace(sourceMap)

  const origFnsByOffset = new Map<number, OriginalFnInfo>()
  const origVarsByOffset = new Map<number, OriginalVarInfo>()
  const origCallsByOffset = new Map<number, OriginalCallInfo>()

  const walkOriginal = (node: Node, localTypes: ReadonlySet<string>) => {
    let nextLocal = localTypes
    if (isFnNode(node)) {
      const ownTypeParams = new Set(collectTypeParamNames(node.typeParameters))
      const bodyLocal = collectBodyLocalTypes(node.body)
      if (ownTypeParams.size > 0 || bodyLocal.length > 0) {
        const merged = new Set(localTypes)
        for (const n of ownTypeParams) merged.add(n)
        for (const n of bodyLocal) merged.add(n)
        nextLocal = merged
      }
      const hasSigTypes =
        Boolean(node.typeParameters) ||
        Boolean(node.returnType) ||
        hasAnyParamAnnotation(node)
      if (hasSigTypes) {
        const info: OriginalFnInfo = {
          node,
          typeParams: ownTypeParams,
          localTypes: nextLocal,
        }
        origFnsByOffset.set(node.start, info)
        if ('id' in node && node.id) origFnsByOffset.set(node.id.start, info)
        const firstParam = node.params[0]
        if (firstParam && !origFnsByOffset.has(firstParam.start)) {
          origFnsByOffset.set(firstParam.start, info)
        }
      }
    } else if (
      node.type === 'VariableDeclarator' &&
      node.id.type === 'Identifier' &&
      node.id.typeAnnotation
    ) {
      origVarsByOffset.set(node.id.start, {
        name: node.id.name,
        typeAnnotation: node.id.typeAnnotation,
        localTypes,
      })
    } else if (
      (node.type === 'CallExpression' || node.type === 'NewExpression') &&
      node.typeArguments
    ) {
      const info: OriginalCallInfo = {
        kind: node.type,
        calleeName: calleeNameOf(node.callee),
        typeArguments: node.typeArguments,
        localTypes,
      }
      origCallsByOffset.set(node.start, info)
      if (!origCallsByOffset.has(node.callee.start)) {
        origCallsByOffset.set(node.callee.start, info)
      }
    }
    forEachChild(node, (child) => walkOriginal(child, nextLocal))
  }
  walkOriginal(origParsed.program, new Set())

  if (
    origFnsByOffset.size === 0 &&
    origVarsByOffset.size === 0 &&
    origCallsByOffset.size === 0
  ) {
    return null
  }

  const edits = new SourceEdits(compiledCode)
  let changed = false

  const lookupFn = (fn: FnNode): OriginalFnInfo | undefined => {
    const probes: number[] = []
    if ('id' in fn && fn.id) probes.push(fn.id.start)
    probes.push(fn.start)
    if (fn.params[0]) probes.push(fn.params[0].start)
    for (const offset of probes) {
      const origOffset = mapOffset(map, origLines, compLines, offset)
      if (origOffset >= 0) {
        const info = origFnsByOffset.get(origOffset)
        if (info) return info
      }
    }
    return undefined
  }

  const walkCompiled = (
    node: Node,
    parent: Node | null,
    parentKey: string,
    inScopeTypes: ReadonlySet<string>,
  ) => {
    let nextInScope = inScopeTypes

    if (isFnNode(node)) {
      const existingTypeParams = collectTypeParamNames(node.typeParameters)
      const bodyLocal = collectBodyLocalTypes(node.body)
      if (existingTypeParams.length > 0 || bodyLocal.length > 0) {
        const merged = new Set(inScopeTypes)
        for (const n of existingTypeParams) merged.add(n)
        for (const n of bodyLocal) merged.add(n)
        nextInScope = merged
      }

      const info = lookupFn(node)
      if (info) {
        const origFn = info.node
        const origParams = origFn.params.filter((p) => !paramAnnotation(p).isThis)
        const compParams = node.params.filter((p) => !paramAnnotation(p).isThis)
        const sameArity = origParams.length === compParams.length

        // restore function type parameters (<T extends ...>) if missing and safe
        const scopeWithOwn = new Set(nextInScope)
        let restoredTypeParams = false
        if (!node.typeParameters && origFn.typeParameters) {
          const origOutside = new Set(info.localTypes)
          for (const own of info.typeParams) origOutside.delete(own)
          const targetForTp = new Set(nextInScope)
          for (const own of info.typeParams) targetForTp.add(own)
          if (isAnnotationInScope(origFn.typeParameters, origOutside, targetForTp)) {
            const tpSlice = originalSource.slice(
              origFn.typeParameters.start,
              origFn.typeParameters.end,
            )
            // avoid attaching a bare `<T>` onto an unparenthesized single-param arrow
            const arrowUnparen =
              node.type === 'ArrowFunctionExpression' &&
              isSimpleArrowUnparenthesized(compiledCode, node)
            if (!arrowUnparen) {
              const parenPos = findOpeningParen(
                compiledCode,
                'id' in node && node.id ? node.id.end : node.start,
                node.body ? node.body.start : node.end,
              )
              if (parenPos >= 0) {
                edits.appendLeft(parenPos, tpSlice)
                changed = true
                restoredTypeParams = true
                for (const own of info.typeParams) scopeWithOwn.add(own)
                nextInScope = scopeWithOwn
              }
            }
          }
        }

        // restore parameter annotations (right-to-left so optional `?` never precedes a required param)
        if (sameArity && compParams.length > 0) {
          const origMetas = origParams.map(paramAnnotation)
          const arrowUnparen =
            node.type === 'ArrowFunctionExpression' &&
            isSimpleArrowUnparenthesized(compiledCode, node)
          let needsArrowParens = false
          const paramEdits: Array<{ pos: number; text: string }> = []
          let allLaterOptional = true

          for (let i = compParams.length - 1; i >= 0; i--) {
            const compParam = compParams[i]!
            const origMeta = origMetas[i]!
            const compMeta = paramAnnotation(compParam)
            if (compMeta.isRest) {
              if (
                origMeta.isRest &&
                origMeta.annotation &&
                !compMeta.annotation &&
                isAnnotationInScope(origMeta.annotation, info.localTypes, nextInScope)
              ) {
                paramEdits.push({
                  pos: compParam.end,
                  text: originalSource.slice(
                    origMeta.annotation.start,
                    origMeta.annotation.end,
                  ),
                })
              }
              continue
            }
            const compHasDefault = compParam.type === 'AssignmentPattern'
            const isOptionalInOrig = origMeta.optional || origMeta.hasDefault

            if (compMeta.annotation || compMeta.optional) {
              if (!compMeta.optional && !compHasDefault) allLaterOptional = false
              continue
            }

            const targetNode =
              compParam.type === 'AssignmentPattern' ? compParam.left : compParam
            if (origMeta.annotation && !origMeta.isRest) {
              if (
                isAnnotationInScope(origMeta.annotation, info.localTypes, nextInScope)
              ) {
                const annSlice = originalSource.slice(
                  origMeta.annotation.start,
                  origMeta.annotation.end,
                )
                let insertion = annSlice
                if (isOptionalInOrig && !compHasDefault) {
                  if (allLaterOptional) {
                    insertion = '?' + annSlice
                  } else {
                    const typeBody = annSlice.replace(/^\s*:\s*/, '')
                    insertion = `: (${typeBody}) | undefined`
                  }
                } else if (!isOptionalInOrig && !compHasDefault) {
                  allLaterOptional = false
                }
                paramEdits.push({ pos: targetNode.end, text: insertion })
                if (arrowUnparen) needsArrowParens = true
                continue
              }
            }

            if (compHasDefault) continue
            if (isOptionalInOrig && allLaterOptional) {
              // preserve optionality on unannotated params so earlier optional params remain valid TS
              paramEdits.push({ pos: targetNode.end, text: '?' })
              if (arrowUnparen) needsArrowParens = true
            } else {
              allLaterOptional = false
            }
          }
          paramEdits.reverse()

          let arrowReturnSlice: string | null = null
          if (
            !node.returnType &&
            origFn.returnType &&
            isAnnotationInScope(origFn.returnType, info.localTypes, nextInScope)
          ) {
            arrowReturnSlice = originalSource.slice(
              origFn.returnType.start,
              origFn.returnType.end,
            )
            if (arrowUnparen) needsArrowParens = true
          }

          if (needsArrowParens && node.type === 'ArrowFunctionExpression') {
            const first = compParams[0]!
            edits.appendLeft(first.start, '(')
            for (const edit of paramEdits) edits.appendRight(edit.pos, edit.text)
            edits.appendRight(first.end, ')' + (arrowReturnSlice ?? ''))
            changed = true
          } else {
            for (const edit of paramEdits) {
              edits.appendRight(edit.pos, edit.text)
              changed = true
            }
            if (arrowReturnSlice) {
              const parenStart = findOpeningParen(
                compiledCode,
                'id' in node && node.id ? node.id.end : node.start,
                node.body ? node.body.start : node.end,
              )
              const closeParen =
                parenStart >= 0
                  ? findParamsCloseParen(
                      compiledCode,
                      parenStart,
                      node.body ? node.body.start : node.end,
                    )
                  : -1
              if (closeParen >= 0) {
                edits.appendRight(closeParen + 1, arrowReturnSlice)
                changed = true
              }
            }
          }
        } else if (
          !node.returnType &&
          origFn.returnType &&
          isAnnotationInScope(origFn.returnType, info.localTypes, nextInScope)
        ) {
          const retSlice = originalSource.slice(
            origFn.returnType.start,
            origFn.returnType.end,
          )
          const parenStart = findOpeningParen(
            compiledCode,
            'id' in node && node.id ? node.id.end : node.start,
            node.body ? node.body.start : node.end,
          )
          const closeParen =
            parenStart >= 0
              ? findParamsCloseParen(
                  compiledCode,
                  parenStart,
                  node.body ? node.body.start : node.end,
                )
              : -1
          if (closeParen >= 0) {
            edits.appendRight(closeParen + 1, retSlice)
            changed = true
          }
        }

        // if we didn't restore own type params, don't leak them into child scope
        if (!restoredTypeParams && existingTypeParams.length === 0) {
          nextInScope = inScopeTypes
        }
      }
    }

    if (
      node.type === 'VariableDeclarator' &&
      node.id.type === 'Identifier' &&
      !node.id.typeAnnotation &&
      parentKey !== 'left'
    ) {
      const origOffset = mapOffset(map, origLines, compLines, node.id.start)
      if (origOffset >= 0) {
        const info = origVarsByOffset.get(origOffset)
        if (
          info &&
          (node.id.name === info.name || node.id.name.startsWith(info.name + '_')) &&
          isAnnotationInScope(info.typeAnnotation, info.localTypes, nextInScope)
        ) {
          const annSlice = originalSource.slice(
            info.typeAnnotation.start,
            info.typeAnnotation.end,
          )
          edits.appendRight(node.id.end, annSlice)
          changed = true
        }
      }
    } else if (
      (node.type === 'CallExpression' || node.type === 'NewExpression') &&
      !node.typeArguments
    ) {
      const probes = [node.callee.start, node.start]
      for (const probe of probes) {
        const origOffset = mapOffset(map, origLines, compLines, probe)
        if (origOffset < 0) continue
        const info = origCallsByOffset.get(origOffset)
        if (!info || info.kind !== node.type) continue
        if (info.calleeName !== calleeNameOf(node.callee)) continue
        if (!isAnnotationInScope(info.typeArguments, info.localTypes, nextInScope)) {
          break
        }
        const parenPos = findOpeningParen(compiledCode, node.callee.end, node.end)
        if (parenPos >= 0) {
          const taSlice = originalSource.slice(
            info.typeArguments.start,
            info.typeArguments.end,
          )
          edits.appendLeft(parenPos, taSlice)
          changed = true
        }
        break
      }
    }

    // mark VariableDeclaration inside ForIn/ForOf left so VariableDeclarator skips typing
    const isForLoopDecl =
      node.type === 'VariableDeclaration' &&
      (parent?.type === 'ForInStatement' || parent?.type === 'ForOfStatement') &&
      parentKey === 'left'

    forEachChild(node, (child, key) =>
      walkCompiled(child, node, isForLoopDecl ? 'left' : key, nextInScope),
    )
  }

  walkCompiled(compParsed.program, null, '', new Set())
  if (!changed) return null
  return {
    code: edits.toString(),
    map: edits.generateMap({ source: filename, hires: true }).toString(),
  }
}
