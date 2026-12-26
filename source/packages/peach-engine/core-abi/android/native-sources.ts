import { spawn } from 'node:child_process'
import { createHash } from 'node:crypto'
import {
  constants,
  copyFileSync,
  mkdirSync,
  mkdtempSync,
  readFileSync,
  readdirSync,
  renameSync,
  rmSync,
  writeFileSync,
} from 'node:fs'
import { createRequire } from 'node:module'
import { basename, dirname, extname, join, relative, resolve } from 'node:path'
import { fileURLToPath } from 'node:url'
import { linkFile, removeRetrying } from '@one/bundler/host-files'
import { leavesFolder, posixSeparators } from '@one/bundler/host-paths'
import {
  kotlinSourceId,
  nativeSourceContract,
  renderKotlinSourceGlue,
} from '@one/bundler/native-source-contract'
import { oneNativeSources } from '../../../one-native-engine/src/serviceGraph'
import { hashFileBytes } from '../build/file-hash'
import { hashTree, storedModule } from '../build/store'
import { readZipEntry, readZipFile } from '../build/zip'
import { androidControlSources, stageAndroidControlSources } from './control-sources'
import { androidServicesGradle, servicesGradleVersion } from './gradle'
import { androidBuildTools, androidSdk } from './sdk'
import type { AndroidModuleInputs } from '@one/bundler/android-modules'

const archiveName = 'native-sources-release.aar'
export const androidModuleArchiveDirectory = 'android-app-modules'

interface KotlinSource {
  file: string
  sourceId: string
  contractHash: string
  modules: string[]
  views: string[]
}

// the generated entry the runtime calls: one fixed root-package object,
// beside the glue it constructs, resolves every authored source without
// reflecting on per-source class names.
function registrySource(sources: KotlinSource[], standalone: boolean) {
  const unknown = (what: string) => `else -> error("${what} $sourceId")`
  const lookup = (kind: 'modules' | 'views', prefix: string, what: string) => [
    ...sources
      .filter((source) => source[kind].length > 0)
      .map(
        (source) =>
          `                ${JSON.stringify(source.sourceId)} -> ${prefix}_${source.sourceId}()`,
      ),
    `                ${unknown(what)}`,
  ]
  return [
    ...(standalone
      ? [
          'package dev.onejs.one.app',
          '',
          'import androidx.fragment.app.FragmentActivity',
          'import dev.onejs.one.source.OneNativeSourceEvents',
          'import java.util.function.BiConsumer',
          'import kotlinx.coroutines.CancellationException',
          'import kotlinx.coroutines.cancel',
          ...sources.map((source) => `import OneNativeSource_${source.sourceId}`),
        ]
      : [
          'import dev.onejs.one.OneNativeSourceViewDispatch',
          'import dev.onejs.one.app.OneAppNativeSourceRegistry',
          'import dev.onejs.one.app.OneAppNativeSourceReply',
        ]),
    'import androidx.annotation.Keep',
    'import dev.onejs.one.OneNativeSourceDispatch',
    'import kotlinx.coroutines.CoroutineScope',
    'import kotlinx.coroutines.Dispatchers',
    'import kotlinx.coroutines.SupervisorJob',
    'import kotlinx.coroutines.launch',
    '',
    '@Keep',
    standalone
      ? 'class OneAppNativeSources(private val activity: FragmentActivity, private val emitter: BiConsumer<String, String>) {'
      : 'object OneAppNativeSources : OneAppNativeSourceRegistry {',
    '    private val main by lazy { CoroutineScope(SupervisorJob() + Dispatchers.Main.immediate) }',
    '    private val dispatchers = HashMap<String, OneNativeSourceDispatch>()',
    ...(standalone
      ? [
          '    init {',
          '        OneAppContext.applicationContext = activity.applicationContext',
          '        OneAppContext.currentActivity = activity',
          '        OneNativeSourceEvents.sink.set(emitter)',
          '    }',
          '',
          '    fun close() {',
          '        OneNativeSourceEvents.sink.compareAndSet(emitter, null)',
          '        if (OneAppContext.currentActivity === activity) OneAppContext.currentActivity = null',
          '        main.cancel()',
          '    }',
        ]
      : [
          '    private val viewDispatchers = HashMap<String, OneNativeSourceViewDispatch>()',
          '',
          `    override val sourceIds: List<String> = listOf(${sources.map((source) => JSON.stringify(source.sourceId)).join(', ')})`,
          '',
          '    override fun contractHash(sourceId: String): String = when (sourceId) {',
          ...sources.map(
            (source) =>
              `        ${JSON.stringify(source.sourceId)} -> ${JSON.stringify(source.contractHash)}`,
          ),
          `        ${unknown('unknown Kotlin source')}`,
          '    }',
          '',
          '    override fun views(sourceId: String): OneNativeSourceViewDispatch = synchronized(viewDispatchers) {',
          '        viewDispatchers.getOrPut(sourceId) {',
          '            when (sourceId) {',
          ...lookup(
            'views',
            'OneNativeSourceViews',
            'no public @Composable in Kotlin source',
          ),
          '            }',
          '        }',
          '    }',
        ]),
    '',
    `    ${standalone ? 'private' : 'override'} fun dispatch(sourceId: String): OneNativeSourceDispatch = synchronized(dispatchers) {`,
    '        dispatchers.getOrPut(sourceId) {',
    '            when (sourceId) {',
    ...lookup('modules', 'OneNativeSource', 'no OneModule object in Kotlin source'),
    '            }',
    '        }',
    '    }',
    '',
    `    ${standalone ? '' : 'override '}fun call(module: String, method: String, argsJson: String, contractHash: String, reply: OneAppNativeSourceReply) {`,
    '        main.launch {',
    '            val result = try {',
    `                val sourceId = module.substringBefore('.', "")`,
    '                require(sourceId.isNotEmpty()) { "invalid module $module" }',
    '                val dispatcher = dispatch(sourceId)',
    '                if (dispatcher.contractHash != contractHash) {',
    '                    reply.reject("E_NATIVE_SOURCE_REBUILD", "native module $module changed; rebuild the app")',
    '                    return@launch',
    '                }',
    '                dispatcher.call(module, method, argsJson)',
    ...(standalone
      ? [
          '            } catch (cancelled: CancellationException) {',
          '                throw cancelled',
        ]
      : []),
    '            } catch (error: Exception) {',
    '                reply.reject("E_NATIVE_SOURCE", "$module.$method: ${error.message}")',
    '                return@launch',
    '            }',
    '            reply.resolve(result)',
    '        }',
    '    }',
    '}',
    '',
  ].join('\n')
}

// compiles the caller's Kotlin sources with their One glue into one app
// archive for the APK packager. inputs is the native inputs directory the
// One services stage populated; the archive lands in its
// one-native-sources folder.
export async function buildAndroidKotlinSources({
  app,
  sources,
  imported,
  inputs,
  ndk,
  appModules,
  omitRegistry = false,
  installed,
}: {
  app: string
  sources: string[]
  // only imported .kt files get One bridge glue; sibling/helper .kt/.java files compile without contracts
  imported?: readonly string[]
  inputs: string
  ndk: string
  appModules?: AndroidModuleInputs
  // the prebuilt runtime carries no registry class: each app compiles its own
  omitRegistry?: boolean
  // compile only the app's sources against the prebuilt runtime's archives
  installed?: { compileOnly: readonly string[] }
}) {
  if (sources.length === 0 && !appModules) throw new Error('no Kotlin sources to compile')
  if (installed && !appModules)
    throw new Error('an installed Kotlin build needs app module inputs')
  const sdk = androidSdk()
  const root = resolve(app)
  const appRequire = createRequire(join(root, 'package.json'))
  const reactNative = appModules
    ? undefined
    : appRequire('react-native/package.json').version
  const android = oneNativeSources.android
  // the standalone interfaces add the Compose view dispatch; its React Native
  // event module of the same name stays out, as the template provides it
  const interfaces = installed
    ? []
    : [join(android, 'module-api'), join(android, 'services/module-api')].flatMap(
        (directory) =>
          readdirSync(directory, { recursive: true, encoding: 'utf8' })
            .filter(
              (file) =>
                file.endsWith('.kt') &&
                (!appModules ||
                  !posixSeparators(file).endsWith('/source/OneNativeSourceEvents.kt')),
            )
            .sort()
            .map((file) => ({ file, path: join(directory, file) })),
      )
  const services = join(import.meta.dirname, 'services')
  const template = join(import.meta.dirname, 'native-sources')
  if (appModules && !installed) {
    interfaces.push(
      {
        file: 'PlayBilling.kt',
        path: join(android, 'services/kotlin/dev/onejs/store/PlayBilling.kt'),
      },
      { file: 'OnePurchases.kt', path: join(template, 'OnePurchases.kt') },
    )
  }
  const authored = sources.map((file) => resolve(file)).sort()
  const importedSet = new Set(
    (
      imported ??
      appModules?.imported ??
      authored.filter((file) => extname(file) === '.kt')
    ).map((file) => resolve(file)),
  )
  const stagedPath = (file: string) => {
    const path = relative(root, file)
    if (!leavesFolder(path)) return path
    const id = createHash('sha256')
      .update(posixSeparators(file))
      .digest('hex')
      .slice(0, 16)
    return join('external', id, basename(file))
  }
  const generated = new Map<string, string>()
  const compiled: KotlinSource[] = []
  for (const file of authored) {
    if (extname(file) !== '.kt' || !importedSet.has(file)) continue
    const contract = nativeSourceContract(file, readFileSync(file, 'utf8'))
    const sourceId = kotlinSourceId(root, file)
    if (contract.modules.length === 0 && contract.views.length === 0) continue
    const glue = renderKotlinSourceGlue(sourceId, contract)
    generated.set(`OneNativeSource_${sourceId}.kt`, glue.source)
    compiled.push({
      file,
      sourceId,
      contractHash: glue.hash,
      modules: contract.modules.map((module) => module.name),
      views: contract.views.map((view) => view.name),
    })
  }
  // the installed build takes these classes from the prebuilt runtime
  const support = installed
    ? []
    : appModules
      ? ['OneAppContext.kt', 'OneNativeSourceEvents.kt']
      : ['OneAppNativeSourceRegistry.kt']
  for (const file of [...(installed ? [] : ['OneAppNativeSourceReply.kt']), ...support]) {
    generated.set(file, readFileSync(join(template, file), 'utf8'))
  }
  if (!omitRegistry)
    generated.set(
      'OneAppNativeSources.kt',
      registrySource(compiled, appModules !== undefined),
    )
  const hash = createHash('sha256').update(
    JSON.stringify([
      sdk,
      ndk,
      servicesGradleVersion,
      reactNative,
      appModules?.maven,
      !!installed,
    ]),
  )
  hashTree(hash, template)
  for (const path of [
    fileURLToPath(import.meta.url),
    join(services, 'build.gradle'),
    join(services, 'gradle.properties'),
    ...interfaces.map(({ path }) => path),
    ...(appModules?.archives ?? []),
    ...(installed?.compileOnly ?? (appModules ? androidControlSources : [])),
  ]) {
    hashFileBytes(hash.update(path).update('\0'), path)
  }
  for (const file of authored)
    hashFileBytes(hash.update(stagedPath(file)).update('\0'), file)
  for (const [file, source] of generated) hash.update(file).update('\0').update(source)
  const buildInto = async (cache: string) => {
    const [java, ...gradle] = await androidServicesGradle()
    const project = mkdtempSync(join(cache, 'gradle-'))
    try {
      copyFileSync(join(template, 'settings.gradle'), join(project, 'settings.gradle'))
      for (const name of ['build.gradle', 'gradle.properties'])
        copyFileSync(join(services, name), join(project, name))
      const library = join(project, 'native-sources')
      const apiLibrary = join(project, 'one-api')
      const projects = appModules
        ? [[library, installed ? 'app.gradle' : 'standalone.gradle']]
        : [
            [library, 'library.gradle'],
            [apiLibrary, 'api.gradle'],
          ]
      for (const [directory, script] of projects) {
        mkdirSync(join(directory, 'src/main'), { recursive: true })
        copyFileSync(join(template, script), join(directory, 'build.gradle'))
        writeFileSync(join(directory, 'src/main/AndroidManifest.xml'), '<manifest />\n')
      }
      if (appModules) {
        stageLocalArchives(library, appModules)
        if (!installed)
          stageAndroidControlSources(library, join(library, 'authored/controls'))
      }
      if (installed) stageCompileOnlyArchives(project, installed.compileOnly)
      for (const { file, path } of interfaces) {
        const target = appModules
          ? join(library, 'generated', file)
          : join(apiLibrary, 'src/main/java', file)
        mkdirSync(dirname(target), { recursive: true })
        linkFile(path, target, process.platform)
      }
      for (const file of authored) {
        const target = join(library, 'authored', stagedPath(file))
        mkdirSync(dirname(target), { recursive: true })
        linkFile(file, target, process.platform)
      }
      for (const [file, source] of generated) {
        const target = join(library, 'generated', file)
        mkdirSync(dirname(target), { recursive: true })
        writeFileSync(target, source)
      }
      await new Promise<void>((resolve, reject) => {
        const child = spawn(
          java,
          [
            ...gradle,
            '--max-workers',
            process.env.TM_EXEC_CPU_CORES ?? '8',
            '-p',
            project,
            '-PoneAndroidNdk=' + basename(ndk),
            ...(installed
              ? []
              : reactNative === undefined
                ? ['-PoneAndroidControls=true', '-PoneAndroidNamespace=dev.onejs.one']
                : ['-PoneReactNativeVersion=' + reactNative]),
            '-Pandroid.aapt2FromMavenOverride=' + androidBuildTools(sdk).aapt2,
            appModules
              ? ':native-sources:stageRuntime'
              : ':native-sources:assembleRelease',
          ],
          { stdio: 'inherit', windowsHide: true },
        )
        child.on('error', reject)
        child.on('close', (code) => {
          if (code === 0) resolve()
          else reject(new Error(`gradle exited ${code ?? 'null'}`))
        })
      })
      const artifacts = appModules
        ? join(project, 'build/apk-inputs')
        : join(library, 'build/outputs/aar')
      const files = readdirSync(artifacts).sort()
      for (const file of files) renameSync(join(artifacts, file), join(cache, file))
      return { files: files.map((file) => join(cache, file)) }
    } finally {
      await removeRetrying(project, { force: true, recursive: true })
    }
  }
  const directory = join(
    inputs,
    appModules ? androidModuleArchiveDirectory : 'one-native-sources',
  )
  rmSync(directory, { recursive: true, force: true })
  mkdirSync(directory, { recursive: true })
  // a pinned Maven dependency can still select a changing transitive version
  if (installed && appModules?.maven.length) {
    await buildInto(directory)
  } else {
    const { files } = await storedModule(
      'android-native-sources',
      hash.digest('hex'),
      ['files'],
      buildInto,
    )
    for (const file of files)
      copyFileSync(file, join(directory, basename(file)), constants.COPYFILE_FICLONE)
  }
  return { archive: join(directory, archiveName), sources: compiled }
}

// the runtime archives' classes, as the compile-only jars app.gradle reads
function stageCompileOnlyArchives(project: string, archives: readonly string[]) {
  const directory = join(project, 'compile-only')
  mkdirSync(directory, { recursive: true })
  archives.forEach((file, index) => {
    const target = join(directory, `${index}-${basename(file, extname(file))}.jar`)
    if (extname(file) === '.jar') {
      copyFileSync(file, target)
      return
    }
    const archive = readZipFile(file)
    if (!archive.entries.has('classes.jar')) return
    const bytes = readZipEntry(archive, 'classes.jar')
    // a zip with no entries is its 22-byte end record alone
    if (bytes.length > 22) writeFileSync(target, bytes)
  })
}

function stageLocalArchives(library: string, modules: AndroidModuleInputs) {
  const local = modules.archives.map((file, index) => {
    const artifact = 'archive-' + index
    const packaging = extname(file).slice(1)
    const directory = join(
      library,
      'local-archives/dev/onejs/android/local',
      artifact,
      '1',
    )
    mkdirSync(directory, { recursive: true })
    const prefix = join(directory, artifact + '-1')
    copyFileSync(file, prefix + '.' + packaging)
    writeFileSync(
      prefix + '.pom',
      `<project><modelVersion>4.0.0</modelVersion>
  <groupId>dev.onejs.android.local</groupId><artifactId>${artifact}</artifactId>
  <version>1</version><packaging>${packaging}</packaging>
</project>\n`,
    )
    return `dev.onejs.android.local:${artifact}:1`
  })
  writeFileSync(
    join(library, 'dependencies.json'),
    JSON.stringify([...modules.maven, ...local]),
  )
}
