import { createContext, use, useMemo, type ReactElement } from 'react'
import { renderPart, stateAttributes, type PartProps } from './parts'

// Tamagui's ListItem as parts. the Root is an `li`, so a list of them sits
// in a `ul` (a Group.Root can render one); a row the user presses renders as
// the app's button or link, which takes `disabled` itself.

export type ListItemState = { disabled: boolean }
export type ListItemRootProps = PartProps<ListItemState> & { disabled?: boolean }

const ListItemContext = createContext<ListItemState | null>(null)

function useListItem(part: string) {
  const item = use(ListItemContext)
  if (!item) throw new Error(`ListItem.${part} must be inside ListItem.Root`)
  return item
}

export function Root({ disabled = false, ...props }: ListItemRootProps): ReactElement {
  const state = useMemo(() => ({ disabled }), [disabled])
  return (
    <ListItemContext value={state}>
      {renderPart('li', state, stateAttributes({ disabled }), props, 'list-item')}
    </ListItemContext>
  )
}

export function Title(props: PartProps<ListItemState>): ReactElement {
  const state = useListItem('Title')
  return renderPart('div', state, stateAttributes(state), props, 'list-item.title')
}

export function Subtitle(props: PartProps<ListItemState>): ReactElement {
  const state = useListItem('Subtitle')
  return renderPart('div', state, stateAttributes(state), props, 'list-item.subtitle')
}
