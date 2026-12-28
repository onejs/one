import type { MemberExpression } from './oxc'
import type { CompilerPlugin } from './types'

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

const processEnvironment =
  /\bprocess\s*(?:\??\.\s*env\b|\[\s*['"]env['"])(?:\s*\??\.\s*([\w$]+))?/g

// processRead gives the code a `process.env` name reads as, or nothing to leave the read alone
export function importMetaEnvironment(
  values: Record<string, string> = {},
  processRead?: (name: string) => string | undefined,
): CompilerPlugin {
  return {
    name: 'one:import-meta-environment',
    syntax: {
      filter: /\.(?:[cm]?[jt]s|jsx|tsx)$/,
      run(source, _id, environment, _kind, getSyntax, getEdits) {
        if (
          !source.includes('import.meta') &&
          !(
            processRead &&
            source
              .matchAll(processEnvironment)
              .some(([, name]) => !name || processRead(name) !== undefined)
          )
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
        const replacedEnvironments = new WeakSet<MemberExpression>()
        for (const node of syntax.nodes) {
          if (node.type !== 'MemberExpression') continue
          if (replacedEnvironments.has(node)) continue
          const property = propertyName(node)
          if (
            !syntax.writes.has(node) &&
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
            processRead &&
            !syntax.writes.has(node) &&
            typeof property === 'string' &&
            node.object.type === 'MemberExpression' &&
            node.object.object.type === 'Identifier' &&
            node.object.object.name === 'process' &&
            propertyName(node.object) === 'env'
          ) {
            const code = processRead(property)
            if (code !== undefined) getEdits().overwrite(node.start, node.end, code)
            continue
          }
          if (!isMetaEnvironment(node)) continue
          getEdits().overwrite(node.start, node.end, env)
        }
      },
    },
  }
}
