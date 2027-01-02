import { execFileSync } from 'node:child_process'
import { createHash } from 'node:crypto'
import {
  constants,
  copyFileSync,
  existsSync,
  lstatSync,
  mkdirSync,
  readFileSync,
  readdirSync,
  readlinkSync,
  renameSync,
  rmSync,
  symlinkSync,
  writeFileSync,
} from 'node:fs'
import { basename, dirname, join, relative } from 'node:path'
import { withKernelLock } from '../../../../scripts/lib/kernel-lock'
import { swiftPackagesBridge } from '../native/one-service-inputs'
import {
  incrementalSwiftObjects,
  linkSwiftObjects,
  swiftModuleSuffixes,
  swiftObjectsFormat,
} from './swift-incremental'
import { relocate, swiftCompilerFlags, type SwiftToolchain } from './swift-module'

const moduleName = 'PeachOneControls'

function swiftUIDependencies(objects: readonly string[]) {
  const definitions = new Map<string, string>()
  const imports = new Map<string, string[]>()
  const output = execFileSync('xcrun', ['nm', '-P', '-g', ...objects], {
    encoding: 'utf8',
    maxBuffer: 64 * 1024 * 1024,
  })
  let object = ''
  for (const line of output.split('\n')) {
    if (line.endsWith('.o:')) {
      object = line.slice(0, -1)
      imports.set(object, [])
    } else if (line && object) {
      const [symbol, type] = line.split(' ')
      if (!symbol || !type) continue
      if (type === 'U') imports.get(object)!.push(symbol)
      else definitions.set(symbol, object)
    }
  }
  const dependencies = new Set<string>()
  const users = new Map<string, Set<string>>()
  for (const [object, symbols] of imports) {
    for (const symbol of symbols) {
      if (symbol.includes('7SwiftUI') || symbol.includes('11SwiftUICore'))
        dependencies.add(object)
      const provider = definitions.get(symbol)
      if (!provider || provider === object) continue
      let dependents = users.get(provider)
      if (!dependents) users.set(provider, (dependents = new Set()))
      dependents.add(object)
    }
  }
  for (const object of dependencies)
    for (const user of users.get(object) ?? []) dependencies.add(user)
  return dependencies
}

export async function swiftControls(
  toolchain: SwiftToolchain,
  version: string,
  slots: number,
  directory: string,
  sources: string[],
  flags: string[],
  deferredSources: ReadonlyMap<string, readonly string[]> = new Map(),
  serviceSources?: ReadonlySet<string>,
  deferSwiftUI = false,
) {
  const object = join(directory, moduleName + '.o')
  const swiftUI = deferSwiftUI ? join(directory, 'OneSwiftUI-deferred.o') : undefined
  const serviceArchive = serviceSources && join(directory, 'libOneSwiftServices.a')
  const deferredObjects = Object.fromEntries(
    [...deferredSources.keys()].map((name) => [
      name,
      join(directory, name + '-deferred.o'),
    ]),
  )
  const result = { object, deferredObjects, serviceArchive, swiftUI }
  const receipt = object + '.inputs'
  const key = basename(directory)
  if (
    existsSync(receipt) &&
    existsSync(object) &&
    (!serviceArchive || existsSync(serviceArchive)) &&
    (!swiftUI || existsSync(swiftUI)) &&
    Object.values(deferredObjects).every(existsSync) &&
    readFileSync(receipt, 'utf8') === key
  )
    return result

  const sdkSettings = readFileSync(join(toolchain.sdkPath, 'SDKSettings.json'), 'utf8')
  const compiler = swiftCompilerFlags(toolchain, '-Osize')
  const serviceFiles = readdirSync(join(directory, 'nitro-services/generated'), {
    recursive: true,
    encoding: 'utf8',
  }).sort()
  const variant = createHash('sha256')
    .update(
      JSON.stringify([
        swiftObjectsFormat,
        version,
        sdkSettings,
        compiler,
        Boolean(serviceSources),
        serviceFiles,
        flags.map((flag) => relocate(flag, directory, '.')),
      ]),
    )
    .digest('hex')
    .slice(0, 16)
  // the Swift driver records absolute source and dependency paths across content-addressed builds
  const state = join(dirname(directory), 'swift-controls-state', variant)
  // state holds absolute paths, so its location is part of what it was built for
  // the controls import these modules, compiled beside them before
  const importedModules = ['NitroModules', 'OneSwiftPackages']
  const interop = createHash('sha256').update(state)
  for (const name of importedModules)
    interop.update('\0').update(readFileSync(join(directory, name + '.o.inputs')))
  const inputs = [
    'PeachSwiftIncludes.h',
    'OneServiceIncludes.h',
    ...[
      'node_modules',
      'host',
      'nitro-include',
      'nitro-services/generated',
      swiftPackagesBridge,
    ].flatMap((folder) =>
      readdirSync(join(directory, folder), { recursive: true, encoding: 'utf8' }).map(
        (file) => join(folder, file),
      ),
    ),
  ]
    .sort()
    .flatMap<{ file: string; link?: string }>((file) => {
      // one compiles these translation units separately from the clang module swift imports.
      if (file.endsWith('.swift') || /^node_modules\/one\/ios\/.*\.mm$/.test(file))
        return []
      const source = join(directory, file)
      const stat = lstatSync(source)
      if (stat.isSymbolicLink()) {
        const link = readlinkSync(source)
        interop
          .update(file)
          .update('\0')
          .update(relocate(link, directory, '.'))
        return [{ file, link: relocate(link, directory, state) }]
      }
      if (!stat.isFile()) return []
      const bytes = readFileSync(source)
      interop
        .update(file)
        .update('\0')
        .update(
          bytes.includes(directory + '/')
            ? bytes.toString().replaceAll(directory + '/', './')
            : bytes,
        )
      return [{ file }]
    })
  const interopKey = interop.digest('hex')

  await withKernelLock(state + '.lock', async () => {
    const interopReceipt = join(state, 'interop.inputs')
    if (
      !existsSync(interopReceipt) ||
      readFileSync(interopReceipt, 'utf8') !== interopKey
    ) {
      rmSync(state, { recursive: true, force: true })
      for (const { file, link } of inputs) {
        const target = join(state, file)
        mkdirSync(dirname(target), { recursive: true })
        if (link) symlinkSync(link, target)
        else {
          const bytes = readFileSync(join(directory, file))
          if (bytes.includes(directory + '/'))
            writeFileSync(
              target,
              bytes.toString().replaceAll(directory + '/', state + '/'),
            )
          else writeFileSync(target, bytes)
        }
      }
      for (const name of importedModules)
        for (const suffix of swiftModuleSuffixes)
          copyFileSync(join(directory, name + suffix), join(state, name + suffix))
      writeFileSync(interopReceipt, interopKey)
    }

    const started = performance.now()
    const { prefix, files, rebuilt } = await incrementalSwiftObjects(
      toolchain,
      state,
      moduleName,
      [...new Set(sources)].map((source) => ({
        source,
        file: source.startsWith(directory + '/')
          ? relative(directory, source)
          : join('engine', basename(source)),
      })),
      flags.map((flag) => relocate(flag, directory, state)),
      '-Osize',
      slots,
    )
    console.log(
      `iOS ${toolchain.sdk}: compile Swift controls (${rebuilt}/${files.length} files) in ${((performance.now() - started) / 1000).toFixed(2)}s`,
    )

    const deferredInputs = new Set([...deferredSources.values()].flat())
    const base = files.filter(
      ({ source }) => !deferredInputs.has(source) && !serviceSources?.has(source),
    )
    const swiftUIObjects = swiftUI
      ? swiftUIDependencies(base.map(({ object }) => object))
      : undefined
    const partitions = [
      {
        destination: object,
        members: base.filter(({ object }) => !swiftUIObjects?.has(object)),
      },
      ...(swiftUI && swiftUIObjects
        ? [
            {
              destination: swiftUI,
              members: base.filter(({ object }) => swiftUIObjects.has(object)),
            },
          ]
        : []),
      ...[...deferredSources].map(([name, sources]) => {
        const members = files.filter(({ source }) => sources.includes(source))
        if (members.length !== sources.length)
          throw new Error('missing deferred Swift control source for ' + name)
        return { destination: deferredObjects[name], members }
      }),
    ]
    for (const { destination, members } of partitions) {
      const linked = join(state, basename(destination))
      await linkSwiftObjects(
        toolchain,
        linked,
        members.map(({ object }) => object),
      )
      copyFileSync(linked, destination, constants.COPYFILE_FICLONE)
    }
    if (serviceArchive) {
      const linked = join(state, basename(serviceArchive))
      const list = linked + '.inputs.txt'
      const members = files.filter(
        ({ source }) => serviceSources?.has(source) && !deferredInputs.has(source),
      )
      writeFileSync(list, members.map(({ object }) => object).join('\n') + '\n')
      await toolchain.run('xcrun', [
        '--sdk',
        toolchain.sdk,
        'libtool',
        '-static',
        '-filelist',
        list,
        '-o',
        linked,
      ])
      copyFileSync(linked, serviceArchive, constants.COPYFILE_FICLONE)
    }
    for (const suffix of swiftModuleSuffixes)
      copyFileSync(prefix + suffix, join(directory, moduleName + suffix))
    writeFileSync(receipt + '.tmp', key)
    renameSync(receipt + '.tmp', receipt)
  })
  return result
}
