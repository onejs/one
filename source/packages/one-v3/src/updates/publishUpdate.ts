import { createHash, createPrivateKey, randomUUID, sign } from 'node:crypto'
import { mkdir, mkdtemp, readFile, rm, writeFile } from 'node:fs/promises'
import { dirname, join, resolve } from 'node:path'
import { bunExecutable } from '@one/bundler/bun-process'
import { removeRetrying } from '@one/bundler/host-files'
import { bunEngineRoot } from '@one/native-engine/bun-engine'
import { buildCoreAppRelease, buildCoreModuleSource } from '@one/native-engine/bundle-app'
import { jsonArray, jsonObject, jsonRecord, jsonString } from '@one/native-engine/json'
import { generateAndroidApp, generateIOSApp } from '../build/iosApp'
import {
  iosModuleUpdate,
  moduleContractHash,
  type IOSModuleContract,
} from './iosModuleUpdates'
import type { OneUpdatesManifest } from './contract'

function isModuleContract(value: unknown): value is IOSModuleContract {
  return (
    jsonObject(value) &&
    jsonString(value.app) &&
    jsonRecord(value.define, jsonString) &&
    jsonRecord(
      value.modules,
      (module): module is IOSModuleContract['modules'][string] =>
        jsonObject(module) &&
        jsonString(module.hash) &&
        jsonArray(module.imports, jsonString),
    )
  )
}

export async function publishUpdate({
  target,
  root,
  out,
  signingKey,
  metadata,
  contract,
  dependencyRoot,
}: {
  target: 'ios' | 'android'
  root: string
  out: string
  signingKey: string
  metadata: OneUpdatesManifest['metadata']
  // the installed build's module contract; with it, an update ships only the
  // modules that changed as source and the rest of the app stays compiled
  contract?: string
  dependencyRoot?: string
}) {
  const key = createPrivateKey(await readFile(signingKey))
  const sourceAsset = (path: string, source: string) => {
    const hash = createHash('sha256').update(source).digest('base64url')
    return { path, hash, url: `assets/${hash}.js` }
  }
  if (key.asymmetricKeyType !== 'ed25519')
    throw new Error('the update signing key must be an Ed25519 private key')
  const destination = resolve(out)
  await mkdir(dirname(destination), { recursive: true })
  const work = await mkdtemp(join(dirname(destination), '.one-update-'))
  try {
    root = resolve(root)
    const write = async (
      manifest: OneUpdatesManifest & { format: string } & (
          | { applicationId: string }
          | { bundleIdentifier: string }
        ),
      code: string,
      modules: { code: string; asset: OneUpdatesManifest['launchAsset'] } | undefined,
      maps: Record<string, string>,
    ) => {
      const bytes = Buffer.from(JSON.stringify(manifest))
      const manifestHash = createHash('sha256').update(bytes).digest('base64url')
      await mkdir(destination)
      try {
        await mkdir(join(destination, 'assets'))
        await writeFile(join(destination, manifest.launchAsset.url), code)
        if (modules) await writeFile(join(destination, modules.asset.url), modules.code)
        await writeFile(
          join(destination, 'assets', `${manifestHash}.sig`),
          sign(null, bytes, key),
        )
        await writeFile(join(destination, 'manifest.json'), bytes)
      } catch (error) {
        await rm(destination, { recursive: true, force: true })
        throw error
      }
      // the source maps stay beside the update, not in what the update host serves
      const sourceMaps = join(`${destination}.sourcemaps`, manifest.id)
      await mkdir(sourceMaps, { recursive: true })
      await Promise.all(
        Object.entries(maps).map(([name, map]) =>
          writeFile(join(sourceMaps, `${name}.map`), map),
        ),
      )
      return { ...manifest, sourceMaps }
    }
    if (target === 'android') {
      if (contract) throw new Error('--contract applies to iOS module updates')
      // the app graph reads the selected platform and mode from the environment
      process.env.NODE_ENV = 'production'
      process.env.ONE_PLATFORM = 'android'
      const { options, routerRoot, androidUpdates } = await generateAndroidApp(root, work)
      const app = options.native === false ? undefined : options.native?.app
      const runtimeVersion = app?.updates?.runtimeVersion
      const applicationId = app?.android?.applicationId
      if (!runtimeVersion || !applicationId || !androidUpdates)
        throw new Error(
          'set native.app.updates.url, native.app.updates.runtimeVersion and native.app.android.applicationId',
        )
      const release = await buildCoreAppRelease({
        root,
        entry: androidUpdates,
        bun: bunExecutable,
        output: work,
        platform: 'android',
        routerRoot,
        oneOptions: options,
        dependencyRoot,
      })
      const launchAsset = sourceAsset('app.js', release.code)
      return write(
        {
          id: randomUUID(),
          createdAt: new Date().toISOString(),
          runtimeVersion,
          applicationId,
          format: 'one-android-source-v1',
          launchAsset,
          assets: [],
          metadata,
        },
        release.code,
        undefined,
        { 'app.js': release.map },
      )
    }
    const { entry, options, routerRoot, moduleUpdates } = await generateIOSApp(
      root,
      work,
      {
        moduleSource: true,
      },
    )
    const app = options.native === false ? undefined : options.native?.app
    const runtimeVersion = app?.updates?.runtimeVersion
    const bundleIdentifier = app?.ios?.bundleId
    if (!runtimeVersion || !bundleIdentifier || !moduleUpdates)
      throw new Error(
        'set native.app.updates.url, native.app.updates.runtimeVersion and native.app.ios.bundleId',
      )
    const bun = dependencyRoot
      ? bunExecutable
      : join(await bunEngineRoot('ios/iphoneos'), 'bun')
    const input = {
      root,
      entry: moduleUpdates.app,
      bun,
      output: work,
      platform: 'ios',
      routerRoot,
      oneOptions: options,
      dependencyRoot,
    } satisfies Parameters<typeof buildCoreAppRelease>[0]
    const release = await buildCoreAppRelease(input)
    let installed: { contract: IOSModuleContract; hash: string } | undefined
    if (contract) {
      const bytes = await readFile(contract, 'utf8')
      const parsed: unknown = JSON.parse(bytes)
      if (!isModuleContract(parsed))
        throw new Error(`Invalid module update contract: ${contract}`)
      installed = { contract: parsed, hash: moduleContractHash(bytes) }
    }
    // compared as the binary compiled it: from the boot module, whose graph decides
    // generated modules such as SDK facades, and with assets bundled, so an
    // unchanged module matches the binary's
    const update =
      installed &&
      iosModuleUpdate(
        (await buildCoreAppRelease({ ...input, entry }, new Map())).aot,
        root,
        moduleUpdates,
        installed.contract,
      )
    const code = release.code
    // a binary with the installed contract runs only the changed modules as
    // source; any other binary on this runtime runs the whole-app source
    let modules: { contract: string; code: string; map: string } | undefined
    if (installed && update) {
      const source = await buildCoreModuleSource(input, update.embeddedModule)
      const imports = update.order
        .filter((key) => Object.hasOwn(source.imports, key))
        .map((key) => [key, source.imports[key]])
      modules = {
        contract: installed.hash,
        // the wrapper shares only the bundle prefix's first line, so the source map still holds
        code: `({imports:${JSON.stringify(imports)},load:${source.code}\n})`,
        map: source.map,
      }
      console.log(
        `module update: ${update.sourceModules} modules as source, ${update.compiledModules} compiled`,
      )
    } else if (contract) {
      console.log('the change reaches the app root, so it updates the whole app')
    }
    const launchAsset = sourceAsset('app.js', code)
    const moduleAsset = modules && sourceAsset('modules.js', modules.code)
    return write(
      {
        id: randomUUID(),
        createdAt: new Date().toISOString(),
        runtimeVersion,
        bundleIdentifier,
        format: 'one-ios-source-v1',
        launchAsset,
        ...(modules && moduleAsset
          ? { modules: { contract: modules.contract, asset: moduleAsset } }
          : {}),
        assets: [],
        metadata,
      },
      code,
      modules && moduleAsset && { code: modules.code, asset: moduleAsset },
      { 'app.js': release.map, ...(modules && { 'modules.js': modules.map }) },
    )
  } finally {
    await removeRetrying(work, { recursive: true, force: true })
  }
}
