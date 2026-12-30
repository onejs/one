import { relative } from 'node:path'
import { parseArgs } from 'node:util'
import { testTargets } from '../testing/types'

// `help` is the line one <command> --help prints for the flag; a command whose use of
// a shared flag differs gives its own line under `help` in its definition
const flags = {
  help: { type: 'boolean', short: 'h', help: 'Show this help' },
  root: {
    type: 'string',
    default: '.',
    label: 'directory',
    help: 'Project root (default: current directory)',
  },
  outdir: { type: 'string', label: 'directory', help: 'Output directory' },
  sourcemap: { type: 'boolean', help: 'Emit separate browser JavaScript source maps' },
  port: { type: 'string', label: 'port', help: 'Port to listen on' },
  'base-path': {
    type: 'string',
    label: 'path',
    help: 'URL path prefix for web assets and routes',
  },
  framework: {
    type: 'string',
    label: 'package spec',
    help: 'Add a package.json that depends on this One package',
  },
  template: {
    type: 'string',
    label: 'default|stage',
    help: 'default, or stage for an app drawn on a canvas',
  },
  target: { type: 'string', label: 'target', help: 'Target to run against' },
  platform: {
    type: 'string',
    label: 'ios',
    help: 'With the headless target, test the iOS bundle',
  },
  runtime: { type: 'string', label: 'directory', help: 'Unpacked runtime directory' },
  types: {
    type: 'boolean',
    negated: true,
    help: 'Check source only, without TypeScript',
  },
  format: { type: 'string', label: 'format', help: 'agent (default) or json' },
  fix: { type: 'boolean', help: 'Apply safe JSX attribute renames' },
  'react-compiler': {
    type: 'string',
    label: 'warn|error',
    help: 'Also report React Compiler diagnostics, as warnings or errors',
  },
  trace: { type: 'boolean', help: 'Capture commit traces (headless target)' },
  grep: {
    type: 'string',
    short: 'g',
    label: 'pattern',
    help: 'Run tests whose name matches this regular expression',
  },
  json: { type: 'boolean', help: 'Print results as JSON' },
  fps: { type: 'boolean', help: 'Record frame rate, p95 frame time and CPU' },
  url: {
    type: 'string',
    label: 'url',
    help: 'Test a web server that is already running (web target)',
  },
  app: {
    type: 'string',
    label: 'path',
    help: 'An iOS or macOS .app, Android APK, Linux launcher or Windows executable',
  },
  device: {
    type: 'string',
    label: 'device',
    help: 'iOS simulator UDID or Android ADB serial',
  },
  'bundle-id': {
    type: 'string',
    label: 'identifier',
    help: 'Installed bundle or application ID',
  },
  scheme: { type: 'string', label: 'scheme', help: 'App URL scheme, for deep links' },
  note: { type: 'string', label: 'text', help: 'With resolve, what fixed the report' },
  all: { type: 'boolean', help: 'With list, include resolved reports' },
  seed: { type: 'boolean', help: 'With migrate, also apply seed.ts' },
  ts: { type: 'boolean', help: 'With custom, also scaffold a TypeScript migration' },
  'signing-identity': {
    type: 'string',
    label: 'name',
    help: 'macOS code signing identity (default: ad hoc), or a Windows signing certificate',
  },
  'provisioning-profile': {
    type: 'string',
    label: 'file',
    help: 'macOS provisioning profile to embed',
  },
  entitlements: { type: 'string', label: 'plist', help: 'macOS entitlements file' },
  version: {
    type: 'string',
    label: 'version',
    help: 'macOS, Android or Windows release version, MAJOR.MINOR.PATCH',
  },
  'build-number': {
    type: 'string',
    label: 'number',
    help: 'macOS or Android release build number',
  },
  'update-feed': {
    type: 'string',
    label: 'url',
    help: 'macOS or Windows update feed, an HTTPS URL ending in appcast.xml or .appinstaller',
  },
  'package-only': {
    type: 'boolean',
    help: 'Stop a macOS release after the signed disk image',
  },
  check: {
    type: 'boolean',
    help: 'Report whether a newer release exists, without installing',
  },
  to: { type: 'string', label: 'version', help: 'Install this version' },
  channel: {
    type: 'string',
    label: 'preview|latest',
    help: 'Release channel to follow (default: the installed one)',
  },
  out: { type: 'string', label: 'directory', help: 'Output directory' },
  'signing-key': { type: 'string', label: 'file', help: 'Ed25519 private key, PEM' },
  contract: {
    type: 'string',
    label: 'file',
    help: 'one-module-update-contract.json from the installed build, for a module update',
  },
  metadata: {
    type: 'string',
    multiple: true,
    label: 'key=value',
    help: 'Manifest metadata entry (repeatable)',
  },
  'team-id': {
    type: 'string',
    label: 'identifier',
    help: 'Apple team ID (default: native.app.ios.teamId)',
  },
  'device-app': {
    type: 'string',
    label: 'path',
    help: 'Release this device app instead of building one',
  },
  'install-device': {
    type: 'string',
    label: 'udid',
    help: 'Sign for this iPhone and install on it',
  },
  'prepare-device': {
    type: 'boolean',
    help: 'With --install-device, sign and print the app path without installing',
  },
  'expected-bundle-id': {
    type: 'string',
    label: 'identifier',
    help: 'Stop unless the app builds this bundle ID',
  },
  'archive-only': { type: 'boolean', help: 'Stop after the Xcode archive' },
  'export-only': { type: 'boolean', help: 'Archive and export without uploading' },
  upload: { type: 'boolean', help: 'Archive, export and upload to App Store Connect' },
  'app-store': {
    type: 'boolean',
    help: 'Allow App Store distribution, not only internal TestFlight testing',
  },
  telemetry: {
    type: 'string',
    label: 'jsonl',
    help: 'Read saved telemetry instead of a running app',
  },
  since: {
    type: 'string',
    label: 'duration',
    help: 'Limit saved telemetry or crash logs, for example 30m',
  },
  capture: {
    type: 'string',
    label: 'seconds',
    help: 'Sample the running app for this long (default: 6)',
  },
  udid: {
    type: 'string',
    default: 'booted',
    label: 'udid',
    help: 'Simulator UDID (default: booted)',
  },
  duration: {
    type: 'string',
    label: 'seconds',
    help: 'Capture window in seconds (default: 5)',
  },
  output: {
    type: 'string',
    short: 'o',
    label: 'directory',
    help: 'Output file prefix or directory (default: /tmp/one-profile-<time>)',
  },
  'source-maps': {
    type: 'string',
    label: 'file',
    help: 'OneJavaScriptSourceMaps-<uuid>.json or a build directory, to symbolicate',
  },
  overlay: {
    type: 'string',
    label: 'mode',
    help: 'Floating overlay: on, off or toggle',
  },
  start: { type: 'boolean', help: 'Start profiling without waiting' },
  stop: { type: 'boolean', help: 'Stop an active profile and pull its files' },
  kind: {
    type: 'string',
    label: 'kinds',
    help: 'Show spans of these kinds: scroll,navigate,tap,type,sheet,idle',
  },
  route: {
    type: 'string',
    label: 'path',
    help: 'Show spans whose route contains this text',
  },
  interactions: {
    type: 'string',
    label: 'auto|explicit|off',
    help: 'Which interactions record spans (default: auto)',
  },
} as const

export const macBuildFlags = [
  'signing-identity',
  'provisioning-profile',
  'entitlements',
  'version',
  'build-number',
  'update-feed',
] as const

export const androidBuildFlags = ['version', 'build-number', 'signing-key'] as const

export const windowsBuildFlags = ['signing-identity', 'version', 'update-feed'] as const

type Flag = keyof typeof flags
type Definition = {
  description: string
  syntax?: string
  operation?: string
  minimum?: number
  maximum?: number
  options: readonly Flag[]
  required?: readonly Flag[]
  labels?: Partial<Record<Flag, string>>
  help?: Partial<Record<Flag, string>>
}

const commands = {
  create: {
    description: 'Scaffold an app',
    syntax: '<directory>',
    minimum: 1,
    maximum: 1,
    options: ['framework', 'template', 'runtime'],
    help: { runtime: 'Use a local Stage runtime instead of the pinned one' },
  },
  dev: {
    description: 'Start development for web or a native target',
    options: ['root', 'port', 'target', 'device', 'provisioning-profile'],
    labels: { target: 'ios-simulator|ios|macos|android|windows' },
    help: {
      target:
        'Open the app on an iPhone simulator, iPhone, Mac, Android device or Windows PC (default: web)',
      device: 'Simulator or paired iPhone UDID, or Android ADB serial',
      'provisioning-profile': 'Development provisioning profile for --target ios',
    },
  },
  build: {
    description: 'Build for web or a native target',
    options: [
      'root',
      'target',
      'outdir',
      'base-path',
      'runtime',
      ...macBuildFlags,
      'signing-key',
      'package-only',
    ],
    labels: {
      target:
        'bun|node|workerd|ios|ios-simulator|macos|android|android-x86_64|linux|windows',
    },
    help: {
      target:
        'ios, ios-simulator, macos, android, android-x86_64, linux or windows; or the server runtime: bun (default), node or workerd',
      outdir: 'Output directory (default: dist, or .one/native/<target>)',
      runtime: 'An unpacked native runtime instead of the pinned one',
      'signing-key': 'Android release keystore; also writes a signed app.aab',
    },
  },
  serve: {
    description: 'Serve a production web build',
    options: ['root', 'outdir', 'port'],
    help: {
      outdir: 'Build output directory (default: dist)',
      port: 'Port to listen on (default: PORT, ONE_PORT or 3000)',
    },
  },
  export: {
    description: 'Export a static web build',
    options: ['root', 'outdir', 'base-path', 'sourcemap'],
    help: { outdir: 'Output directory (default: dist/static)' },
  },
  check: {
    description: 'Check app source and types',
    options: ['root', 'target', 'types', 'format', 'fix', 'react-compiler'],
    labels: {
      target: 'all|shared|web|native|ios|android|macos|linux|windows',
      format: 'agent|json',
    },
    help: {
      target: 'all (default), shared, web, native, ios, android, macos, linux or windows',
    },
  },
  version: {
    description: 'Print the installed CLI version',
    options: [],
  },
  upgrade: {
    description: 'Check or install a CLI release',
    options: ['check', 'to', 'channel'],
  },
  generate: {
    description: 'Generate TypeScript, Swift and Kotlin route interfaces',
    options: ['root'],
  },
  test: {
    description: 'Run app tests',
    syntax: '[files...]',
    maximum: Infinity,
    options: [
      'root',
      'target',
      'platform',
      'runtime',
      'trace',
      'grep',
      'fps',
      'json',
      'url',
      'app',
      'device',
      'bundle-id',
      'scheme',
    ],
    labels: { target: testTargets.join('|') },
    help: {
      target: 'headless (default), web, ios, macos, android, linux or windows',
      runtime: 'An unpacked Stage runtime for headless runs',
    },
  },
  capture: {
    description: 'Save a screenshot or recording of a route',
    syntax: '[path]',
    maximum: 1,
    options: [
      'root',
      'target',
      'duration',
      'url',
      'app',
      'device',
      'bundle-id',
      'scheme',
      'json',
    ],
    labels: { target: 'web|ios' },
    help: {
      target: 'web (default) or ios',
      duration: 'Also record an MP4 for this many seconds (ios target)',
      url: 'Capture a web server that is already running (web target)',
      app: 'A built iOS simulator .app to install',
      device: 'iOS simulator UDID',
      json: 'Print the capture as JSON',
    },
  },
  verify: {
    description: 'Test and audit a production web build',
    syntax: '[files...]',
    maximum: Infinity,
    options: ['root', 'fps', 'json'],
  },
  updates: {
    description: 'Create a signed iOS or Android update',
    operation: 'publish',
    options: ['root', 'target', 'out', 'signing-key', 'contract', 'metadata'],
    required: ['out', 'signing-key'],
    labels: { target: 'ios|android' },
    help: {
      target: 'Platform the update is for (default: ios)',
      out: 'Output directory for manifest.json and assets/',
    },
  },
  release: {
    description: 'Archive, export, upload or install an iOS app',
    operation: 'ios',
    options: [
      'root',
      'out',
      'build-number',
      'team-id',
      'device-app',
      'install-device',
      'prepare-device',
      'expected-bundle-id',
      'provisioning-profile',
      'archive-only',
      'export-only',
      'upload',
      'app-store',
    ],
    required: ['build-number'],
    help: {
      out: 'Output directory (default: dist/ios)',
      'build-number': 'Build number, a positive integer',
      'provisioning-profile': 'Development profile, with --install-device',
    },
  },
  feedback: {
    description: 'Inspect or resolve app feedback',
    syntax: '[list | show <id> | watch | resolve <id>]',
    maximum: 2,
    options: ['root', 'all', 'note', 'json'],
  },
  mcp: {
    description: 'Start the MCP server',
    options: ['root'],
  },
  data: {
    description: 'Manage app data and migrations',
    syntax: '<generate [name] | custom <name> | migrate | push | status>',
    minimum: 1,
    maximum: 2,
    options: ['root', 'seed', 'ts'],
  },
  profile: {
    description: 'Profile an iOS app',
    options: [
      'bundle-id',
      'udid',
      'device',
      'scheme',
      'duration',
      'output',
      'source-maps',
      'telemetry',
      'overlay',
      'start',
      'stop',
      'json',
      'kind',
      'route',
      'target',
      'interactions',
    ],
    help: {
      'bundle-id': 'App bundle ID (detected when one app runs on the simulator)',
      device: 'Physical iOS device UDID',
      scheme: 'App URL scheme, to reach a physical device',
      telemetry:
        'With --source-maps, symbolicate saved snapshots; alone, group their spans',
      json: 'Print a JSON summary',
      target: 'Show spans whose target contains this text',
    },
  },
  diagnose: {
    description: 'Inspect iOS runtime diagnostics',
    options: ['device', 'telemetry', 'since', 'capture', 'json'],
    help: {
      device: 'Capture from the running One app on this iOS simulator or iPhone (UDID)',
    },
  },
} satisfies Record<string, Definition>

type OneCommand = keyof typeof commands

function isCommand(value: string | undefined): value is OneCommand {
  return value !== undefined && Object.hasOwn(commands, value)
}

function commandName(command: string, definition: Definition) {
  return definition.operation ? command + ' ' + definition.operation : command
}

const rootUsage = [
  'usage: one <command> [options]',
  '',
  ...Object.entries(commands).map(
    ([name, definition]) =>
      '  ' + commandName(name, definition).padEnd(17) + ' ' + definition.description,
  ),
  '',
  'Use one <command> --help for command options.',
].join('\n')

function optionSyntax(key: Flag, label?: string) {
  const flag = flags[key]
  const name =
    ('short' in flag ? `-${flag.short}, ` : '') +
    ('negated' in flag ? '--no-' : '--') +
    key
  return label ? `${name} <${label}>` : name
}

function flagLabel(key: Flag) {
  const flag = flags[key]
  return 'label' in flag ? flag.label : undefined
}

export function oneCommandUsage(command: OneCommand) {
  const definition: Definition = commands[command]
  return [
    'usage: one',
    commandName(command, definition),
    definition.syntax,
    definition.options.length ? '[options]' : undefined,
  ]
    .filter(Boolean)
    .join(' ')
}

export function oneCommandHelp(command: string) {
  if (!isCommand(command)) throw new Error(`Unknown One command ${command}`)
  const definition: Definition = commands[command]
  const required = definition.required ?? []
  const rows = definition.options.map((key) => ({
    option: optionSyntax(
      key,
      command === 'diagnose' && key === 'device' ? 'UDID' : flagLabel(key),
    ),
    help:
      (definition.help?.[key] ?? flags[key].help) +
      (required.includes(key) ? ' (required)' : ''),
  }))
  const width = Math.max(0, ...rows.map(({ option }) => option.length))
  return [
    oneCommandUsage(command),
    '',
    definition.description,
    ...(rows.length ? [''] : []),
    ...rows.map(({ option, help }) => `  ${option.padEnd(width)}  ${help}`),
  ].join('\n')
}

export function parseOneOptions(command: OneCommand, args: string[]) {
  const definition: Definition = commands[command]
  const result = parseArgs({
    args,
    options: flags,
    tokens: true,
    allowPositionals: true,
    allowNegative: true,
  })
  const name = 'one ' + commandName(command, definition)
  for (const token of result.tokens) {
    if (token.kind !== 'option') continue
    const flag = definition.options.find((flag) => flag === token.name)
    if (!flag)
      throw new Error(`Unknown option ${token.rawName} for ${name}. Run ${name} --help.`)
    // a label written a|b|c lists every value the flag takes
    const choices = (definition.labels?.[flag] ?? flagLabel(flag))?.split('|') ?? []
    if (choices.length > 1 && token.value && !choices.includes(token.value))
      throw new Error(
        `${token.rawName} must be ${new Intl.ListFormat('en', { type: 'disjunction' }).format(choices)} (got ${token.value})`,
      )
  }
  const missing = definition.required?.find((flag) => !result.values[flag])
  if (missing) throw new Error(`${name} needs --${missing}. Run ${name} --help.`)
  const extra = result.positionals[definition.maximum ?? 0]
  if (extra !== undefined)
    throw new Error(`Unexpected argument ${extra} for ${name}. Run ${name} --help.`)
  if (result.positionals.length < (definition.minimum ?? 0))
    throw new Error(oneCommandUsage(command))
  return result
}

export type OneCliValues = ReturnType<typeof parseOneOptions>['values']

export function iosReleaseSelection(values: OneCliValues) {
  const build = values['build-number']
  if (!build || !/^[1-9]\d*$/.test(build))
    throw new Error('--build-number requires a positive integer')
  const device = values['install-device']
  const profile = values['provisioning-profile']
  if (values['prepare-device'] && !device)
    throw new Error('--prepare-device requires --install-device')
  if (
    [values['archive-only'], values['export-only'], values.upload, device].filter(Boolean)
      .length !== 1
  )
    throw new Error('Choose --archive-only, --export-only, --upload or --install-device')
  if (profile && !device)
    throw new Error('--provisioning-profile requires --install-device')
  return { build, device, profile }
}

function asksForHelp(args: string[]) {
  const end = args.indexOf('--')
  return (end === -1 ? args : args.slice(0, end)).some(
    (arg) => arg === '--help' || arg === '-h',
  )
}

export function parseOneArguments(args: string[]) {
  const [name, ...rest] = args
  if (name === undefined || name === '--help' || name === '-h') return { help: rootUsage }
  const command =
    name === '--version' || name === '-v' ? 'version' : name === 'help' ? rest[0] : name
  if (name === 'help' && command === undefined) return { help: rootUsage }
  if (!isCommand(command)) throw new Error(`Unknown command ${command}. Run one --help.`)
  if (name === 'help' || asksForHelp(rest)) return { help: oneCommandHelp(command) }

  const definition: Definition = commands[command]
  if (definition.operation && rest[0] !== definition.operation)
    throw new Error(oneCommandUsage(command))
  const commandArgs = definition.operation ? rest.slice(1) : rest
  const { values, positionals } = parseOneOptions(command, commandArgs)
  return { command, values, positionals, commandArgs }
}

export function oneErrorMessage(error: unknown): string {
  if (
    error instanceof Error &&
    'code' in error &&
    error.code === 'EEXIST' &&
    'syscall' in error &&
    error.syscall === 'mkdir' &&
    'path' in error &&
    typeof error.path === 'string'
  )
    return `That path already exists: ${error.path}`
  const errors: unknown[] =
    error instanceof AggregateError ? [error, ...error.errors] : [error]
  const messages = errors.map((item) => {
    const message = item instanceof Error ? item.message : String(item)
    // a bun build message names its file, line and column, as one dev prints them
    const position =
      item instanceof Error && 'position' in item ? item.position : undefined
    const place =
      position &&
      typeof position === 'object' &&
      'file' in position &&
      typeof position.file === 'string' &&
      position.file
        ? relative(process.cwd(), position.file) +
          // a plugin's error has no place of bun's, and One's parse errors start with theirs
          ('line' in position && position.line
            ? `:${position.line}:${'column' in position ? position.column : 0} `
            : /^\d+:\d+ /.test(message)
              ? ':'
              : ': ')
        : ''
    return (place + message).replace(/\s*\r?\n\s*/g, ' ').trim()
  })
  return [...new Set(messages.filter(Boolean))].join('\n') || 'One command failed'
}
