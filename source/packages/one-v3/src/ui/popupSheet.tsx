import { lazy, Suspense, type ReactNode } from 'react'
import type { SheetDismissReason } from './popupSheetDialog'
import type { PopoverEngine } from './primitives/popover'

// Dialog's sheet parts load with the first popup presented as a sheet. that popup
// mounts its sheet while closed, so they arrive before it can open, and a page
// whose popups anchor to their triggers never loads them
const PopupSheetDialog = lazy(() =>
  import('./popupSheetDialog').then(({ PopupSheetDialog }) => ({
    default: PopupSheetDialog,
  })),
)

export function PopupSheet<Reason extends string>({
  engine,
  dismiss,
  children,
}: {
  engine: Pick<PopoverEngine<Reason>, 'open' | 'closeSheet' | 'sheetSettled'>
  dismiss: Record<SheetDismissReason, Reason>
  children: ReactNode
}) {
  return (
    <Suspense fallback={null}>
      <PopupSheetDialog
        open={engine.open}
        close={(reason, event) => engine.closeSheet(dismiss[reason], event)}
        settled={engine.sheetSettled}
      >
        {children}
      </PopupSheetDialog>
    </Suspense>
  )
}
