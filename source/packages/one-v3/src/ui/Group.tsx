import { useMemo, type ReactElement } from 'react'
import {
  GroupContext,
  placeChildren,
  useGroupItem,
  type GroupItemOwnProps,
  type GroupItemState,
  type GroupRootOwnProps,
  type GroupState,
} from './groupContext'
import { renderPart, stateAttributes, type PartProps } from './parts'

// a `div` with the group role. an Item is a `div` by default; rendered as
// the app's control it takes the group's `disabled` unless it sets its own.

export type { GroupItemState, GroupState } from './groupContext'

export type GroupRootProps = Omit<PartProps<GroupState>, keyof GroupRootOwnProps> &
  GroupRootOwnProps
export type GroupItemProps = PartProps<GroupItemState> & GroupItemOwnProps

export function Root({
  orientation = 'vertical',
  disabled = false,
  children,
  ...props
}: GroupRootProps): ReactElement {
  const state = useMemo(() => ({ orientation, disabled }), [orientation, disabled])
  return (
    <GroupContext value={state}>
      {renderPart(
        'div',
        state,
        {
          ...stateAttributes({ orientation, disabled }),
          role: 'group',
          children: placeChildren(children),
        },
        props,
        'group',
      )}
    </GroupContext>
  )
}

export function Item({ forcePlacement, ...props }: GroupItemProps): ReactElement {
  const state = useGroupItem({ forcePlacement })
  const { orientation, disabled, first, last } = state
  return renderPart(
    'div',
    state,
    {
      ...stateAttributes({ orientation, disabled, first, last }),
      ...(props.render && disabled ? { disabled } : null),
    },
    props,
    'group.item',
  )
}
