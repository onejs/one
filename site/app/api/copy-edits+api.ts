import { COPY_EDIT_KEY as KEY } from '~/features/copyEdit/key'
import { SITE_CONFIG } from '~/features/siteConfig'

// temporary, preview only: the owner rewrites site copy in place and each change is
// stored here for the docs lead to apply to the source. remove before public launch.
const MAX = 4000

type Store = {
  get(key: string): Promise<string | null>
  put(key: string, value: string): Promise<void>
  delete(key: string): Promise<void>
  list(options: { prefix: string }): Promise<{ keys: { name: string }[] }>
}

function isStore(value: unknown): value is Store {
  return typeof value === 'object' && value !== null && 'put' in value && 'list' in value
}

function storeOf(context: { worker?: { env?: unknown } }) {
  const env = context.worker?.env
  if (typeof env !== 'object' || env === null || !('COPY_EDITS' in env)) return
  return isStore(env.COPY_EDITS) ? env.COPY_EDITS : undefined
}

const json = (body: unknown, status = 200) =>
  new Response(JSON.stringify(body), {
    status,
    headers: { 'Content-Type': 'application/json', 'Cache-Control': 'no-store' },
  })

const text = (value: unknown) =>
  typeof value === 'string' && value.length <= MAX ? value : undefined

export async function GET(request: Request, context: { worker?: { env?: unknown } }) {
  if (SITE_CONFIG.mode !== 'preview') return json({ error: 'not found' }, 404)
  if (new URL(request.url).searchParams.get('key') !== KEY) return json({ error: 'key' }, 403)
  const store = storeOf(context)
  if (!store) return json({ error: 'no store' }, 501)
  const { keys } = await store.list({ prefix: 'edit:' })
  const edits = await Promise.all(keys.map(({ name }) => store.get(name)))
  return json(edits.flatMap((edit) => (edit ? [JSON.parse(edit)] : [])))
}

// the lead removes an edit once it is in the source, or to undo one
export async function DELETE(request: Request, context: { worker?: { env?: unknown } }) {
  if (SITE_CONFIG.mode !== 'preview') return json({ error: 'not found' }, 404)
  const query = new URL(request.url).searchParams
  if (query.get('key') !== KEY) return json({ error: 'key' }, 403)
  const id = query.get('id')
  if (!id || !/^[a-z0-9-]{8,40}$/.test(id)) return json({ error: 'id' }, 400)
  const store = storeOf(context)
  if (!store) return json({ error: 'no store' }, 501)
  await store.delete('edit:' + id)
  return json({ ok: true })
}

export async function POST(request: Request, context: { worker?: { env?: unknown } }) {
  if (SITE_CONFIG.mode !== 'preview') return json({ error: 'not found' }, 404)
  const body: unknown = await request.json().catch(() => undefined)
  if (typeof body !== 'object' || body === null) return json({ error: 'body' }, 400)
  const { key, id, path, before, after, context: around, whole } = Object.fromEntries(
    Object.entries(body),
  )
  if (key !== KEY) return json({ error: 'key' }, 403)
  const edit = {
    id: text(id),
    path: text(path),
    before: text(before),
    after: text(after),
    context: text(around) ?? '',
    whole: whole === true,
    at: new Date().toISOString(),
  }
  if (!edit.id || !/^[a-z0-9-]{8,40}$/.test(edit.id) || !edit.path || edit.before === undefined || edit.after === undefined)
    return json({ error: 'edit' }, 400)
  const store = storeOf(context)
  if (!store) return json({ error: 'no store' }, 501)
  await store.put('edit:' + edit.id, JSON.stringify(edit))
  return json({ ok: true })
}
