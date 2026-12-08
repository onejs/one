import { createContext, use } from 'react'

// a Fieldset disables every Field inside it and is named by its Legend
type FieldsetContextValue = {
  disabled: boolean
  registerLegend: (id: string, text: string | undefined) => () => void
}

export const FieldsetContext = createContext<FieldsetContextValue | null>(null)

export function useFieldsetPart(part: string) {
  const fieldset = use(FieldsetContext)
  if (!fieldset) throw new Error(`Fieldset.${part} must be inside Fieldset.Root`)
  return fieldset
}
