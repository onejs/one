const scanners = new Map<'ts' | 'tsx' | 'jsx', Bun.Transpiler>()

export function parseShader(source: string, path: string): unknown {
  const loader = path.endsWith('.tsx') ? 'tsx' : /\.[cm]?ts$/.test(path) ? 'ts' : 'jsx'
  let scanner = scanners.get(loader)
  if (!scanner) scanners.set(loader, (scanner = new Bun.Transpiler({ loader })))
  return Reflect.apply(scanner.scan, scanner, [source, 'estree'])
}
