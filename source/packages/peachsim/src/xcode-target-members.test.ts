import { expect, test } from 'bun:test'
import { win32 } from 'node:path'
import { xcodePathResolver, xcodeTargetMemberVisitor } from './xcode-target-members'

test('a member resolved through a Windows join reads in its `/` form', () => {
  const objects = {
    root: { isa: 'PBXGroup', children: ['group'], sourceTree: '<group>' },
    group: { isa: 'PBXGroup', children: ['plist'], path: 'App', sourceTree: '<group>' },
    plist: { isa: 'PBXFileReference', path: 'Info.plist', sourceTree: '<group>' },
  }
  const resolve = xcodePathResolver(objects, 'C:\\app\\ios', win32.join)
  expect(resolve('plist')).toBe('C:/app/ios/App/Info.plist')
})

test('files a Windows host lists below a data model are visited in their `/` form', () => {
  const objects = {
    target: { isa: 'PBXNativeTarget', buildPhases: ['phase'] },
    phase: { isa: 'PBXSourcesBuildPhase', files: ['buildFile'] },
    buildFile: { isa: 'PBXBuildFile', fileRef: 'model' },
    model: { isa: 'PBXFileReference', path: 'Model.xcdatamodeld', sourceTree: '<group>' },
  }
  const visited: [string, string][] = []
  xcodeTargetMemberVisitor(objects)(
    'target',
    (id) => (id === 'model' ? 'C:\\app\\ios\\Model.xcdatamodeld' : null),
    () => ['C:\\app\\ios\\Model.xcdatamodeld\\Model.xcdatamodel\\contents'],
    win32.join,
    (file, kind) => visited.push([file, kind]),
  )
  expect(visited).toEqual([
    ['C:/app/ios/Model.xcdatamodeld/Model.xcdatamodel/contents', 'resource'],
  ])
})
