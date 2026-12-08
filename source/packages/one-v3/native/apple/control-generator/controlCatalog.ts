import { chartControls } from './chartCatalog'
import { formControls } from './formCatalog'
import { gradientControls } from './gradientCatalog'
import { leafControls } from './leafCatalog'
import { mapControls } from './mapCatalog'
import { mediaControls } from './mediaCatalog'
import { pickerControls } from './pickerCatalog'
import { presentationControls } from './presentationCatalog'
import { shapeControls } from './shapeCatalog'
import { textControls } from './textCatalog'
import type { Control } from './controlTypes'
export const controls: Control[] = [
  ...pickerControls,
  ...formControls,
  ...leafControls,
  ...shapeControls,
  ...gradientControls,
  ...mediaControls,
  ...mapControls,
  ...textControls,
  ...presentationControls,
  ...chartControls,
]
