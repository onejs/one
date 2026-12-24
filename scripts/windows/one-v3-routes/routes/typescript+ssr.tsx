import { createHash } from 'node:crypto'
import TypeScriptRouteContent from '../components/TypeScriptRouteContent'
import type { LoaderProps } from 'one'

export async function loader({ path, search, request }: LoaderProps) {
  if (!request) throw new Error('the route loader requires a server request')
  return {
    title: 'Loader ran on the server',
    path,
    search: search ?? '',
    method: request.method,
    digest: createHash('sha256').update('one-v3-server-only-loader').digest('hex'),
  }
}

export default function TypeScriptRoute() {
  return <TypeScriptRouteContent loader={loader} />
}
