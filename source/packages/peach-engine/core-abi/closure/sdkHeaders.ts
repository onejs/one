// an Apple SDK's, Xcode toolchain's or NDK sysroot's and clang's header never changes within its version,
// so its path stands for its content in an object's cache identity
const sdkHeaderFolders = [
  '.sdk/System/Library/',
  '.sdk/usr/include/',
  '/Toolchains/XcodeDefault.xctoolchain/usr/include/',
  '/toolchains/llvm/prebuilt/*/sysroot/usr/include/',
  '/toolchains/llvm/prebuilt/*/lib/clang/',
] as const
// `*` stands for one folder of any name
const sdkHeaderPath = new RegExp(
  sdkHeaderFolders
    .map((folder) => folder.replaceAll('.', '\\.').replaceAll('*', '[^/]+'))
    .join('|'),
)

// `path` in the `/` form `dependencyPaths` and `portablePaths` give every path they read.
// our wasm sdk's WASI.sdk sysroot changes with every sdk roll, so its headers
// key by content like any other input.
export function isImmutableSdkHeader(path: string): boolean {
  return !path.includes('/WASI.sdk/') && sdkHeaderPath.test(path)
}
