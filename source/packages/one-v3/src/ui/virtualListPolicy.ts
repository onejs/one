import { Values } from '../platform/values'
import { virtualListSpring } from './virtualListSpring'
import type {
  ChangeMotion,
  ListChange,
  VirtualListMotion,
  VirtualListProps,
} from './virtualListTypes'

export const listChanges = [
  'prepend',
  'append',
  'insert',
  'move',
  'remove',
  'resize',
] as const
const defaultDriver = Values.spring(1, virtualListSpring())

export function changeMotion(
  motion: VirtualListMotion | undefined,
  change: ListChange,
  override?: ChangeMotion | null,
) {
  const policy =
    override === undefined ? (motion === true ? undefined : motion?.[change]) : override
  if (policy === null || (policy === undefined && (!motion || change === 'prepend')))
    return null
  return {
    layout: policy?.layout === undefined ? defaultDriver : policy.layout,
    animate: policy?.animate,
  }
}

export function followThreshold(
  followEnd: VirtualListProps<unknown>['followEnd'],
  defaultPixels: number,
): { value: number; relative: boolean } | undefined {
  if (!followEnd) return undefined
  const threshold = typeof followEnd === 'object' ? followEnd.threshold : undefined
  const relative = typeof threshold === 'string'
  if (relative && !/^\d*\.?\d+%$/.test(threshold))
    throw new RangeError('followEnd threshold must be pixels or a percentage')
  const value = relative
    ? Number.parseFloat(threshold) / 100
    : (threshold ?? defaultPixels)
  if (!Number.isFinite(value) || value < 0)
    throw new RangeError('followEnd threshold must be finite and nonnegative')
  return { value, relative }
}
