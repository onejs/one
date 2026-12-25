import { execFileSync } from 'node:child_process'
import { createHash } from 'node:crypto'
import { readFileSync, readdirSync, writeFileSync } from 'node:fs'
import { homedir } from 'node:os'
import { basename, extname, join } from 'node:path'
import { downloadVerifiedFile } from '@one/native-engine/verified-download'
import { storedModule } from '../build/store'
import { androidServicesGradle, servicesGradleVersion } from './gradle'
import { isAndroidServiceLock, type AndroidServiceLock } from './runtime'

// Gradle resolves each combination independently because shared versions can differ.
export async function resolveAndroidServices(
  dependencies: readonly string[],
  hostLibraries: readonly string[],
  lockSubsets = false,
) {
  if (!dependencies.length)
    return { libraries: [...hostLibraries], serviceLock: { files: [], groups: {} } }
  const groups = lockSubsets
    ? dependencies
        .reduce<string[][]>(
          (sets, module) => [...sets, ...sets.map((set) => [...set, module])],
          [[]],
        )
        .slice(1)
    : [dependencies]
  const project = `
repositories { google(); mavenCentral() }
// a kotlin multiplatform library links its android variant, else its jvm one, as
// the kotlin android plugin selects them
class AndroidAcceptsJvm implements AttributeCompatibilityRule<String> {
    void execute(CompatibilityCheckDetails<String> details) {
        if (details.consumerValue == 'androidJvm' && details.producerValue == 'jvm') details.compatible()
    }
}
def platform = Attribute.of('org.jetbrains.kotlin.platform.type', String)
dependencies.attributesSchema.attribute(platform).compatibilityRules.add(AndroidAcceptsJvm)
def groups = ${JSON.stringify(groups)}
def configs = groups.withIndex().collect { modules, index ->
    def config = configurations.create("oneServices$index") {
        attributes {
            attribute(Usage.USAGE_ATTRIBUTE, objects.named(Usage, Usage.JAVA_RUNTIME))
            attribute(Category.CATEGORY_ATTRIBUTE, objects.named(Category, Category.LIBRARY))
            attribute(platform, 'androidJvm')
        }
    }
    modules.each { dependencies.add(config.name, it) }
    config
}
tasks.register('stageServices', Sync) {
    from configs.last()
    into layout.projectDirectory.dir('runtime')
    outputs.file("services.json")
    doLast {
        def files = []
        def indexes = [:]
        def selections = [:]
        configs.eachWithIndex { config, index ->
            def repos = config.incoming.resolutionResult.allComponents.collectEntries {
                [(it.id): it.repositoryName]
            }
            def entries = config.incoming.artifacts.artifacts.toList().sort { it.file.name }
            selections[groups[index].join(',')] = entries.collect { artifact ->
                def id = artifact.id.componentIdentifier
                def input = artifact.file
                if (!indexes.containsKey(input)) {
                    def repo = repositories.getByName(repos[id]).url
                    def ext = input.name.tokenize('.').last()
                    def path = id.group.replace('.', '/') + '/' + id.module + '/' + id.version
                    def url = "$repo$path/$id.module-$id.version.$ext"
                    def digest = java.security.MessageDigest.getInstance('SHA-256').digest(input.bytes)
                    indexes[input] = files.size()
                    files << [name: input.name, url: url.toString(), sha256: digest.encodeHex().toString()]
                }
                indexes[input]
            }.unique()
        }
        file('services.json').text = groovy.json.JsonOutput.toJson([files: files, groups: selections])
    }
}
`
  const key = createHash('sha256')
    .update(servicesGradleVersion)
    .update(project)
    .digest('hex')
  const resolution = await storedModule(
    'one-android-service-libraries',
    key,
    ['files', 'locks'],
    async (directory) => {
      writeFileSync(
        join(directory, 'settings.gradle'),
        "rootProject.name = 'one-android-services'\n",
      )
      writeFileSync(join(directory, 'build.gradle'), project)
      const [java, ...gradle] = await androidServicesGradle()
      execFileSync(
        java,
        [
          ...gradle,
          '--no-daemon',
          '--max-workers',
          process.env.TM_EXEC_CPU_CORES ?? '8',
          '-p',
          directory,
          'stageServices',
        ],
        { stdio: 'inherit', windowsHide: true },
      )
      return {
        locks: [join(directory, 'services.json')],
        files: readdirSync(join(directory, 'runtime'))
          .sort()
          .map((file) => join(directory, 'runtime', file)),
      }
    },
  )
  const serviceLock: unknown = JSON.parse(readFileSync(resolution.locks[0]!, 'utf8'))
  if (!isAndroidServiceLock(serviceLock))
    throw new Error('Invalid Android service resolution')
  return { libraries: mergeLibraries(hostLibraries, resolution.files), serviceLock }
}

export async function androidServiceLibraries(
  dependencies: readonly string[],
  hostLibraries: readonly string[],
  lock: AndroidServiceLock,
) {
  if (!dependencies.length) return [...hostLibraries]
  const key = dependencies.join(',')
  const group = lock.groups[key]
  if (!group?.length) throw new Error('No Android service resolution for ' + key)
  const cache = join(process.env.ONE_HOME || join(homedir(), '.one'), 'native/maven')
  const downloads = new Map(
    group.map((index) => {
      const file = lock.files[index]
      if (!file) throw new Error('Invalid Android service file reference ' + index)
      return [join(cache, file.sha256, file.name), file] as const
    }),
  )
  const libraries = mergeLibraries(hostLibraries, [...downloads.keys()])
  await Promise.all(
    libraries.map(async (destPath) => {
      const file = downloads.get(destPath)
      if (file) await downloadVerifiedFile({ ...file, destPath, label: file.name })
    }),
  )
  return libraries
}

function mergeLibraries(hostLibraries: readonly string[], resolved: string[]) {
  // a library both sides hold links once at the newer version, as gradle resolves it
  // (a name two host files share may name two groups, so both stay)
  const installed = Map.groupBy(hostLibraries, (file) => artifact(file).name)
  const replaced = new Set<string>()
  const added = resolved.filter((file) => {
    const hosts = installed.get(artifact(file).name)
    if (!hosts) return true
    const [host] = hosts
    if (
      hosts.length > 1 ||
      extname(host!) !== extname(file) ||
      !newer(artifact(file).version, artifact(host!).version)
    )
      return false
    replaced.add(host!)
    return true
  })
  // guava carries the classes of the standalone listenablefuture jar
  const guava = added.some((file) => /^guava-\d.*\.jar$/.test(basename(file)))
  return [
    ...hostLibraries.filter(
      (file) =>
        !replaced.has(file) && (!guava || basename(file) !== 'listenablefuture-1.0.jar'),
    ),
    ...added,
  ]
}

// host archives may be unversioned (name-release.aar) or numbered by an installed
// runtime (12-name-1.0.aar), and kotlin multiplatform splits name the same
// classes name-jvm or name-android
function artifact(file: string) {
  const name = basename(file).replace(/^\d+-/, '')
  const [, artifact = name, version] =
    /^(.+?)(?:-jvm|-android)?(?:-(\d[^/]*)|-release)?\.(?:aar|jar)$/.exec(name) ?? []
  return { name: artifact, version }
}

function newer(candidate: string | undefined, installed: string | undefined) {
  if (!candidate || !installed) return false
  const parts = (version: string) => version.split(/[.-]/).map(Number)
  const [left, right] = [parts(candidate), parts(installed)]
  for (let index = 0; index < Math.max(left.length, right.length); index++) {
    const [a = 0, b = 0] = [left[index], right[index]]
    if (Number.isNaN(a) || Number.isNaN(b)) return false
    if (a !== b) return a > b
  }
  return false
}
