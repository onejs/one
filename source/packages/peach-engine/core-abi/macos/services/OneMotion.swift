import Foundation
import NitroModules

// macOS has no CMMotionManager, so this answers as the iOS Simulator does: no sensors
final class HybridMacOneMotion: HybridOneMotionSpec {
  func getAvailability() throws -> MotionAvailability {
    MotionAvailability(accelerometer: false, gyroscope: false, magnetometer: false, deviceMotion: false)
  }

  func addListener(
    sensor: MotionSensor,
    intervalMs: Double,
    onReading: @escaping (MotionReading) -> Void,
    onError: @escaping (String, String) -> Void
  ) throws -> () -> Void {
    DispatchQueue.main.async {
      onError("E_MOTION_UNAVAILABLE", "Motion.addListener: \(sensor.stringValue) is unavailable on this device")
    }
    return {}
  }
}
