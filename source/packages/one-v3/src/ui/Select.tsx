import {
  createContext,
  use,
  useCallback,
  useEffect,
  useId,
  useImperativeHandle,
  useLayoutEffect,
  useMemo,
  useRef,
  useState,
  type ChangeEvent,
  type KeyboardEvent,
  type PointerEvent as ReactPointerEvent,
  type ReactElement,
  type ReactNode,
  type Ref,
  type RefObject,
  type SyntheticEvent,
} from 'react'
import { FieldContext, fieldControlProps, useFieldControl } from './fieldContext'
import {
  controlAttributes,
  renderPart,
  stateAttributes,
  useMergedRefs,
  type PartProps,
} from './parts'
import { PopupSheet } from './popupSheet'
import {
  alignToItem,
  keepOver,
  revealInList,
  type AlignedPlacement,
} from './primitives/alignToItem'
import { changeDetails } from './primitives/changeDetails'
import { useFlag } from './primitives/flag'
import { flushPopupChanges } from './primitives/flushPopupChanges'
import { tabbableBeside } from './primitives/focus'
import { useFormReset, VISUALLY_HIDDEN } from './primitives/formInput'
import { listIndex, pageSize } from './primitives/listNavigation'
import {
  placementStyle,
  popupStateAttributes,
  usePopoverEngine,
  useSheetPresentation,
  type PopoverEngine,
} from './primitives/popover'
import { followPress } from './primitives/pressRelease'
import { useScrollLock } from './primitives/scrollLock'
import { createTypeahead, isTypeaheadKey, type Typeahead } from './primitives/typeahead'
import {
  lookupItem,
  toValueList,
  type SelectItemProps,
  type SelectItemState,
  type SelectLabelState,
  type SelectOpenChangeReason,
  type SelectPopupProps,
  type SelectPopupState,
  type SelectRootProps,
  type SelectScrollArrowState,
  type SelectTriggerState,
  type SelectValueChangeReason,
  type SelectValueProps,
  type SelectValueState,
} from './selectTypes'
import type { StyleCSSProperties } from '../jsx'

// web: a combobox button and a popover="auto" listbox, the browser owning light
// dismiss, Escape and stacking. a mouse press opens on its way down, and a
// release over an item after a drag or a held press picks it, as native selects
// do. the list opens with the selected item over the value unless a touch
// opened it or it would not fit, and is anchored above or below otherwise.
// items stay mounted while closed, so the value's label, typeahead on the
// closed trigger and autofill all read them.

export type {
  SelectActions,
  SelectItemProps,
  SelectItemState,
  SelectItems,
  SelectLabelState,
  SelectOpenChangeDetails,
  SelectOpenChangeReason,
  SelectPopupProps,
  SelectPopupState,
  SelectRootProps,
  SelectScrollArrowState,
  SelectTriggerState,
  SelectValue,
  SelectValueChangeDetails,
  SelectValueChangeReason,
  SelectValueProps,
  SelectValueState,
} from './selectTypes'

type OpenFocus = 'selected' | 'first' | 'last'
type Opener = 'mouse' | 'touch' | 'keyboard'

type SelectContextValue = {
  engine: Omit<PopoverEngine<SelectOpenChangeReason>, 'triggerRef'> & {
    triggerRef: Ref<HTMLElement>
  }
  selected: string[]
  multiple: boolean
  disabled: boolean
  readOnly: boolean
  required: boolean
  aligned: AlignedPlacement | undefined
  scroll: { up: boolean; down: boolean }
  labelId: string
  hasLabel: boolean
  setHasLabel: (has: boolean) => void
  label: (value: string) => ReactNode
  setLabel: (value: string, label: string) => void
  open: (event: SyntheticEvent | undefined, opener: Opener, focus: OpenFocus) => void
  pick: (value: string, event: SyntheticEvent | Event) => void
  commit: (
    value: string,
    reason: SelectValueChangeReason,
    event: Event | undefined,
  ) => void
  typeahead: Typeahead
  setAlignItemWithTrigger: (align: boolean) => void
  listRef: RefObject<HTMLElement | null>
  valueRef: RefObject<HTMLElement | null>
  popupElement: RefObject<HTMLElement | null>
  // false for a pointer that has not moved: WebKit repeats a still pointer's
  // move while the list scrolls under it
  pointerMoved: (event: ReactPointerEvent) => boolean
  updateScroll: () => void
}

const SelectContext = createContext<SelectContextValue | null>(null)

function useSelect(part: string) {
  const context = use(SelectContext)
  if (!context) throw new Error(`Select.${part} must be inside Select.Root`)
  return context
}

const OPTION = '[role="option"]'
const ENABLED_OPTION = '[role="option"]:not([aria-disabled="true"])'

// the popup is a column, so its list takes what its scroll arrows leave
const SELECT_CSS =
  '[data-one-ui-select-popup]:popover-open{display:flex;flex-direction:column;overflow:hidden}[data-one-ui-select-list]{overflow-y:auto;overscroll-behavior:contain;min-height:0;flex:1 1 auto}'

function options(popup: HTMLElement | null, selector = ENABLED_OPTION) {
  return popup ? Array.from(popup.querySelectorAll<HTMLElement>(selector)) : []
}

// what an option is found by: its label prop, its ItemText, or all its text
function optionText(option: HTMLElement) {
  return (
    option.dataset.label ??
    option.querySelector('[data-one-ui-item-text]')?.textContent ??
    option.textContent ??
    ''
  )
}

export function Root<Multiple extends boolean = false>(
  props: SelectRootProps<Multiple>,
): ReactElement
export function Root({
  value,
  defaultValue,
  onValueChange,
  multiple = false,
  open: openProp,
  defaultOpen = false,
  onOpenChange,
  onOpenChangeComplete,
  actionsRef,
  items,
  disabled: disabledProp = false,
  readOnly = false,
  required = false,
  name: nameProp,
  form,
  modal = true,
  presentation,
  children,
}: SelectRootProps<boolean>) {
  const sheet = useSheetPresentation(presentation)
  const field = use(FieldContext)
  const disabled = disabledProp || (field?.state.disabled ?? false)
  const name = nameProp ?? field?.state.name
  const fieldChange = field?.onChange
  const [inner, setInner] = useState(() => toValueList(defaultValue) ?? [])
  const controlledSelected = useMemo(() => toValueList(value), [value])
  const selected = controlledSelected ?? inner
  const [labels, setLabels] = useState<ReadonlyMap<string, string>>(() => new Map())
  const [aligned, setAligned] = useState<AlignedPlacement>()
  const [scroll, setScroll] = useState({ up: false, down: false })
  const [hasLabel, setHasLabel] = useState(false)
  const [opener, setOpener] = useState<Opener>('mouse')
  const [typeahead] = useState(() => createTypeahead())
  const labelId = useId()
  const openFocus = useRef<OpenFocus>('selected')
  const popupConfig = useRef({ alignItemWithTrigger: true })
  const listRef = useRef<HTMLElement | null>(null)
  const valueRef = useRef<HTMLElement | null>(null)
  const popupElement = useRef<HTMLElement | null>(null)
  const triggerElement = useRef<HTMLElement | null>(null)
  const hiddenInput = useRef<HTMLInputElement | null>(null)
  const lastPointer = useRef({ x: Number.NaN, y: Number.NaN })
  // set while the popup follows the `open` prop, which reports nothing
  const following = useRef(false)

  const engine = usePopoverEngine<SelectOpenChangeReason>({
    // a controlled list refuses a press or dismiss the app does not take before
    // it shows or hides, rather than opening and closing again
    open: openProp,
    openReason: 'trigger-press',
    dismissReason: 'outside-press',
    sheet,
    onOpenChange: (next, details) => {
      if (!following.current) onOpenChange?.(next, details)
    },
    onOpenChangeComplete,
    focusOnOpen: (popup) => {
      const list = options(popup)
      const chosen = list.find(
        (option) => option.getAttribute('aria-selected') === 'true',
      )
      const target = chosen ?? (openFocus.current === 'last' ? list.at(-1) : list[0])
      // this runs after the options are shown, so one may already have focus.
      if (!popup.contains(document.activeElement))
        (target ?? popup).focus({ preventScroll: true })
    },
  })
  const { close, show } = engine

  const updateScroll = useCallback(() => {
    const list = listRef.current ?? popupElement.current
    if (!list) return
    const up = list.scrollTop > 0
    const down = list.scrollTop + list.clientHeight < list.scrollHeight - 1
    setScroll((current) =>
      current.up === up && current.down === down ? current : { up, down },
    )
  }, [])

  // runs in the task that opened the popup, before its first paint
  const place = useCallback(
    (by: Opener) => {
      const popup = popupElement.current
      const trigger = triggerElement.current
      if (!popup || !trigger || !popup.matches(':popover-open')) return
      const list = listRef.current ?? popup
      const item =
        options(popup, OPTION).find(
          (option) => option.getAttribute('aria-selected') === 'true',
        ) ?? options(popup)[0]
      flushPopupChanges(() => setAligned(undefined))
      const placed =
        popupConfig.current.alignItemWithTrigger && by !== 'touch' && item
          ? alignToItem({
              popup,
              list,
              item: item.querySelector<HTMLElement>('[data-one-ui-item-text]') ?? item,
              target: valueRef.current ?? trigger,
              cover: trigger,
            })
          : undefined
      flushPopupChanges(() => setAligned(placed))
      if (placed) list.scrollTop = placed.scrollTop
      else if (item) revealInList(list, item)
      // scroll arrows that mount take room from the list, so the item is
      // aligned again once they show
      flushPopupChanges(updateScroll)
      const value = valueRef.current
      if (placed && item && value) {
        const text = item.querySelector<HTMLElement>('[data-one-ui-item-text]') ?? item
        const left = keepOver(popup, list, text, value)
        if (left) {
          // a list scrolled to its end shortens; one at its start moves down
          flushPopupChanges(() =>
            setAligned(
              left > 0
                ? { ...placed, maxHeight: placed.maxHeight - left }
                : {
                    ...placed,
                    top: placed.top - left,
                    maxHeight: placed.maxHeight + left,
                  },
            ),
          )
          keepOver(popup, list, text, value)
        }
        flushPopupChanges(updateScroll)
      }
    },
    [updateScroll],
  )

  const openPopup = useCallback(
    (event: SyntheticEvent | undefined, by: Opener, focus: OpenFocus) => {
      // a read-only select shows its value and offers no other, as Base UI's
      if (disabled || readOnly) return
      openFocus.current = focus
      setOpener(by)
      show('trigger-press', event)
      place(by)
    },
    [disabled, readOnly, show, place],
  )

  // the popup follows the `open` prop, and `defaultOpen` once, outside the
  // commit so the popup can be placed synchronously, ahead of the engine's own
  // catch-up a frame later, which would show it unplaced
  const initial = useRef(defaultOpen)
  useLayoutEffect(() => {
    const target = openProp ?? (initial.current ? true : undefined)
    if (target === undefined) return
    const shown = engine.sheet
      ? engine.open
      : (popupElement.current?.matches(':popover-open') ?? engine.open)
    if (target === shown) {
      initial.current = false
      return
    }
    let canceled = false
    queueMicrotask(() => {
      if (canceled) return
      initial.current = false
      following.current = true
      if (target) openPopup(undefined, 'keyboard', 'selected')
      else close('imperative-action', undefined)
      following.current = false
    })
    return () => {
      canceled = true
    }
  }, [openProp, engine.open, engine.sheet, openPopup, close])

  // opening or closing the list starts a new search, as floating ui's typeahead does
  useLayoutEffect(() => {
    typeahead.reset()
  }, [engine.open, typeahead])

  // an aligned list no longer lines up once the window resizes
  useEffect(() => {
    if (!aligned || !engine.open) return
    const onResize = () => close('window-resize', undefined)
    window.addEventListener('resize', onResize)
    return () => window.removeEventListener('resize', onResize)
  }, [aligned, engine.open, close])

  useScrollLock(engine.open && modal && opener !== 'touch')

  useImperativeHandle(
    actionsRef,
    () => ({ close: () => close('imperative-action', undefined) }),
    [close],
  )

  const commit = useCallback(
    (item: string, reason: SelectValueChangeReason, event: Event | undefined) => {
      if (readOnly) return
      const has = selected.includes(item)
      if (!multiple && has) return
      const next = multiple
        ? has
          ? selected.filter((entry) => entry !== item)
          : [...selected, item]
        : [item]
      const details = changeDetails(reason, event)
      onValueChange?.(multiple ? next : (next[0] ?? null), details)
      if (details.canceled) return
      setInner(next)
      fieldChange?.(multiple ? next : (next[0] ?? null))
    },
    [readOnly, selected, multiple, onValueChange, fieldChange],
  )

  const pick = useCallback(
    (item: string, event: SyntheticEvent | Event) => {
      const synthetic = 'nativeEvent' in event ? event : undefined
      commit(item, 'item-press', 'nativeEvent' in event ? event.nativeEvent : event)
      if (!multiple) close('item-press', synthetic)
    },
    [commit, multiple, close],
  )

  const setLabel = useCallback((item: string, text: string) => {
    setLabels((current) => {
      if (current.get(item) === text) return current
      const next = new Map(current)
      next.set(item, text)
      return next
    })
  }, [])

  const label = useCallback(
    (item: string): ReactNode => lookupItem(items, item) ?? labels.get(item) ?? item,
    [items, labels],
  )

  // a form reset restores the default value
  useFormReset(hiddenInput, () => {
    const next = toValueList(defaultValue) ?? []
    const details = changeDetails<SelectValueChangeReason>('form-reset')
    onValueChange?.(multiple ? next : (next[0] ?? null), details)
    if (details.canceled) return
    setInner(next)
    fieldChange?.(multiple ? next : (next[0] ?? null))
  })
  // the trigger is a button, so a press on the Label focuses it as it focuses
  // a native select, without opening the list
  useFieldControl(field, {
    id: engine.triggerId,
    name: nameProp,
    value: multiple ? selected : (selected[0] ?? null),
    required,
    disabled: disabledProp,
    labelable: false,
    input: () => hiddenInput.current,
    focus: () => {
      triggerElement.current?.focus()
      return triggerElement.current !== null
    },
  })

  const triggerRef = useMergedRefs(engine.triggerRef, triggerElement)
  const setAlignItemWithTrigger = useCallback((align: boolean) => {
    popupConfig.current = { alignItemWithTrigger: align }
  }, [])
  const pointerMoved = useCallback((event: ReactPointerEvent) => {
    const last = lastPointer.current
    if (last.x === event.clientX && last.y === event.clientY) return false
    lastPointer.current = { x: event.clientX, y: event.clientY }
    return true
  }, [])
  const context = useMemo<SelectContextValue>(
    () => ({
      engine: { ...engine, triggerRef },
      selected,
      multiple,
      disabled,
      readOnly,
      required,
      aligned,
      scroll,
      labelId,
      hasLabel,
      setHasLabel,
      label,
      setLabel,
      open: openPopup,
      pick,
      commit,
      typeahead,
      setAlignItemWithTrigger,
      listRef,
      valueRef,
      popupElement,
      pointerMoved,
      updateScroll,
    }),
    [
      engine,
      triggerRef,
      selected,
      multiple,
      disabled,
      readOnly,
      required,
      aligned,
      scroll,
      labelId,
      hasLabel,
      label,
      setLabel,
      openPopup,
      pick,
      commit,
      typeahead,
      setAlignItemWithTrigger,
      pointerMoved,
      updateScroll,
    ],
  )

  return (
    <SelectContext value={context}>
      <style href="one-ui-select" precedence="one-ui">
        {SELECT_CSS}
      </style>
      {children}
      {/* the form control: validation, autofill and focus lead to the trigger */}
      <input
        ref={hiddenInput}
        aria-hidden
        tabIndex={-1}
        name={multiple ? undefined : name}
        form={form}
        value={selected.join(',')}
        required={required && !selected.length}
        disabled={disabled}
        style={VISUALLY_HIDDEN}
        onFocus={() => triggerElement.current?.focus()}
        onChange={(event: ChangeEvent<HTMLInputElement>) => {
          const typed = event.target.value.trim().toLocaleLowerCase()
          const match = options(popupElement.current).find(
            (option) =>
              option.dataset.value?.toLocaleLowerCase() === typed ||
              optionText(option).trim().toLocaleLowerCase() === typed,
          )
          if (match?.dataset.value !== undefined) {
            commit(match.dataset.value, 'autofill', event.nativeEvent)
          }
        }}
      />
      {multiple && name
        ? selected.map((entry) => (
            <input
              key={entry}
              type="hidden"
              name={name}
              form={form}
              value={entry}
              disabled={disabled}
            />
          ))
        : null}
    </SelectContext>
  )
}

// names the select; a press on it focuses the trigger
export function Label(props: PartProps<SelectLabelState>) {
  const select = useSelect('Label')
  const { setHasLabel } = select
  useLayoutEffect(() => {
    setHasLabel(true)
    return () => setHasLabel(false)
  }, [setHasLabel])
  return renderPart(
    'div',
    { disabled: select.disabled },
    {
      id: select.labelId,
      ...stateAttributes({ disabled: select.disabled }),
      onClick: () => document.getElementById(select.engine.triggerId)?.focus(),
    },
    props,
    'select.label',
  )
}

export function Trigger({ id, ...props }: PartProps<SelectTriggerState>) {
  const select = useSelect('Trigger')
  const field = use(FieldContext)
  const { engine, disabled, readOnly, selected, typeahead } = select
  // the app's id names the trigger its label and list point at
  const { setTriggerId } = engine
  useLayoutEffect(() => setTriggerId(id), [id, setTriggerId])
  // set from the press that opened the list on its way down until its click
  const pressOpened = useFlag()
  // a press on a span or div trigger of an open list light-dismisses it on lift
  const pressedOpen = useFlag()
  const pressedByMouse = useFlag()
  const state = { open: engine.open, disabled, readOnly, placeholder: !selected.length }
  const onPointerDown = (event: ReactPointerEvent<HTMLElement>) => {
    pressedOpen.set(engine.open)
    pressedByMouse.set(event.pointerType !== 'touch')
    if (
      disabled ||
      engine.open ||
      engine.sheet ||
      event.button !== 0 ||
      event.pointerType === 'touch' ||
      // the browser light-dismisses a popover on the pointerup of a press whose
      // trigger is not its invoker, so a rendered span or div opens on click
      !(event.currentTarget instanceof HTMLButtonElement)
    ) {
      return
    }
    pressOpened.set(true)
    select.open(event, 'mouse', 'selected')
    followPress(event, event.currentTarget, () => select.popupElement.current, {
      item: ENABLED_OPTION,
      pick: (option, up) => {
        if (option.dataset.value !== undefined) select.pick(option.dataset.value, up)
      },
      cancel: () => engine.close('cancel-open', undefined),
      // the click this release makes, if any, still sees the flag
      released: () => setTimeout(() => pressOpened.set(false)),
    })
  }
  return renderPart(
    'button',
    state,
    {
      ...stateAttributes({
        popupOpen: engine.open,
        disabled,
        readonly: readOnly,
        placeholder: state.placeholder,
      }),
      ...fieldControlProps(field, engine.triggerId),
      ref: engine.triggerRef,
      id: engine.triggerId,
      type: 'button',
      role: 'combobox',
      disabled,
      // the invoker, so a press on it is no light dismiss; script opens the list
      popoverTarget: disabled ? undefined : engine.popupId,
      'aria-haspopup': 'listbox',
      'aria-expanded': engine.open,
      'aria-controls': engine.popupId,
      'aria-labelledby': select.hasLabel ? select.labelId : field?.labelId,
      'aria-disabled': disabled || undefined,
      'aria-readonly': readOnly || undefined,
      'aria-required': select.required || undefined,
      style: { anchorName: engine.anchorName },
      onPointerDown,
      onFocus: () => field?.onFocus(),
      // focus moving into the list stays within the field
      onBlur: (event) => {
        const to = event.relatedTarget
        if (to instanceof Node && select.popupElement.current?.contains(to)) return
        field?.onBlur()
      },
      onClick: (event) => {
        event.preventDefault()
        const wasOpen = pressedOpen.take()
        if (pressOpened.take()) return
        if (wasOpen) {
          if (engine.open) engine.close('trigger-press', event)
          return
        }
        if (disabled) return
        if (engine.open) engine.close('trigger-press', event)
        else
          select.open(
            event,
            event.detail === 0 ? 'keyboard' : pressedByMouse.take() ? 'mouse' : 'touch',
            'selected',
          )
      },
      onKeyDown: (event: KeyboardEvent<HTMLElement>) => {
        if (disabled || engine.open) return
        if (event.key === 'ArrowDown' || event.key === 'ArrowUp') {
          event.preventDefault()
          select.open(event, 'keyboard', event.key === 'ArrowDown' ? 'first' : 'last')
          return
        }
        if (!isTypeaheadKey(event)) return
        if (event.key === ' ' && !typeahead.typing(event.timeStamp)) return
        // typing on the closed trigger picks the match, as a native select does
        event.preventDefault()
        if (select.multiple || readOnly) return
        const list = options(select.popupElement.current)
        const current = list.findIndex((option) => option.dataset.value === selected[0])
        const match = typeahead.match(
          event.key,
          event.timeStamp,
          list.map(optionText),
          current,
        )
        const chosen = match === undefined ? undefined : list[match]?.dataset.value
        if (chosen !== undefined) select.commit(chosen, 'typeahead', event.nativeEvent)
      },
    },
    props,
    'select.trigger',
  )
}

// the selected item's label, a multiple select's labels joined, or the
// placeholder; a function child renders the value itself
export function Value({ placeholder, children, ...props }: SelectValueProps) {
  const select = useSelect('Value')
  const empty = !select.selected.length
  const content =
    typeof children === 'function'
      ? children(select.multiple ? select.selected : (select.selected[0] ?? null))
      : (children ??
        (empty
          ? placeholder
          : select.selected.flatMap((entry, index) =>
              index ? [', ', select.label(entry)] : [select.label(entry)],
            )))
  return renderPart(
    'span',
    { placeholder: empty },
    {
      ref: select.valueRef,
      ...stateAttributes({ placeholder: empty }),
      children: content,
    },
    props,
    'select.value',
  )
}

export function Icon(props: PartProps<object>) {
  return renderPart('span', {}, { 'aria-hidden': true }, props, 'select.icon')
}

// the listbox. it opens with the selected item over the value
// (`alignItemWithTrigger`), or against the trigger at `side` and `align` where
// that would not fit or a touch opened it.
export function Popup({
  side = 'bottom',
  align = 'start',
  sideOffset = 4,
  alignOffset,
  collisionPadding,
  alignItemWithTrigger = true,
  ...props
}: SelectPopupProps) {
  const select = useSelect('Popup')
  const { engine, aligned, typeahead, setAlignItemWithTrigger } = select
  const popupRef = useMergedRefs(engine.popupRef, select.popupElement)
  useLayoutEffect(() => {
    setAlignItemWithTrigger(alignItemWithTrigger)
  }, [alignItemWithTrigger, setAlignItemWithTrigger])
  const state: SelectPopupState = {
    open: engine.open,
    side: aligned ? 'none' : engine.side,
    align: aligned ? undefined : engine.align,
  }
  // web anchor positioning; native placement ignores the try order
  const placement: StyleCSSProperties & { positionTryOrder?: string } = aligned
    ? {
        right: 'auto',
        bottom: 'auto',
        margin: 0,
        // the placement is measured on the border box
        boxSizing: 'border-box',
        top: aligned.top,
        left: aligned.left,
        maxHeight: aligned.maxHeight,
        minWidth: aligned.minWidth,
      }
    : {
        ...placementStyle(engine.anchorName, {
          side,
          align,
          sideOffset,
          alignOffset,
          collisionPadding,
        }),
        positionTryOrder: 'most-height',
        minWidth: 'anchor-size(width)',
        maxHeight: `calc(100% - ${sideOffset + 8}px)`,
      }
  const own = {
    'data-one-ui-select-popup': '',
    ref: popupRef,
    id: engine.popupId,
    role: 'listbox',
    tabIndex: -1,
    'aria-labelledby': select.hasLabel ? select.labelId : engine.triggerId,
    'aria-multiselectable': select.multiple || undefined,
    onKeyDown: (event: KeyboardEvent<HTMLElement>) => {
      const popup = event.currentTarget
      const list = options(popup)
      const index = list.findIndex((option) => option === document.activeElement)
      const moved = listIndex(event.key, list.length, index, {
        loop: false,
        page: pageSize(select.listRef.current ?? popup, list[0]),
      })
      if (moved !== undefined) {
        event.preventDefault()
        list[moved]?.focus()
      } else if (event.key === 'Escape') engine.setPending('escape-key', event)
      else if (event.key === 'Tab') {
        event.preventDefault()
        const next = tabbableBeside(
          document.getElementById(engine.triggerId),
          popup,
          event.shiftKey,
        )
        // focus moves before the close, which would hand it back to the trigger
        next?.focus()
        engine.close('focus-out', event)
      } else if (isTypeaheadKey(event)) {
        const match = typeahead.match(
          event.key,
          event.timeStamp,
          list.map(optionText),
          index,
        )
        if (match !== undefined) {
          event.preventDefault()
          list[match]?.focus()
        }
      }
    },
  }
  if (engine.sheet)
    return (
      <PopupSheet
        engine={engine}
        dismiss={{ 'outside-press': 'outside-press', 'escape-key': 'escape-key' }}
      >
        {renderPart(
          'div',
          { open: engine.open, side: undefined, align: undefined },
          { ...stateAttributes({ open: engine.open, presentation: 'sheet' }), ...own },
          props,
          'select.popup',
        )}
      </PopupSheet>
    )
  return renderPart(
    'div',
    state,
    {
      ...stateAttributes({
        ...popupStateAttributes(engine),
        side: state.side,
        align: state.align,
      }),
      ...own,
      popover: 'auto',
      style: placement,
    },
    props,
    'select.popup',
  )
}

// the scroll container inside the popup, between any scroll arrows
export function List(props: PartProps<object>) {
  const select = useSelect('List')
  return renderPart(
    'div',
    {},
    {
      ref: select.listRef,
      'data-one-ui-select-list': '',
      role: 'presentation',
      onScroll: select.updateScroll,
    },
    props,
    'select.list',
  )
}

function useRepeat() {
  const timer = useRef<ReturnType<typeof setInterval>>(undefined)
  useEffect(() => () => clearInterval(timer.current), [])
  const [repeat] = useState(() => ({
    start: (run: () => void, ms: number) => {
      clearInterval(timer.current)
      timer.current = setInterval(run, ms)
    },
    stop: () => clearInterval(timer.current),
  }))
  return repeat
}

// shown while the list can scroll its way; a mouse over it scrolls an item at a time
function ScrollArrow({
  direction,
  ...props
}: PartProps<SelectScrollArrowState> & { direction: 'up' | 'down' }) {
  const select = useSelect(direction === 'up' ? 'ScrollUpArrow' : 'ScrollDownArrow')
  const repeat = useRepeat()
  // an arrow that hides under the pointer, or a list that closes, stops scrolling
  const shown = select.scroll[direction] && select.engine.open
  useEffect(() => {
    if (!shown) repeat.stop()
  }, [shown, repeat])
  if (!select.scroll[direction]) return null
  return renderPart(
    'div',
    { direction },
    {
      'aria-hidden': true,
      ...stateAttributes({ direction }),
      onPointerEnter: (event: ReactPointerEvent<HTMLElement>) => {
        if (event.pointerType === 'touch') return
        repeat.start(() => {
          const list = select.listRef.current ?? select.popupElement.current
          if (!list) return
          const step = list.querySelector<HTMLElement>(OPTION)?.offsetHeight || 20
          list.scrollTop += direction === 'up' ? -step : step
        }, 40)
      },
      onPointerLeave: repeat.stop,
    },
    props,
    'select.scroll-arrow',
  )
}

export function ScrollUpArrow(props: PartProps<SelectScrollArrowState>) {
  return <ScrollArrow direction="up" {...props} />
}

export function ScrollDownArrow(props: PartProps<SelectScrollArrowState>) {
  return <ScrollArrow direction="down" {...props} />
}

type ItemContextValue = SelectItemState & { value: string; label: string | undefined }

const ItemContext = createContext<ItemContextValue | null>(null)

export function Item({ value, disabled = false, label, ref, ...props }: SelectItemProps) {
  const select = useSelect('Item')
  const { setLabel, pointerMoved } = select
  const selected = select.selected.includes(value)
  const [highlighted, setHighlighted] = useState(false)
  useLayoutEffect(() => {
    if (label !== undefined) setLabel(value, label)
  }, [label, value, setLabel])
  const state = useMemo(
    () => ({ value, label, selected, highlighted, disabled }),
    [value, label, selected, highlighted, disabled],
  )
  return (
    <ItemContext value={state}>
      {renderPart(
        'div',
        state,
        {
          ...controlAttributes,
          ...stateAttributes({ selected, highlighted, disabled }),
          ref,
          role: 'option',
          tabIndex: -1,
          'aria-selected': selected,
          'aria-disabled': disabled || undefined,
          'data-value': value,
          'data-label': label,
          onFocus: () => setHighlighted(true),
          onBlur: () => setHighlighted(false),
          onPointerMove: (event: ReactPointerEvent<HTMLElement>) => {
            if (disabled || event.pointerType === 'touch' || !pointerMoved(event)) return
            if (document.activeElement !== event.currentTarget) {
              event.currentTarget.focus({ preventScroll: true })
            }
          },
          onPointerLeave: (event: SyntheticEvent<HTMLElement>) => {
            if (document.activeElement === event.currentTarget) {
              event.currentTarget
                .closest<HTMLElement>('[role="listbox"]')
                ?.focus({ preventScroll: true })
            }
          },
          onClick: (event: SyntheticEvent) => {
            if (!disabled) select.pick(value, event)
          },
          onKeyDown: (event: KeyboardEvent<HTMLElement>) => {
            if (event.key !== 'Enter' && event.key !== ' ') return
            if (event.key === ' ' && select.typeahead.typing(event.timeStamp)) return
            event.preventDefault()
            if (!disabled) event.currentTarget.click()
          },
        },
        props,
        'select.item',
      )}
    </ItemContext>
  )
}

function useItem(part: string) {
  const item = use(ItemContext)
  if (!item) throw new Error(`Select.${part} must be inside Select.Item`)
  return item
}

// the item's title: what the value shows and typeahead matches, unless the
// item has a `label`
export function ItemText({ ref, ...props }: PartProps<SelectItemState>) {
  const select = useSelect('ItemText')
  const item = useItem('ItemText')
  const element = useRef<HTMLElement | null>(null)
  const mergedRef = useMergedRefs(element, ref)
  const { setLabel } = select
  useLayoutEffect(() => {
    const text = element.current?.textContent
    if (item.label === undefined && text != null) setLabel(item.value, text)
  })
  return renderPart(
    'span',
    item,
    { ref: mergedRef, 'data-one-ui-item-text': '' },
    props,
    'select.item-text',
  )
}

// rendered only while its item is selected
export function ItemIndicator(props: PartProps<SelectItemState>) {
  const item = useItem('ItemIndicator')
  if (!item.selected) return null
  return renderPart('span', item, { 'aria-hidden': true }, props, 'select.item-indicator')
}

const GroupContext = createContext<string | undefined>(undefined)

export function Group(props: PartProps<object>) {
  const labelId = useId()
  return (
    <GroupContext value={labelId}>
      {renderPart(
        'div',
        {},
        { role: 'group', 'aria-labelledby': labelId },
        props,
        'select.group',
      )}
    </GroupContext>
  )
}

export function GroupLabel(props: PartProps<object>) {
  const id = use(GroupContext)
  return renderPart('div', {}, { id }, props, 'select.group-label')
}

export function Separator(props: PartProps<object>) {
  return renderPart('div', {}, { role: 'separator' }, props, 'select.separator')
}
