import { createRoot } from 'react-dom/client'
import { currentHref } from '../router/browserHistory'
import { Stage } from './Stage'

export function startStagePage(worker: string) {
  const url = new URL(worker, window.location.href)
  url.searchParams.set('path', currentHref())
  createRoot(document.body).render(
    <Stage
      worker={url}
      width={1}
      height={1}
      fit="fill"
      style={{ position: 'fixed', inset: 0 }}
    />,
  )
}
