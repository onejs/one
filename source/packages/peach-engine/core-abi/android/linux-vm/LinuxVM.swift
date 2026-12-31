// runs one Linux arm64 command on macOS in a Virtualization.framework VM booted from a
// kernel that embeds init.c. the host directories the command names are shared at their
// own paths, so it reads and writes the host's files directly; its stdout and stderr
// stream back and its exit status is ours.
// usage: one-linux-vm <kernel> <system root> <program> [arguments...]
// /system in the guest links to <system root>/system, where the Android linker lives.
// an x86_64 program runs through Rosetta, which the guest mounts from the "rosetta" share
import Foundation
import Virtualization

let arguments = CommandLine.arguments
guard arguments.count >= 4 else {
  FileHandle.standardError.write(
    "usage: one-linux-vm <kernel> <system root> <program> [arguments...]\n".data(using: .utf8)!)
  exit(2)
}
let files = FileManager.default
let kernel = URL(fileURLWithPath: arguments[1])
let system = URL(fileURLWithPath: arguments[2]).appendingPathComponent("system").path
let command = Array(arguments[3...])
let cwd = files.currentDirectoryPath

// URL.resolvingSymlinksInPath drops /private from a path that exists, so ask the kernel
func resolve(_ path: String) -> String {
  guard let real = realpath(path, nil) else { return path }
  defer { free(real) }
  return String(cString: real)
}

// the topmost directory of a path, past the ones macOS guards something in: ~/Desktop in the
// home, com.apple.Music in ~/Library/Caches, removable disks in /Volumes. the file sharing
// opens everything in a directory the guest lists, and macOS asks the user about those
let passed = [NSHomeDirectory() + "/Library/Caches/", "/Volumes/"]
func root(_ path: String) -> String? {
  let parts = path.split(separator: "/")
  let directories = parts.indices.map { "/" + parts[...$0].joined(separator: "/") }
    .prefix { access($0 + "/.", F_OK) == 0 }
  return directories.first { directory in !passed.contains { $0.hasPrefix(directory + "/") } }
    ?? directories.last
}
let paths = [cwd, system, NSTemporaryDirectory()] + command.map {
  $0.hasPrefix("-") ? String($0.split(separator: "=", maxSplits: 1).last ?? "") : $0
}
let named = paths.filter { $0.hasPrefix("/") }
let direct = Set((named + named.map(resolve)).compactMap(root) + ["/tmp", "/var"])
let all = direct.union(direct.map(resolve).compactMap(root))
// one inside another is reached through it
let roots = Set(all.filter { inner in !all.contains { inner.hasPrefix($0 + "/") } })
// a link at the top, like /tmp, is a link in the guest too; any other holds what it leads to
let links = roots.filter { resolve($0) != $0 && $0.lastIndex(of: "/") == $0.startIndex }
let shares = roots.subtracting(links).sorted()

// e_machine of an x86-64 ELF program
let header = FileHandle(forReadingAtPath: command[0])?.readData(ofLength: 20) ?? Data()
let x86 = header.count == 20 && header[18] == 0x3e && header[19] == 0
if x86 {
  switch VZLinuxRosettaDirectoryShare.availability {
  case .installed: break
  case .notInstalled:
    FileHandle.standardError.write(
      "one-linux-vm: install Rosetta to build for x86_64: softwareupdate --install-rosetta --agree-to-license\n"
        .data(using: .utf8)!)
    exit(1)
  default:
    FileHandle.standardError.write(
      "one-linux-vm: this Mac cannot run x86_64 Linux programs\n".data(using: .utf8)!)
    exit(1)
  }
}

let request = URL(fileURLWithPath: NSTemporaryDirectory()).appendingPathComponent(
  "one-linux-vm-" + UUID().uuidString)
try files.createDirectory(at: request, withIntermediateDirectories: false)
defer { try? files.removeItem(at: request) }
func write(_ name: String, _ strings: [String]) throws {
  try Data(strings.map { $0 + "\0" }.joined().utf8).write(
    to: request.appendingPathComponent(name))
}
try write(
  "mounts", shares.enumerated().flatMap { ["m\($0.offset)", $0.element] })
try write(
  "links",
  ["/system", system] + links.flatMap { [$0, resolve($0)] })
if x86 { try Data().write(to: request.appendingPathComponent("rosetta")) }
try write("argv", command)
try write("env", ProcessInfo.processInfo.environment.map { "\($0.key)=\($0.value)" })
try Data(cwd.utf8).write(to: request.appendingPathComponent("cwd"))
try Data(String(Int(Date().timeIntervalSince1970)).utf8).write(
  to: request.appendingPathComponent("time"))
let log = request.appendingPathComponent("console")
files.createFile(atPath: log.path, contents: nil)

let configuration = VZVirtualMachineConfiguration()
let boot = VZLinuxBootLoader(kernelURL: kernel)
boot.commandLine = "console=hvc2 quiet panic=-1"
configuration.bootLoader = boot
configuration.cpuCount = max(
  VZVirtualMachineConfiguration.minimumAllowedCPUCount,
  min(ProcessInfo.processInfo.activeProcessorCount,
    VZVirtualMachineConfiguration.maximumAllowedCPUCount))
// the guest touches pages only as it uses them
let megabyte: UInt64 = 1 << 20
configuration.memorySize = max(
  VZVirtualMachineConfiguration.minimumAllowedMemorySize,
  min(ProcessInfo.processInfo.physicalMemory / 2 / megabyte * megabyte,
    VZVirtualMachineConfiguration.maximumAllowedMemorySize))
func port(_ handle: FileHandle) -> VZVirtioConsoleDeviceSerialPortConfiguration {
  let port = VZVirtioConsoleDeviceSerialPortConfiguration()
  port.attachment = VZFileHandleSerialPortAttachment(
    fileHandleForReading: nil, fileHandleForWriting: handle)
  return port
}
configuration.serialPorts = [
  port(.standardOutput), port(.standardError), port(try FileHandle(forWritingTo: log)),
]
configuration.entropyDevices = [VZVirtioEntropyDeviceConfiguration()]
configuration.directorySharingDevices = ([("one", request.path)] + shares.enumerated().map {
  ("m\($0.offset)", resolve($0.element))
}).map { tag, path in
  let device = VZVirtioFileSystemDeviceConfiguration(tag: tag)
  device.share = VZSingleDirectoryShare(
    directory: VZSharedDirectory(url: URL(fileURLWithPath: path), readOnly: false))
  return device
}
if x86 {
  let rosetta = VZVirtioFileSystemDeviceConfiguration(tag: "rosetta")
  rosetta.share = try VZLinuxRosettaDirectoryShare()
  configuration.directorySharingDevices.append(rosetta)
}
try configuration.validate()

final class Stopped: NSObject, VZVirtualMachineDelegate {
  func finish(_ error: Error?) -> Never {
    let status = (try? String(contentsOf: request.appendingPathComponent("status"), encoding: .utf8))
      .flatMap { Int32($0.trimmingCharacters(in: .whitespacesAndNewlines)) }
    if status == nil {
      let console = (try? String(contentsOf: log, encoding: .utf8)) ?? ""
      FileHandle.standardError.write(
        "one-linux-vm: the Linux VM stopped without a status\(error.map { ": \($0)" } ?? "")\n\(console)"
          .data(using: .utf8)!)
    }
    try? files.removeItem(at: request)
    exit(status ?? 1)
  }
  func guestDidStop(_ virtualMachine: VZVirtualMachine) { finish(nil) }
  func virtualMachine(_ virtualMachine: VZVirtualMachine, didStopWithError error: Error) {
    finish(error)
  }
}
let stopped = Stopped()
let machine = VZVirtualMachine(configuration: configuration)
machine.delegate = stopped
machine.start { result in
  if case .failure(let error) = result { stopped.finish(error) }
}
dispatchMain()
