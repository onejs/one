import { Children, createContext, isValidElement, use, type ReactNode } from 'react'
import type { Orientation } from './primitives/roving'

// Tamagui's Group: items placed in a row or column whose shared edges the app
// joins. each direct child learns whether it is first or last, as Tamagui's
// indexed children do, so an Item can be styled by its place on both platforms.

export type GroupState = { orientation: Orientation; disabled: boolean }
export type GroupItemState = GroupState & { first: boolean; last: boolean }

export type GroupRootOwnProps = { orientation?: Orientation; disabled?: boolean }
// Tamagui's forcePlacement: an item takes this place whatever its index
export type GroupItemOwnProps = { forcePlacement?: 'first' | 'center' | 'last' }

export const GroupContext = createContext<GroupState | null>(null)
type Place = 'first' | 'middle' | 'last' | 'only'
const PlaceContext = createContext<Place | null>(null)

export function placeChildren(children: ReactNode) {
  const items = Children.toArray(children).filter(isValidElement)
  return items.map((child, index) => (
    <PlaceContext
      key={child.key}
      value={
        items.length === 1
          ? 'only'
          : index === 0
            ? 'first'
            : index === items.length - 1
              ? 'last'
              : 'middle'
      }
    >
      {child}
    </PlaceContext>
  ))
}

export function useGroupItem({ forcePlacement }: GroupItemOwnProps): GroupItemState {
  const group = use(GroupContext)
  const place = use(PlaceContext)
  if (!group || !place) throw new Error('Group.Item must be a direct child of Group.Root')
  return {
    ...group,
    first:
      forcePlacement === 'first' ||
      (forcePlacement !== 'last' && (place === 'first' || place === 'only')),
    last:
      forcePlacement === 'last' ||
      (forcePlacement !== 'first' && (place === 'last' || place === 'only')),
  }
}
