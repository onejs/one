import { readFileSync, writeFileSync } from 'node:fs'
import { dirname, join } from 'node:path'

export function partitionSwiftNitroRegistrations(
  output: string,
  module: string,
  autolinking: string,
  names: readonly string[],
) {
  return new Map(
    names.map((name) => {
      const swift = partitionSwiftServiceFactories(autolinking, name, [name])
      const native = join(output, name + '-registration.mm')
      writeFileSync(
        native,
        `#include <NitroModules/HybridObjectRegistry.hpp>
#include "${module}-Swift-Cxx-Umbrella.hpp"
#include "Hybrid${name}SpecSwift.hpp"

__attribute__((constructor)) static void register${name}() {
  using namespace margelo::nitro;
  HybridObjectRegistry::registerHybridObjectConstructor("${name}", []() -> std::shared_ptr<HybridObject> {
    return ${module}::${module}Autolinking${name}::create${name}();
  });
}
`,
      )
      return [name, { swift, native }]
    }),
  )
}

export function deferredNitroSources(
  output: string,
  module: string,
  registration: string,
  selection?: { framework: string; services: readonly string[]; isolate?: string },
) {
  const source = readFileSync(registration, 'utf8')
  const all = [...source.matchAll(/registerHybridObjectConstructor\(\s*"(\w+)"/g)].map(
    ([, name]) => name,
  )
  const names = selection ? all.filter((name) => selection.services.includes(name)) : all
  if (
    !names.length ||
    names.some((name) => !source.includes(`${module}Autolinking::create${name}()`))
  )
    return

  const framework = selection?.framework ?? module
  const partition = framework + (selection?.isolate ?? '')
  const factoryClass = module + 'Autolinking' + (selection ? partition : '')
  const factory = join(output, partition + '-deferred-factory.mm')
  const registry = join(output, partition + '-deferred-registry.mm')
  const shared = '#include <NitroModules/HybridObjectRegistry.hpp>\n'
  let registrations = selection && !selection.isolate ? source : ''
  for (const name of registrations ? names : []) {
    const block = new RegExp(
      'HybridObjectRegistry::registerHybridObjectConstructor\\(\\s*"' +
        name +
        '"[\\s\\S]*?\\n\\s*\\);',
    )
    if (!block.test(registrations))
      throw new Error('missing native constructor for ' + name)
    registrations = registrations.replace(block, '')
  }
  writeFileSync(
    factory,
    shared +
      '#include ' +
      JSON.stringify(module + '-Swift-Cxx-Umbrella.hpp') +
      '\n' +
      names
        .map(
          (name) => `#include "Hybrid${name}SpecSwift.hpp"
extern "C" __attribute__((visibility("default"))) void OneCreate${name}(
    std::shared_ptr<margelo::nitro::HybridObject>* instance) {
  *instance = ${module}::${factoryClass}::create${name}();
}
`,
        )
        .join(''),
  )
  writeFileSync(
    registry,
    registrations +
      '\n' +
      shared +
      `#import <Foundation/Foundation.h>
#include <dlfcn.h>
#include <stdexcept>

extern "C" __attribute__((weak)) void PeachRegisterDeferredHybridLoader(const char* name, void (*load)());

static void* load${framework}() {
  static void* image = [] {
    NSString* path = [NSBundle.mainBundle.privateFrameworksPath
        stringByAppendingPathComponent:@"${framework}.framework/${framework}"];
    void* handle = dlopen(path.fileSystemRepresentation, RTLD_NOW | RTLD_LOCAL);
    if (!handle) throw std::runtime_error(dlerror());
    return handle;
  }();
  return image;
}

static void warm${framework}() { (void)load${framework}(); }

__attribute__((constructor)) static void register${framework}() {
  using namespace margelo::nitro;
  using Factory = void (*)(std::shared_ptr<HybridObject>*);
` +
      names
        .map(
          (
            name,
          ) => `  if (PeachRegisterDeferredHybridLoader) PeachRegisterDeferredHybridLoader("${name}", warm${framework});
  HybridObjectRegistry::registerHybridObjectConstructor("${name}", [] {
    static auto factory = reinterpret_cast<Factory>(dlsym(load${framework}(), "OneCreate${name}"));
    if (!factory) throw std::runtime_error(dlerror());
    std::shared_ptr<HybridObject> instance;
    factory(&instance);
    return instance;
  });
`,
        )
        .join('') +
      '}\n',
  )
  return { factory, registry }
}

export function staticDeferredServiceRegistry(output: string, name: string) {
  const file = join(output, name + '-static-registry.mm')
  writeFileSync(
    file,
    `#include <NitroModules/HybridObjectRegistry.hpp>
extern "C" void OneCreate${name}(std::shared_ptr<margelo::nitro::HybridObject>*);
__attribute__((constructor)) static void register${name}() {
  using namespace margelo::nitro;
  HybridObjectRegistry::registerHybridObjectConstructor("${name}", [] {
    std::shared_ptr<HybridObject> instance;
    OneCreate${name}(&instance);
    return instance;
  });
}
`,
  )
  return file
}

export function partitionSwiftServiceFactories(
  autolinking: string,
  framework: string,
  names: readonly string[],
) {
  const original = readFileSync(autolinking, 'utf8')
  const module = /public final class (\w+Autolinking) \{/.exec(original)?.[1]
  const bridge = /  public typealias bridge = [^\n]+/.exec(original)?.[0]
  if (!module || !bridge) throw new Error('missing generated Swift native factory class')
  let host = original
  const methods = names.map((name) => {
    const pattern = new RegExp(
      '  public static func (?:create' +
        name +
        '|is' +
        name +
        'Recyclable)\\(' +
        '[\\s\\S]*?\\n  \\}',
      'g',
    )
    const selected = [...host.matchAll(pattern)].map(([method]) => method)
    if (selected.length !== 2) throw new Error('missing Swift native factory for ' + name)
    host = host.replace(pattern, '')
    return selected.join('\n')
  })
  const factory = module + framework
  const deferred = join(dirname(autolinking), factory + '.swift')
  writeFileSync(autolinking, host)
  writeFileSync(
    deferred,
    'import NitroModules\n\npublic final class ' +
      factory +
      ' {\n' +
      bridge +
      '\n\n' +
      methods.join('\n\n') +
      '\n}\n',
  )
  return deferred
}

export function deferAppleSignInStyle(style: string, framework: string) {
  const source = readFileSync(style, 'utf8')
  const accountImport = '#if ONE_GROUP_ACCOUNT\nimport AuthenticationServices\n#endif\n'
  const apply = 'view = view.oneNativeSDKSignInWithAppleButtonStyle(value, emit: emit)'
  const block =
    /#if ONE_GROUP_ACCOUNT\n(  @OneNativeErasedView fileprivate func oneNativeSDKSignInWithAppleButtonStyle\([\s\S]*?\n  \})\n#endif/
  const implementation = block.exec(source)?.[1]
  const builder = /^@resultBuilder enum OneNativeErasedView (\{[\s\S]*?^\})$/m.exec(
    source,
  )?.[1]
  if (
    !implementation ||
    !builder ||
    !source.includes(accountImport) ||
    !source.includes(apply)
  )
    throw new Error('missing the generated Sign in with Apple style adapter')

  const output = join(dirname(style), 'OneDeferredAppleSignInStyle.swift')
  writeFileSync(
    output,
    `import AuthenticationServices
import SwiftUI

@resultBuilder private enum OneDeferredAppleErasedView ${builder}

extension View {
${implementation.replace('@OneNativeErasedView', '@OneDeferredAppleErasedView')}
}

@_cdecl("OneApplyAppleSignInStyle")
public func oneApplyAppleSignInStyle(_ view: UnsafeMutableRawPointer, _ value: UnsafeRawPointer) {
  let target = view.assumingMemoryBound(to: AnyView.self)
  target.pointee = target.pointee.oneNativeSDKSignInWithAppleButtonStyle(
    value.assumingMemoryBound(to: String.self).pointee, emit: { _, _ in }
  )
}
`,
  )
  writeFileSync(
    style,
    source
      .replace(accountImport, 'import Darwin\n')
      .replace(apply, 'oneApplyDeferredAppleSignInStyle(&view, value)')
      .replace(block, '') +
      `
#if ONE_GROUP_ACCOUNT
private typealias AppleSignInStyle = @convention(c) (UnsafeMutableRawPointer, UnsafeRawPointer) -> Void
private let deferredAppleSignInStyle: AppleSignInStyle = {
  let path = Bundle.main.privateFrameworksURL!.appendingPathComponent("${framework}.framework/${framework}").path
  guard let image = dlopen(path, RTLD_NOW | RTLD_LOCAL), let entry = dlsym(image, "OneApplyAppleSignInStyle") else {
    preconditionFailure("could not load Sign in with Apple style")
  }
  return unsafeBitCast(entry, to: AppleSignInStyle.self)
}()
private func oneApplyDeferredAppleSignInStyle(_ view: inout AnyView, _ value: String) {
  withUnsafeMutablePointer(to: &view) { view in
    withUnsafePointer(to: value) { value in deferredAppleSignInStyle(view, value) }
  }
}
#endif
`,
  )
  return output
}

export function deferAppleSignInButton(view: string, framework: string) {
  const source = readFileSync(view, 'utf8')
  const marker = 'private func oneNativeAppleScopes'
  const start = source.indexOf(marker)
  const end = source.lastIndexOf('#endif')
  const surface = 'SignInWithAppleButtonSurface(model: model)'
  if (start < 0 || end < start || !source.includes(surface))
    throw new Error('missing the generated Sign in with Apple button')

  const request = `private struct AppleSignInRequest {
  let requestedScopes: [String]
  let nonce: String
  let label: String
  let completion: (String, String, String, String, String, String, String, String) -> Void
}`
  const output = join(dirname(view), 'OneDeferredAppleSignInButton.swift')
  const implementation = source
    .slice(start, end)
    .replace(
      '@ObservedObject var model: SignInWithAppleButtonModel',
      'let model: AppleSignInRequest',
    )
  writeFileSync(
    output,
    `import AuthenticationServices
import SwiftUI

${request}

${implementation}
@_cdecl("OneCreateAppleSignInButton")
public func oneCreateAppleSignInButton(_ request: UnsafeRawPointer, _ output: UnsafeMutableRawPointer) {
  let model = request.assumingMemoryBound(to: AppleSignInRequest.self).pointee
  output.assumingMemoryBound(to: AnyView.self).pointee = AnyView(SignInWithAppleButtonSurface(model: model))
}
`,
  )
  writeFileSync(
    view,
    source
      .slice(0, start)
      .replace('import AuthenticationServices', 'import Darwin')
      .replace(surface, 'oneDeferredAppleSignInButton(model)') +
      `${request}

private typealias AppleSignInButtonFactory = @convention(c) (UnsafeRawPointer, UnsafeMutableRawPointer) -> Void
private let appleSignInButtonFactory: AppleSignInButtonFactory = {
  let path = Bundle.main.privateFrameworksURL!.appendingPathComponent("${framework}.framework/${framework}").path
  guard let image = dlopen(path, RTLD_NOW | RTLD_LOCAL), let entry = dlsym(image, "OneCreateAppleSignInButton") else {
    preconditionFailure("could not load Sign in with Apple button")
  }
  return unsafeBitCast(entry, to: AppleSignInButtonFactory.self)
}()

private func oneDeferredAppleSignInButton(_ model: SignInWithAppleButtonModel) -> AnyView {
  let request = AppleSignInRequest(
    requestedScopes: model.requestedScopes, nonce: model.nonce,
    label: model.label, completion: model.completion
  )
  var result = AnyView(EmptyView())
  withUnsafePointer(to: request) { request in
    withUnsafeMutablePointer(to: &result) { result in appleSignInButtonFactory(request, result) }
  }
  return result
}
#endif
`,
  )
  return output
}
