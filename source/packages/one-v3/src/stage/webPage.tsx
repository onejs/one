import { createRoot } from 'react-dom/client'
import { currentHref } from '../router/browserHistory'
import { Stage } from './Stage'

export function startStagePage(worker: string) {
  // route chunks import the worker entry by its plain url, so a query would load it twice
  const start = () =>
    new Worker(new URL(worker, window.location.href), {
      type: 'module',
      name: currentHref(),
    })
  createRoot(document.body).render(
    <Stage
      worker={start}
      width={1}
      height={1}
      fit="fill"
      // the app is the worker, so its failure is the page's uncaught error
      onError={(message) => reportError(new Error(message))}
      style={{ position: 'fixed', inset: 0 }}
    />,
  )
}
