import type { MemberExpression, Node } from './oxc'
import type { CompilerPlugin } from './types'

function collectWriteTargets(node: Node, targets: WeakSet<MemberExpression>) {
  switch (node.type) {
    case 'MemberExpression':
      targets.add(node)
      break
    case 'ArrayPattern':
      for (const element of node.elements) {
        if (element) collectWriteTargets(element, targets)
      }
      break
    case 'ObjectPattern':
      for (const property of node.properties) {
        collectWriteTargets(
          property.type === 'Property' ? property.value : property,
          targets,
        )
      }
      break
    case 'AssignmentPattern':
      collectWriteTargets(node.left, targets)
      break
    case 'RestElement':
      collectWriteTargets(node.argument, targets)
      break
    case 'ParenthesizedExpression':
    case 'ChainExpression':
    case 'TSAsExpression':
    case 'TSSatisfiesExpression':
    case 'TSNonNullExpression':
    case 'TSTypeAssertion':
      collectWriteTargets(node.expression, targets)
      break
  }
}

function propertyName(node: MemberExpression) {
  return node.computed
    ? node.property.type === 'Literal' && node.property.value
    : node.property.type === 'Identifier' && node.property.name
}

function isMetaEnvironment(node: MemberExpression) {
  return (
    node.object.type === 'MetaProperty' &&
    node.object.meta.name === 'import' &&
    node.object.property.name === 'meta' &&
    propertyName(node) === 'env'
  )
}

export function importMetaEnvironment(
  values: Record<string, string> = {},
  processValues?: Record<string, string>,
): CompilerPlugin {
  return {
    name: 'one:import-meta-environment',
    syntax: {
      filter: /\.(?:[cm]?[jt]s|jsx|tsx)$/,
      run(source, _id, environment, _kind, getSyntax, getEdits) {
        if (
          !source.includes('import.meta') &&
          !(processValues && /\bprocess\s*(?:\.\s*env\b|\[\s*['"]env['"])/.test(source))
        )
          return
        const syntax = getSyntax()
        const constants: Record<string, string | boolean> = {
          BASE_URL: values.BASE_URL ?? '/',
          MODE: environment.mode,
          DEV: environment.mode === 'development',
          PROD: environment.mode === 'production',
          SSR: environment.consumer === 'server',
          ...(environment.consumer === 'server' && {
            ONE_DEPLOY_TARGET: environment.name === 'workerd' ? 'cloudflare' : 'node',
          }),
        }
        const replacement = JSON.stringify({ ...values, ...constants })
        const env =
          environment.consumer === 'server'
            ? `({...process.env,${replacement.slice(1)})`
            : `(${replacement})`
        const writeTargets = new WeakSet<MemberExpression>()
        const replacedEnvironments = new WeakSet<MemberExpression>()
        for (const node of syntax.nodes) {
          if (
            node.type === 'AssignmentExpression' ||
            node.type === 'ForInStatement' ||
            node.type === 'ForOfStatement'
          )
            collectWriteTargets(node.left, writeTargets)
          if (
            node.type === 'UpdateExpression' ||
            (node.type === 'UnaryExpression' && node.operator === 'delete')
          )
            collectWriteTargets(node.argument, writeTargets)
          if (node.type !== 'MemberExpression') continue
          if (replacedEnvironments.has(node)) continue
          const property = propertyName(node)
          if (
            !writeTargets.has(node) &&
            typeof property === 'string' &&
            Object.hasOwn(constants, property) &&
            node.object.type === 'MemberExpression' &&
            isMetaEnvironment(node.object)
          ) {
            getEdits().overwrite(
              node.start,
              node.end,
              JSON.stringify(constants[property]),
            )
            replacedEnvironments.add(node.object)
            continue
          }
          if (
            processValues &&
            !writeTargets.has(node) &&
            typeof property === 'string' &&
            Object.hasOwn(processValues, property) &&
            node.object.type === 'MemberExpression' &&
            node.object.object.type === 'Identifier' &&
            node.object.object.name === 'process' &&
            propertyName(node.object) === 'env'
          ) {
            getEdits().overwrite(
              node.start,
              node.end,
              JSON.stringify(processValues[property]),
            )
            continue
          }
          if (!isMetaEnvironment(node)) continue
          getEdits().overwrite(node.start, node.end, env)
        }
      },
    },
  }
}
