import { expect, test } from 'bun:test'
import { join } from 'node:path'
import { posixSeparators } from '@one/bundler/host-paths'
import { gradleCommand } from './gradle'

const home = join('cache', 'gradle-9.5.0')
const posix = ['linux', 'darwin'] as const

// gradle-9.5.0-bin.zip's bin/gradle.bat, its JVM options and its launch line
const defaultJvmOptions =
  '"-Xmx64m" "-Xms64m" "-javaagent:%APP_HOME%/lib/agents/gradle-instrumentation-agent-9.5.0.jar"'
const launchLine =
  '"%JAVA_EXE%" %DEFAULT_JVM_OPTS% %JAVA_OPTS% %GRADLE_OPTS% "-Dorg.gradle.appname=%APP_BASE_NAME%" -jar "%APP_HOME%\\lib\\gradle-gradle-cli-main-9.5.0.jar" %*'

function batchLaunch(variables: Readonly<Record<string, string>>) {
  const expanded = launchLine
    .replace(' %*', '')
    .replace('%DEFAULT_JVM_OPTS%', defaultJvmOptions)
    .replaceAll(/%(\w+)%/g, (_, name: string) => variables[name] ?? '')
  return (expanded.match(/(?:[^\s"]+|"[^"]*")+/g) ?? []).map((argument) =>
    posixSeparators(argument.replaceAll('"', '')),
  )
}

// the options between the launcher's own JVM options and its main jar
const options = (command: readonly string[]) => command.slice(4, -3)

test('Gradle starts as its distribution’s launchers start it, on every host', () => {
  for (const platform of ['win32', ...posix] as const)
    expect(
      gradleCommand(home, '9.5.0', { platform, environment: {} }).map(posixSeparators),
    ).toEqual(batchLaunch({ JAVA_EXE: 'java', APP_HOME: home, APP_BASE_NAME: 'gradle' }))
})

test('JAVA_HOME names the java the launchers start', () => {
  expect(
    gradleCommand(home, '9.5.0', {
      platform: 'win32',
      environment: { JAVA_HOME: 'jdk-21' },
    })[0],
  ).toBe(join('jdk-21', 'bin', 'java'))
})

test('bin/gradle reads JAVA_OPTS and GRADLE_OPTS as xargs does: either quote groups, a backslash escapes, an empty word is lost', () => {
  const environment = {
    JAVA_OPTS: "-Xss4m '-Dsingle=a b'",
    GRADLE_OPTS:
      "\"-Ddouble=c d\" -Descaped=e\\ f -Dapostrophe=it\\'s '' -Dempty='' \"-Dpath=C:\\dir\\\\\" -Dtrailing=x\\",
  }
  for (const platform of posix)
    expect(options(gradleCommand(home, '9.5.0', { platform, environment }))).toEqual([
      '-Xss4m',
      '-Dsingle=a b',
      '-Ddouble=c d',
      '-Descaped=e f',
      "-Dapostrophe=it's",
      '-Dempty=',
      '-Dpath=C:\\dir\\\\',
      '-Dtrailing=x',
    ])
})

test('gradle.bat leaves JAVA_OPTS and GRADLE_OPTS to the java launcher: double quotes group, backslashes count before a quote, a quote after a quote is kept', () => {
  const environment = {
    JAVA_OPTS: "-Xss4m '-Dsingle=a b'",
    GRADLE_OPTS:
      '"-Dpath=C:\\Program Files\\x" -Dquote=\\"q\\" "-Dtrailing=C:\\dir\\\\" -Dkept=C:\\dir\\ -Ddoubled="a""b" -Descaped=\\""c"',
  }
  expect(
    options(gradleCommand(home, '9.5.0', { platform: 'win32', environment })),
  ).toEqual([
    '-Xss4m',
    "'-Dsingle=a",
    "b'",
    '-Dpath=C:\\Program Files\\x',
    '-Dquote="q"',
    '-Dtrailing=C:\\dir\\',
    '-Dkept=C:\\dir\\',
    '-Ddoubled=a"b',
    '-Descaped=""c',
  ])
})

test('both launchers read JAVA_OPTS and GRADLE_OPTS as one line, a blank between them', () => {
  const words = (
    platform: NodeJS.Platform,
    environment: Readonly<Record<string, string>>,
  ) => options(gradleCommand(home, '9.5.0', { platform, environment }))
  expect(words('linux', { JAVA_OPTS: "'-Dsplit=a", GRADLE_OPTS: "b' -Dnext" })).toEqual([
    '-Dsplit=a b',
    '-Dnext',
  ])
  expect(words('linux', { JAVA_OPTS: '-Djoined=a\\', GRADLE_OPTS: '-Dnext' })).toEqual([
    '-Djoined=a -Dnext',
  ])
  expect(words('win32', { JAVA_OPTS: '"-Dsplit=a', GRADLE_OPTS: 'b" -Dnext' })).toEqual([
    '-Dsplit=a b',
    '-Dnext',
  ])
  expect(words('win32', { GRADLE_OPTS: '-Dnext' })).toEqual(['-Dnext'])
})

test('a quote left open stops the start, which either launcher would start without the words after it', () => {
  for (const platform of ['win32', ...posix] as const)
    expect(() =>
      gradleCommand(home, '9.5.0', {
        platform,
        environment: { GRADLE_OPTS: '"-Dx=a b' },
      }),
    ).toThrow('a " is left open')
  expect(() =>
    gradleCommand(home, '9.5.0', {
      platform: 'linux',
      environment: { JAVA_OPTS: "-Dx='a b" },
    }),
  ).toThrow("a ' is left open")
})
