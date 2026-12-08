export function instantiateNapiModuleSync(
  wasm: BufferSource | WebAssembly.Module,
  options: {
    context: unknown
    asyncWorkPoolSize: number
    plugins: unknown[]
    wasi: {
      wasiImport: Record<string, (...args: never[]) => number | void>
      initialize(instance: { exports: Record<string, unknown> }): void
    }
    overwriteImports(imports: Record<string, Record<string, unknown>>): Record<string, Record<string, unknown>>
    beforeInit(source: { instance: WebAssembly.Instance }): void
  },
): { napiModule: { exports: any } }
export function getDefaultContext(): unknown
export const asyncWork: unknown
export const tsfn: unknown
