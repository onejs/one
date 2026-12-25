import { createHash } from 'node:crypto'
import { existsSync, mkdirSync, mkdtempSync, rmSync } from 'node:fs'
import { homedir } from 'node:os'
import { join } from 'node:path'
import { renameRetrying } from '@one/bundler/host-files'
import { extractZip, openZip } from '../build/zip'

// the Gradle, Android Gradle plugin and Kotlin that React Native 0.88 builds with; its
// Gradle plugin's Kotlin cannot read later Gradle APIs. Gradle is fetched once per machine
const gradleVersion = '9.4.1'
const gradleSha256 = '2ab2958f2a1e51120c326cad6f385153bb11ee93b3c216c5fccebfdfbb7ec6cb'

export type GradleCommand = readonly [string, ...string[]]

export type GradleHost = {
  readonly platform: NodeJS.Platform
  readonly environment: Readonly<Record<string, string | undefined>>
}

const pendingGradle = new Map<string, Promise<GradleCommand>>()

const gradleLauncher = (home: string, version: string) =>
  join(home, 'lib', `gradle-gradle-cli-main-${version}.jar`)

const unreadable = (quote: string, text: string) =>
  new Error(
    `Gradle's launcher cannot read JAVA_OPTS and GRADLE_OPTS: a ${quote} is left open in ${text}`,
  )

// bin/gradle reads them through xargs and echo: blanks part words, either quote takes what it
// encloses as written, a backslash outside quotes the next character, and an empty word is lost
// (https://pubs.opengroup.org/onlinepubs/9799919799/utilities/xargs.html)
function xargsWords(text: string): string[] {
  const words: string[] = []
  let word = ''
  let quote: string | undefined
  const endWord = () => {
    if (word) words.push(word)
    word = ''
  }
  for (let index = 0; index < text.length; index++) {
    const character = text[index]!
    if (quote) {
      if (character === '\n') break
      if (character === quote) quote = undefined
      else word += character
    } else if (character === "'" || character === '"') quote = character
    else if (character === '\\') {
      const escaped = text[++index]
      if (escaped === undefined || escaped === '\n') endWord()
      else word += escaped
    } else if (character === ' ' || character === '\t' || character === '\n') endWord()
    else word += character
  }
  // xargs reports a quote left open, and bin/gradle then starts java without the words after it
  if (quote) throw unreadable(quote, text)
  endWord()
  return words
}

// gradle.bat writes them into java.exe's command line, which the java launcher splits as its next_arg
// does (https://github.com/openjdk/jdk/blob/master/src/java.base/windows/native/libjli/cmdtoargs.c)
function javaLauncherWords(text: string): string[] {
  const words: string[] = []
  let word = ''
  let started = false
  let separator = true
  let quoted = false
  let slashes = 0
  let previous = ''
  for (const character of text) {
    const blank = character === ' ' || character === '\t'
    if (separator && !blank) {
      if (started) words.push(word)
      started = true
      word = ''
      separator = false
      slashes = 0
      previous = ''
    }
    if (character === '"') {
      if (previous === '\\') {
        word += '\\'.repeat(slashes >> 1)
        if (slashes % 2) word += '"'
        else quoted = !quoted
      } else if (previous === '"' && !quoted) {
        quoted = true
        word += '"'
      } else quoted = !quoted
      slashes = 0
    } else if (character === '\\') slashes++
    else {
      if (previous === '\\') word += '\\'.repeat(slashes)
      slashes = 0
      if (!blank || quoted) word += character
      else separator = true
    }
    previous = character
  }
  // gradle.bat's own words follow them, so a quote left open would take those in
  if (quoted) throw unreadable('"', text)
  if (started) words.push(previous === '\\' ? word + '\\'.repeat(slashes) : word)
  return words
}

// both launchers set JAVA_OPTS and GRADLE_OPTS on one line, a blank between them
const launcherOptions = ({ platform, environment }: GradleHost) =>
  (platform === 'win32' ? javaLauncherWords : xargsWords)(
    `${environment.JAVA_OPTS ?? ''} ${environment.GRADLE_OPTS ?? ''}`,
  )

// the java command a distribution's bin/gradle and bin/gradle.bat both run, started without
// them: a shell script and a batch file each run on one family of hosts only
export function gradleCommand(
  home: string,
  version: string,
  host: GradleHost,
): GradleCommand {
  const { JAVA_HOME } = host.environment
  return [
    JAVA_HOME ? join(JAVA_HOME, 'bin', 'java') : 'java',
    '-Xmx64m',
    '-Xms64m',
    '-javaagent:' +
      join(home, 'lib', 'agents', `gradle-instrumentation-agent-${version}.jar`),
    ...launcherOptions(host),
    '-Dorg.gradle.appname=gradle',
    '-jar',
    gradleLauncher(home, version),
  ]
}

// the services build's Android Gradle plugin needs Gradle 9.5, newer than the
// version React Native's Kotlin plugin builds with
export const servicesGradleVersion = '9.5.0'
export const androidServicesGradle = () =>
  androidGradle(
    servicesGradleVersion,
    '553c78f50dafcd54d65b9a444649057857469edf836431389695608536d6b746',
  )

export function androidGradle(version = gradleVersion, sha256 = gradleSha256) {
  const key = `${version}:${sha256}`
  const inflight = pendingGradle.get(key)
  if (inflight) return inflight
  const host = { platform: process.platform, environment: process.env }
  const promise = (async () => {
    const cache = join(process.env.ONE_HOME || join(homedir(), '.one'), 'native/gradle')
    const home = join(cache, 'gradle-' + version)
    const launcher = gradleLauncher(home, version)
    if (existsSync(launcher)) return gradleCommand(home, version, host)
    const name = `gradle-${version}-bin.zip`
    const response = await fetch('https://services.gradle.org/distributions/' + name)
    if (!response.ok) throw new Error(`Could not download ${name}: ${response.status}`)
    const bytes = Buffer.from(await response.arrayBuffer())
    if (createHash('sha256').update(bytes).digest('hex') !== sha256)
      throw new Error(name + ' failed its checksum')
    mkdirSync(cache, { recursive: true })
    const staging = mkdtempSync(join(cache, '.gradle-'))
    try {
      extractZip(openZip(bytes, name), staging)
      try {
        await renameRetrying(join(staging, 'gradle-' + version), home)
      } catch (error) {
        if (!existsSync(launcher)) throw error
      }
    } finally {
      rmSync(staging, { recursive: true, force: true })
    }
    return gradleCommand(home, version, host)
  })().finally(() => {
    pendingGradle.delete(key)
  })
  pendingGradle.set(key, promise)
  return promise
}
