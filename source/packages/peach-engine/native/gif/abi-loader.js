// native loader: shares main's memory, table and stack without MAIN_MODULE.
var gifInstance
var gifLoadPromise
Module['LoadGif'] = function (compiledModule) {
  return (gifLoadPromise ||= Promise.resolve().then(async function () {
    if (!(compiledModule instanceof WebAssembly.Module)) {
      throw new TypeError('LoadGif requires a precompiled WebAssembly.Module')
    }
    var pairing = WebAssembly.Module.customSections(compiledModule, 'peach.gif')
    if (pairing.length !== 1 || new TextDecoder().decode(pairing[0]) !== 'GIF_PAIR_ID') {
      throw new Error('invalid GIF backend/source pairing')
    }
    var sections = WebAssembly.Module.customSections(compiledModule, 'dylink.0')
    if (sections.length !== 1) throw new Error('expected one dylink.0 section')
    var bytes = new Uint8Array(sections[0])
    var cursor = 0
    function uint(limit) {
      if (limit === undefined) limit = bytes.length
      var value = 0,
        shift = 0,
        byte
      do {
        if (cursor >= limit || shift > 28) throw new Error('invalid dylink metadata')
        byte = bytes[cursor++]
        if (shift === 28 && byte > 15) throw new Error('invalid dylink integer')
        value |= (byte & 127) << shift
        shift += 7
      } while (byte & 128)
      return value >>> 0
    }
    var memorySize,
      memoryAlign,
      tableSize,
      tableAlign,
      found = false
    while (cursor < bytes.length) {
      var section = bytes[cursor++],
        length = uint(),
        end = cursor + length
      if (end > bytes.length) throw new Error('invalid dylink subsection')
      if (section === 1) {
        if (found) throw new Error('duplicate memory metadata')
        found = true
        memorySize = uint(end)
        var memoryExponent = uint(end)
        tableSize = uint(end)
        var tableExponent = uint(end)
        if (cursor !== end || memoryExponent > 31 || tableExponent > 31) {
          throw new Error('invalid memory metadata')
        }
        memoryAlign = Math.pow(2, memoryExponent)
        tableAlign = Math.pow(2, tableExponent)
        if (memorySize + memoryAlign > 0xffffffff) {
          throw new Error('invalid side allocation size')
        }
      }
      cursor = end
    }
    if (!found) throw new Error('missing memory metadata')
    // bracket writes keep native import names stable through formatting and closure.
    var env = {}
    env['memory'] = wasmMemory
    env['__indirect_function_table'] = wasmTable
    env['__stack_pointer'] = wasmExports['__stack_pointer']
    env['__memory_base'] = 0
    env['__table_base'] = 0
    var imports = {}
    imports['env'] = env
    imports['GOT.mem'] = {}
    imports['GOT.func'] = {}
    var addresses = Module['_peach_gif_imports']() >>> 2
    var compiledImports = WebAssembly.Module.imports(compiledModule).map(function (item) {
      return { module: item.module, name: item.name, kind: item.kind }
    })
    // bind the complete ordered ABI before using its names to zip native pointers.
    var hashBytes = new Uint8Array(
      await crypto.subtle.digest(
        'SHA-256',
        new TextEncoder().encode(JSON.stringify(compiledImports)),
      ),
    )
    var importHash = Array.from(hashBytes)
      .map(function (byte) {
        return byte.toString(16).padStart(2, '0')
      })
      .join('')
    if (importHash !== 'GIF_IMPORT_HASH') {
      throw new Error('invalid Gif import ABI')
    }
    var index = 0
    compiledImports.forEach(function (item) {
      if (item.module === 'env' && item.kind !== 'function') return
      var address = HEAPU32[addresses + index++]
      if (item.module === 'env') {
        imports[item.module][item.name] = wasmTable.get(address)
      } else {
        var descriptor = {}
        descriptor['value'] = 'i32'
        descriptor['mutable'] = true
        imports[item.module][item.name] = new WebAssembly.Global(descriptor, address)
      }
    })
    // reject incompatible modules before reserving native memory or table space.
    compiledImports.forEach(function (item) {
      var namespace =
        Object.prototype.hasOwnProperty.call(imports, item.module) && imports[item.module]
      var value =
        namespace &&
        Object.prototype.hasOwnProperty.call(namespace, item.name) &&
        namespace[item.name]
      var valid =
        (item.kind === 'function' && typeof value === 'function') ||
        (item.kind === 'memory' && value instanceof WebAssembly.Memory) ||
        (item.kind === 'table' && value instanceof WebAssembly.Table) ||
        (item.kind === 'global' &&
          (value instanceof WebAssembly.Global || typeof value === 'number'))
      if (!valid) throw new Error('invalid Gif import: ' + item.module + '.' + item.name)
    })
    var exported = WebAssembly.Module.exports(compiledModule)
    ;['__wasm_apply_data_relocs', 'peach_gif_abi'].forEach(function (name) {
      if (
        !exported.some(function (item) {
          return item.name === name && item.kind === 'function'
        })
      ) {
        throw new Error('missing Gif export: ' + name)
      }
    })
    var constructors = exported.filter(function (item) {
      return item.name === '__wasm_call_ctors'
    })
    if (constructors.length && constructors[0].kind !== 'function') {
      throw new Error('invalid Gif constructors')
    }
    var tableStart = wasmTable.length
    var tableBase = Math.ceil(tableStart / tableAlign) * tableAlign
    var tableEnd = tableBase + tableSize
    if (tableEnd > 0xffffffff) throw new Error('invalid side table size')
    var allocation = 0
    var memoryBase
    var instance
    try {
      allocation = Module['_malloc'](memorySize + memoryAlign)
      if (!allocation) throw new Error('Gif memory allocation failed')
      memoryBase = Math.ceil(allocation / memoryAlign) * memoryAlign
      if (memoryBase + memorySize > HEAPU8.length)
        throw new Error('invalid Gif allocation')
      HEAPU8.fill(0, memoryBase, memoryBase + memorySize)
      wasmTable.grow(tableEnd - tableStart)
      env['__memory_base'] = memoryBase
      env['__table_base'] = tableBase
      instance = new WebAssembly.Instance(compiledModule, imports)
      var exports = instance.exports
      exports['__wasm_apply_data_relocs']()
      if (exports['__wasm_call_ctors']) exports['__wasm_call_ctors']()
      if (Module['_peach_gif_install'](exports['peach_gif_abi']()) !== 0) {
        throw new Error('invalid or duplicate native Gif ABI')
      }
    } catch (error) {
      // wasm tables cannot shrink; remove references to a rejected instance.
      for (var index = tableStart; index < wasmTable.length; index++) {
        wasmTable.set(index, null)
      }
      if (allocation) Module['_free'](allocation)
      throw error
    }
    gifInstance = instance
    return Module
  }))
}
