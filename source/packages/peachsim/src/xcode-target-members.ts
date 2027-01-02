// target membership is shared by disk projects and stored-file identity extraction.
// callers supply path resolution and file enumeration for their own filesystem.
import { isDict, list, str, type PlistDict } from './openstep-plist'

// Xcodeproj::Constants::FILE_TYPES_BY_EXTENSION
export const FILE_TYPES_BY_EXTENSION: Record<string, string> = {
  a: 'archive.ar',
  apns: 'text',
  app: 'wrapper.application',
  appex: 'wrapper.app-extension',
  bundle: 'wrapper.plug-in',
  cpp: 'sourcecode.cpp.cpp',
  dylib: 'compiled.mach-o.dylib',
  entitlements: 'text.plist.entitlements',
  framework: 'wrapper.framework',
  gif: 'image.gif',
  gpx: 'text.xml',
  h: 'sourcecode.c.h',
  hpp: 'sourcecode.cpp.h',
  m: 'sourcecode.c.objc',
  markdown: 'text',
  mdimporter: 'wrapper.cfbundle',
  modulemap: 'sourcecode.module',
  mov: 'video.quicktime',
  mp3: 'audio.mp3',
  octest: 'wrapper.cfbundle',
  pch: 'sourcecode.c.h',
  plist: 'text.plist.xml',
  png: 'image.png',
  sh: 'text.script.sh',
  sks: 'file.sks',
  storyboard: 'file.storyboard',
  strings: 'text.plist.strings',
  swift: 'sourcecode.swift',
  xcassets: 'folder.assetcatalog',
  xcconfig: 'text.xcconfig',
  xcdatamodel: 'wrapper.xcdatamodel',
  xcodeproj: 'wrapper.pb-project',
  xctest: 'wrapper.cfbundle',
  xib: 'file.xib',
  zip: 'archive.zip',
}

export const XCODE_APP_CLIP_PRODUCT_TYPE =
  'com.apple.product-type.application.on-demand-install-capable'

const NEVER_MEMBER =
  /(?:^|\/)(?:Info\.plist|[^/]+\.(?:entitlements|xcconfig)|\.DS_Store)$/
const DOCUMENTATION_CATALOG = /\.docc(?:\/|$)/
// a folder reference and a scenekit asset catalog copy as one directory of that name.
const FOLDER_REFERENCE = /^(?:folder|wrapper\.scnassets)$/
// a compiled core ml model is a directory the app opens by name.
const COMPILED_MODEL = /\.mlmodelc$/i
const BUNDLE_DIR =
  /\.(xcassets|bundle|lproj|xcdatamodeld|scnassets|spriteatlas|rcproject|storyboardc|icon)$/

// a project's targets each build a resolver; the group parents are the same for all of them.
const groupParents = new WeakMap<PlistDict, Map<string, string>>()
function groupParentsOf(objects: PlistDict): Map<string, string> {
  let parents = groupParents.get(objects)
  if (parents) return parents
  parents = new Map<string, string>()
  const project = Object.values(objects).find(
    (entry) => isDict(entry) && entry.isa === 'PBXProject',
  )
  const mainGroup = isDict(project) ? str(project.mainGroup) : undefined
  const root = mainGroup && objects[mainGroup]
  // a detached group cannot give a project-relative file a directory.
  const reachable = mainGroup && isDict(root) ? new Set([mainGroup]) : null
  if (reachable) {
    for (const id of reachable) {
      const entry = objects[id]
      if (isDict(entry)) for (const child of list(entry.children)) reachable.add(child)
    }
  }
  for (const [id, entry] of Object.entries(objects)) {
    if ((reachable && !reachable.has(id)) || !isDict(entry)) continue
    if (
      entry.isa === 'PBXGroup' ||
      entry.isa === 'PBXVariantGroup' ||
      entry.isa === 'XCVersionGroup'
    ) {
      for (const child of list(entry.children)) parents.set(child, id)
    }
  }
  // xcodegen can also list a root-relative group under another source group.
  if (mainGroup && isDict(root)) {
    for (const child of list(root.children)) parents.set(child, mainGroup)
  }
  groupParents.set(objects, parents)
  return parents
}

export function xcodePathResolver(
  objects: PlistDict,
  projectDir: string,
  join: (base: string, own: string) => string,
  sourceTreeRoot?: (tree: string) => string,
): (id: string) => string | null {
  const parents = groupParentsOf(objects)
  const paths = new Map<string, string | null>()
  const resolve = (id: string): string | null => {
    if (paths.has(id)) return paths.get(id)!
    // cycles are not valid group hierarchies.
    paths.set(id, null)
    const entry = objects[id]
    let result: string | null = null
    if (isDict(entry)) {
      const own = str(entry.path) ?? ''
      const tree = str(entry.sourceTree) ?? '<group>'
      if (tree === '<absolute>' && own.startsWith('/')) result = own
      else if (tree === 'SOURCE_ROOT' || tree === '<absolute>')
        result = join(projectDir, own)
      else if (tree === '<group>') {
        const parent = parents.get(id)
        const base = parent ? resolve(parent) : projectDir
        // xcode takes a full path as it stands, whatever its group's folder.
        if (own.startsWith('/')) result = own
        else if (base !== null) result = join(base, own)
      } else {
        const base = sourceTreeRoot?.(tree)
        if (base) result = join(base, own)
      }
    }
    paths.set(id, result)
    return result
  }
  return resolve
}

// a build file's platform filters name the platforms it builds for; the iOS
// simulator build takes it when it has none or names ios. maccatalyst is a
// separate platform that builds with the Mac Catalyst sdk.
export function xcodeBuildFileBuildsForIos(buildFile: PlistDict): boolean {
  const filters = [
    ...list(buildFile.platformFilters),
    str(buildFile.platformFilter),
  ].filter((filter): filter is string => !!filter)
  return !filters.length || filters.includes('ios')
}

// xcode synchronized folders express variant-group membership exceptions as
// `/Localized/<dir>/<file>` (or `/Localized/<file>`), matching `<dir>/<lang>.lproj/<file>`.
function parseLocalizedException(
  exception: string,
): { dir: string; file: string } | null {
  const match = /^\/?Localized\/(.+)$/.exec(exception)
  if (!match) return null
  const inner = match[1]!
  const lastSlash = inner.lastIndexOf('/')
  return lastSlash < 0
    ? { dir: '', file: inner }
    : { dir: inner.slice(0, lastSlash), file: inner.slice(lastSlash + 1) }
}

function matchesSynchronizedException(relative: string, exception: string): boolean {
  if (relative === exception || relative.startsWith(`${exception}/`)) return true
  const localized = parseLocalizedException(exception)
  if (!localized) return false
  const dir = localized.dir ? `${localized.dir}/` : ''
  if (!relative.startsWith(dir)) return false
  const rest = relative.slice(dir.length)
  const slash = rest.indexOf('/')
  if (slash <= 0 || !rest.slice(0, slash).endsWith('.lproj')) return false
  const inner = rest.slice(slash + 1)
  return inner === localized.file || inner.startsWith(`${localized.file}/`)
}

export function xcodeTargetMemberVisitor(objects: PlistDict) {
  // each parsed project has one synchronized-group index shared by its targets.
  const synchronizedGroups: { id: string; group: PlistDict }[] = []
  for (const id of Object.keys(objects)) {
    const group = objects[id]
    if (isDict(group) && group.isa === 'PBXFileSystemSynchronizedRootGroup')
      synchronizedGroups.push({ id, group })
  }
  return (
    targetId: string,
    resolvePath: (id: string) => string | null,
    filesUnder: (path: string) => string[],
    join: (base: string, own: string) => string,
    visit: (
      file: string,
      kind: 'source' | 'header' | 'resource' | 'archive',
      bundleName?: string,
      visibility?: 'Public' | 'Private',
      sourceType?: string,
    ) => void,
    include: (file: string) => boolean = () => true,
  ): void => {
    const target = objects[targetId]
    if (!isDict(target)) return
    let links = false
    for (const phaseId of list(target.buildPhases)) {
      const phase = objects[phaseId]
      if (!isDict(phase)) continue
      if (phase.isa === 'PBXFrameworksBuildPhase') links = true
      if (phase.isa !== 'PBXSourcesBuildPhase' && phase.isa !== 'PBXResourcesBuildPhase')
        continue
      for (const buildFileId of list(phase.files)) {
        const buildFile = objects[buildFileId]
        if (!isDict(buildFile) || !xcodeBuildFileBuildsForIos(buildFile)) continue
        const refId = str(buildFile.fileRef)
        if (!refId) continue
        const entry = objects[refId]
        const refs =
          isDict(entry) && entry.isa === 'PBXVariantGroup'
            ? list(entry.children)
            : [refId]
        for (const id of refs) {
          const file = resolvePath(id)
          if (file === null || !include(file)) continue
          const ref = objects[id]
          const type = isDict(ref)
            ? (str(ref.explicitFileType) ?? str(ref.lastKnownFileType) ?? '')
            : ''
          if (phase.isa === 'PBXSourcesBuildPhase') {
            if (
              type === 'folder.documentationcatalog' ||
              DOCUMENTATION_CATALOG.test(file)
            )
              continue
            if (/\.xcdatamodeld?$|\.xcmappingmodel$/i.test(file)) {
              for (const inner of filesUnder(file)) visit(inner, 'resource')
            } else {
              visit(file, 'source', undefined, undefined, type)
            }
            continue
          }
          const root = file.replace(/[\\/]+$/, '')
          // xcode copies the reference's spelling even when the disk lookup folded case.
          let folder: string | undefined
          const members = filesUnder(file)
          // xcode also copies a plain directory whole when its reference has no type (tuist
          // writes these) or the bare `wrapper` it gives a directory with an unknown extension.
          const plainFolder =
            (!type || type === 'wrapper') &&
            !BUNDLE_DIR.test(root) &&
            members.some((inner) => inner !== root)
          if (plainFolder || FOLDER_REFERENCE.test(type) || COMPILED_MODEL.test(root)) {
            const name = root.split(/[\\/]/).pop()
            const declared = isDict(ref)
              ? str(ref.path)?.split(/[\\/]/).filter(Boolean).pop()
              : undefined
            folder = declared?.toLowerCase() === name?.toLowerCase() ? declared : name
          }
          for (const inner of members)
            visit(
              inner,
              'resource',
              folder && `${folder}/${inner.slice(root.length + 1).replaceAll('\\', '/')}`,
            )
        }
      }
    }
    const owned = new Set(list(target.fileSystemSynchronizedGroups))
    for (const { id: groupId, group } of synchronizedGroups) {
      const folder = resolvePath(groupId)
      if (folder === null) continue
      const prefix = folder === '' ? '' : `${folder.replace(/\/$/, '')}/`
      const exceptions = new Set<string>()
      const otherPlatforms: string[] = []
      // a synchronized header is a project header unless its exception set publishes it.
      const published = new Map<string, 'Public' | 'Private'>()
      for (const exceptionId of list(group.exceptions)) {
        const exception = objects[exceptionId]
        if (!isDict(exception) || exception.target !== targetId) continue
        for (const relative of list(exception.membershipExceptions))
          exceptions.add(relative)
        if (isDict(exception.platformFiltersByRelativePath)) {
          for (const [relative, platformFilters] of Object.entries(
            exception.platformFiltersByRelativePath,
          )) {
            if (!xcodeBuildFileBuildsForIos({ platformFilters }))
              otherPlatforms.push(relative)
          }
        }
        for (const relative of list(exception.privateHeaders))
          published.set(relative, 'Private')
        for (const relative of list(exception.publicHeaders))
          published.set(relative, 'Public')
      }
      const members = owned.has(groupId)
        ? filesUnder(folder)
        : [
            ...new Set(
              [...exceptions].flatMap((relative) => {
                const localized = parseLocalizedException(relative)
                if (localized) {
                  return filesUnder(localized.dir ? join(folder, localized.dir) : folder)
                }
                return filesUnder(join(folder, relative))
              }),
            ),
          ]
      // xcode excludes nested local swift packages inside a synchronized folder.
      const packagePrefixes = members
        .filter((file) => file.slice(prefix.length).endsWith('/Package.swift'))
        .map((file) => file.slice(0, file.length - 'Package.swift'.length))
      for (const file of members) {
        if (packagePrefixes.some((pkg) => file.startsWith(pkg))) continue
        const relative = file.slice(prefix.length)
        const relativeSegments = relative.split('/')
        const bundleSegment = relativeSegments.findIndex((segment) =>
          BUNDLE_DIR.test(segment),
        )
        const filterPath =
          bundleSegment >= 0
            ? join(folder, relativeSegments.slice(0, bundleSegment + 1).join('/'))
            : file
        const excepted = [...exceptions].some((exception) =>
          matchesSynchronizedException(relative, exception),
        )
        if (
          owned.has(groupId) === excepted ||
          otherPlatforms.some((other) => matchesSynchronizedException(relative, other)) ||
          NEVER_MEMBER.test(relative) ||
          DOCUMENTATION_CATALOG.test(relative) ||
          !include(filterPath)
        )
          continue
        const type =
          isDict(group.explicitFileTypes) &&
          Object.hasOwn(group.explicitFileTypes, relative)
            ? str(group.explicitFileTypes[relative])
            : undefined
        if (file.endsWith('.swift') || file.endsWith('.intentdefinition')) {
          if (!relative.split('/').some((segment) => BUNDLE_DIR.test(segment)))
            visit(file, 'source', undefined, undefined, type)
        } else if (/\.(h|hh|hpp|hxx|pch)$/i.test(file)) {
          if (relative.split('/').some((segment) => BUNDLE_DIR.test(segment)))
            visit(file, 'resource')
          else visit(file, 'header', undefined, published.get(relative))
        } else if (/\.(m|mm|c|cc|cpp|cxx|c\+\+|metal)$/i.test(file)) {
          visit(file, 'source', undefined, undefined, type)
        } else {
          const segments = relative.split('/')
          if (
            links &&
            (type === 'archive.ar' || (!type && file.endsWith('.a'))) &&
            !segments.some(
              (part) =>
                BUNDLE_DIR.test(part) ||
                COMPILED_MODEL.test(part) ||
                /\.(?:xcframework|framework|app|appex)$/.test(part),
            ) &&
            !list(group.explicitFolders).some((dir) => relative.startsWith(dir + '/'))
          ) {
            visit(file, 'archive')
            continue
          }
          const model = segments.findIndex((segment) => COMPILED_MODEL.test(segment))
          visit(file, 'resource', model < 0 ? undefined : segments.slice(model).join('/'))
        }
      }
    }
  }
}
