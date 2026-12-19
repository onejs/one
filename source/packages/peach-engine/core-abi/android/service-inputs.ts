import { execFileSync } from 'node:child_process'
import { createHash } from 'node:crypto'
import { mkdirSync, readdirSync, writeFileSync } from 'node:fs'
import { basename, extname, join } from 'node:path'
import { storedModule } from '../build/store'
import { androidServicesGradle } from './gradle'

// the host libraries with the Maven libraries of the services an app links
export async function androidServiceLibraries(
  dependencies: readonly string[],
  hostLibraries: readonly string[],
) {
  if (!dependencies.length) return [...hostLibraries]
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
configurations {
    oneServices {
        attributes {
            attribute(Usage.USAGE_ATTRIBUTE, objects.named(Usage, Usage.JAVA_RUNTIME))
            attribute(Category.CATEGORY_ATTRIBUTE, objects.named(Category, Category.LIBRARY))
            attribute(platform, 'androidJvm')
        }
    }
}
dependencies { ${dependencies.map((module) => `oneServices '${module}'`).join('\n')} }
tasks.register('stageServices', Sync) {
    from configurations.oneServices
    into layout.projectDirectory.dir('runtime')
}
`
  const key = createHash('sha256').update(project).digest('hex')
  const resolution = await storedModule(
    'one-android-service-libraries',
    key,
    ['files'],
    async (directory) => {
      mkdirSync(directory, { recursive: true })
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
        files: readdirSync(join(directory, 'runtime'))
          .sort()
          .map((file) => 'runtime/' + file),
      }
    },
  )
  const resolved = resolution.files.map((file) => join(resolution.directory, file))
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
