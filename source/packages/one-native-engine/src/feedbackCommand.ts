import { mkdirSync, watch } from 'node:fs'
import { oneCommandUsage, oneErrorMessage } from '../../one-v3/src/cli/cliArguments'
import {
  describeFeedback,
  feedbackRoot,
  getFeedback,
  listFeedback,
  resolveFeedback,
} from './feedbackInbox'

const usage = () => oneCommandUsage('feedback')

export async function feedbackCommand(
  root: string,
  [action = 'list', id, ...rest]: string[],
  options: { json?: boolean; all?: boolean; note?: string },
) {
  if (rest.length) throw new Error(usage())
  if (action === 'list') {
    if (id) throw new Error(usage())
    const entries = (await listFeedback(root)).filter(
      (entry) => options.all || !entry.resolved,
    )
    if (options.json) console.log(JSON.stringify(entries, null, 2))
    else if (!entries.length) console.log(`no open feedback in ${feedbackRoot(root)}`)
    else console.log(entries.map(describeFeedback).join('\n\n'))
    return
  }
  if (action === 'show') {
    if (!id) throw new Error(usage())
    const entry = await getFeedback(root, id)
    console.log(options.json ? JSON.stringify(entry, null, 2) : describeFeedback(entry))
    return
  }
  if (action === 'resolve') {
    if (!id) throw new Error(usage())
    await resolveFeedback(root, id, options.note ?? '')
    return
  }
  if (action === 'watch') {
    if (id) throw new Error(usage())
    // prints each report once it lands; the report is written after its screenshot
    const seen = new Set((await listFeedback(root)).map((entry) => entry.report.id))
    const base = feedbackRoot(root)
    mkdirSync(base, { recursive: true })
    console.error(`watching ${base}`)
    const check = async () => {
      for (const entry of await listFeedback(root)) {
        if (seen.has(entry.report.id)) continue
        seen.add(entry.report.id)
        console.log(options.json ? JSON.stringify(entry) : `${describeFeedback(entry)}\n`)
      }
    }
    watch(
      base,
      { recursive: true },
      () => void check().catch((error) => console.error(oneErrorMessage(error))),
    )
    await new Promise(() => {})
  }
  throw new Error(usage())
}
