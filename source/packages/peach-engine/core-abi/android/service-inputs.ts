import { execFileSync } from 'node:child_process'
import { createHash } from 'node:crypto'
import { mkdirSync, readdirSync, writeFileSync } from 'node:fs'
import { basename, join } from 'node:path'
import { storedModule } from '../build/store'

export const firebaseMessaging = 'com.google.firebase:firebase-messaging:25.0.1'
export const genaiPrompt = 'com.google.mlkit:genai-prompt:1.0.0-beta4'

export async function androidServiceLibraries(
  dependencies: readonly string[],
  hostLibraries: string[],
) {
  const project = `
repositories { google(); mavenCentral() }
configurations { oneServices }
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
      execFileSync(
        'gradle',
        [
          '--no-daemon',
          '--max-workers',
          process.env.TM_EXEC_CPU_CORES ?? '8',
          '-p',
          directory,
          'stageServices',
        ],
        { stdio: 'inherit' },
      )
      return {
        files: readdirSync(join(directory, 'runtime'))
          .sort()
          .map((file) => 'runtime/' + file),
      }
    },
  )
  const artifact = (file: string) =>
    basename(file).replace(/(?:-jvm)?-\d[^/]*\.(aar|jar)$/, '')
  const installed = new Set(hostLibraries.map(artifact))
  return resolution.files
    .filter((file) => !installed.has(artifact(file)))
    .map((file) => join(resolution.directory, file))
}
