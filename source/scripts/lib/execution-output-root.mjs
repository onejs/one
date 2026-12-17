// the one place a producer learns where its final artifacts go: a managed execution's TM_EXEC_OUTPUT_ROOT, else checkout/.remote-out.
import { isAbsolute, join } from 'node:path'

/**
 * @param {string} checkoutRoot absolute checkout root, used only when standalone
 * @returns {string}
 */
export function executionOutputRoot(checkoutRoot) {
  const managed = process.env.TM_EXEC_OUTPUT_ROOT
  if (managed === undefined) return join(checkoutRoot, '.remote-out')
  if (managed === '' || !isAbsolute(managed))
    throw new Error(`TM_EXEC_OUTPUT_ROOT must be an absolute path, got ${JSON.stringify(managed)}`)
  return managed
}
