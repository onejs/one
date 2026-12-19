// ported from One 2, packages/one/src/typed-routes
import { existsSync } from 'node:fs'
import { readFile, writeFile } from 'node:fs/promises'

type InjectMode = 'type' | 'runtime'

export async function injectRouteHelpers(
  filePath: string,
  routePath: string,
  mode: InjectMode,
): Promise<boolean> {
  if (!existsSync(filePath)) return false

  const failed = (error: unknown): false => {
    console.error(`Failed to inject route helpers into ${filePath}:`, error)
    return false
  }
  const content = await readFile(filePath, 'utf-8').catch(failed)
  if (content === false) return false

  let updated: string
  if (mode === 'runtime' && !/^const\s+route\s*=/m.test(content)) {
    updated = insertAfterImports(
      addCreateRouteImport(content),
      `const route = createRoute<'${routePath}'>()`,
    )
  } else if (mode === 'type' && !/^type\s+Route\s*=/m.test(content)) {
    updated = insertAfterImports(
      addRouteTypeImport(content),
      `type Route = RouteType<'${routePath}'>`,
    )
  } else return false

  return writeFile(filePath, updated, 'utf-8').then(() => true, failed)
}

function addCreateRouteImport(content: string): string {
  if (/import\s+[^'"]*createRoute[^'"]*from\s+['"]one['"]/m.test(content)) {
    return content
  }

  const oneImportRegex = /import\s+{([^}]*)}\s+from\s+['"]one['"]/m
  const match = content.match(oneImportRegex)

  if (match) {
    const existingImports = match[1].trim().replace(/,$/, '')
    const newImports = existingImports ? `${existingImports}, createRoute` : 'createRoute'
    return content.replace(oneImportRegex, `import { ${newImports} } from 'one'`)
  }

  const lastImportIndex = findLastImportIndex(content)
  if (lastImportIndex >= 0) {
    const lines = content.split('\n')
    lines.splice(lastImportIndex + 1, 0, `import { createRoute } from 'one'`)
    return lines.join('\n')
  }

  return `import { createRoute } from 'one'\n` + content
}

function addRouteTypeImport(content: string): string {
  if (/import\s+type\s+[^'"]*RouteType[^'"]*from\s+['"]one['"]/m.test(content)) {
    return content
  }

  const oneTypeImportRegex = /import\s+type\s+{([^}]*)}\s+from\s+['"]one['"]/m
  const match = content.match(oneTypeImportRegex)

  if (match) {
    const existingImports = match[1].trim().replace(/,$/, '')
    const newImports = existingImports ? `${existingImports}, RouteType` : 'RouteType'
    return content.replace(oneTypeImportRegex, `import type { ${newImports} } from 'one'`)
  }

  const lastImportIndex = findLastImportIndex(content)
  if (lastImportIndex >= 0) {
    const lines = content.split('\n')
    lines.splice(lastImportIndex + 1, 0, `import type { RouteType } from 'one'`)
    return lines.join('\n')
  }

  return `import type { RouteType } from 'one'\n` + content
}

function findLastImportIndex(content: string): number {
  const lines = content.split('\n')
  let lastImportIndex = -1
  // inside an import's specifier list that spans lines
  let specifiers = false

  for (let i = 0; i < lines.length; i++) {
    const line = lines[i].trim()
    if (
      specifiers ||
      line.startsWith('import ') ||
      (lastImportIndex >= 0 && (line.startsWith('from ') || line === '}'))
    ) {
      lastImportIndex = i
      const code = line.replace(/\/\/.*|\/\*.*?\*\//g, '')
      if (code.includes('{') || code.includes('}'))
        specifiers = code.lastIndexOf('{') > code.lastIndexOf('}')
    } else if (lastImportIndex >= 0 && line && !line.startsWith('//')) {
      break
    }
  }

  return lastImportIndex
}

function insertAfterImports(content: string, codeToInsert: string): string {
  const lines = content.split('\n')
  const lastImportIndex = findLastImportIndex(content)

  if (lastImportIndex >= 0) {
    const nextLine = lines[lastImportIndex + 1]
    const hasBlankLine = nextLine === ''

    if (hasBlankLine) {
      lines.splice(lastImportIndex + 2, 0, codeToInsert, '')
    } else {
      lines.splice(lastImportIndex + 1, 0, '', codeToInsert, '')
    }

    return lines.join('\n')
  }

  return codeToInsert + '\n\n' + content
}
