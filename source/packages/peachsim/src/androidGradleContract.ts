import { isRecord } from './is-record'

// perf: the runtime index needs this validator without downloading the app identity parsers.
export interface AndroidManifestPermission {
  name: string
  minSdkVersion: number
  maxSdkVersion?: number
}

export function isAndroidManifestPermissions(
  value: unknown,
): value is AndroidManifestPermission[] {
  return (
    Array.isArray(value) &&
    value.every(
      (permission: unknown) =>
        isRecord(permission) &&
        typeof permission.name === 'string' &&
        permission.name.length > 0 &&
        Number.isInteger(permission.minSdkVersion) &&
        typeof permission.minSdkVersion === 'number' &&
        permission.minSdkVersion > 0 &&
        (permission.maxSdkVersion === undefined ||
          (typeof permission.maxSdkVersion === 'number' &&
            Number.isInteger(permission.maxSdkVersion) &&
            permission.maxSdkVersion >= 0)),
    )
  )
}

export const cxxAbi = 'arm64-v8a'

export interface AndroidPackageManifest {
  versionName: string | null
  applicationLabel: string | null
  supportsRtl: boolean
  requestedPermissions: AndroidManifestPermission[]
}

export interface AndroidGradleSourceRequest {
  toolEnvironment?: Pick<
    NodeJS.ProcessEnv,
    'MISE_TRUSTED_CONFIG_PATHS' | 'MISE_IGNORED_CONFIG_PATHS'
  >
  root: string
  projects: readonly string[]
  // null selects a Metro variant declared by the React Native Gradle plugin
  variant: string | null
  includeJavaClasspath?: readonly { project: string; includeOutput: boolean }[]
  includeRuntimeJavaClasspath?: readonly string[]
  onProjectFailure?: (directory: string, error: Error) => void
  includeMergedManifest?: boolean
  // the application's Maven JNI libraries, without merging its manifest
  includeRuntimeJni?: boolean
  includeRuntimeResourceJar?: boolean
  includeDependencySources?: boolean | readonly string[]
  // project directories whose selected arm64-v8a CMake builds supply compile_commands.json
  includeCxxCommands?: readonly string[]
}

export interface AndroidGradleSources {
  projectDir: string
  projectPath: string
  variant: string
  applicationId: string | null
  namespace: string
  targetSdk: number | null
  versionCode: number | null
  kotlin: string[]
  kotlinOptIns: string[]
  java: string[]
  javaClasspath?: string[]
  runtimeJavaClasspath?: string[]
  mergedManifest?: string
  runtimeResourceJar?: string
  linkedResourcePackage?: string
  jniLibs?: string[]
  runtimeJni?: ReadonlyMap<string, string>
  cmake?: boolean
  // the selected variant's arm64-v8a compile_commands.json, with includeCxxCommands
  cxxCommands?: { file: string; codegen: ReadonlyMap<string, string> }
  dependencySources?: AndroidGradleDependencySource[]
  dependencyGraph?: {
    direct: AndroidGradleDependency[]
    compile: AndroidGradleModule[]
    runtime: AndroidGradleModule[]
    javaClasspath: string[]
  }
}

export interface AndroidGradleDependencySource {
  group: string
  name: string
  version: string
  archive: string
  compileOnlyJars?: string[]
  shade?: { binary: string; archives: string[]; relocations: Record<string, string> }
  sourceSets?: Record<string, string[]>
}

export interface AndroidGradleModule {
  coordinate: string
  imports?: string[]
  providers?: string[]
  kotlinStdlib?: string
  dependencies: string[]
  jars: string[]
  // an AAR's package and resource symbols (AGP's android-symbol-with-package-name)
  symbols?: string
  // the AAR’s minimum Android compile SDK major version
  compileSdk?: number
}

export type AndroidGradleDependency =
  | { kind: 'module'; group: string; name: string; version: string }
  | { kind: 'project'; name: string }
  | { kind: 'file'; name: string }
