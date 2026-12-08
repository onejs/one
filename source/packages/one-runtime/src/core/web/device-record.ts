import type { PeachDevice } from '../../web/coreContract'

// peach_device (native/core/peach_core.h)
export function writeDeviceRecord(
  view: DataView,
  offset: number,
  device: PeachDevice,
): void {
  view.setUint32(offset, device.personality, true)
  ;[
    device.width,
    device.height,
    device.scale,
    device.safeTop,
    device.safeRight,
    device.safeBottom,
    device.safeLeft,
    0,
    ...device.cornerRadii,
  ].forEach((value, index) => view.setFloat64(offset + 8 + index * 8, value, true))
  view.setUint32(offset + 64, +device.dark, true)
  const pose = device.duoPose
  view.setUint32(
    offset + 68,
    pose
      ? 1 | (+pose.cover << 1) | (+pose.landscapeLeft << 2) | (+pose.hingePartial << 3)
      : 0,
    true,
  )
}
