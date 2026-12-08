export type OneDevtoolsPanelContext = {
  id: string
  project: string
  url: string
  openPanel: (id: string) => void
  closePanel: () => void
}

export type OneDevtoolsActionContext = OneDevtoolsPanelContext

export type OneDevtoolsPanel =
  | {
      url: string | ((context: OneDevtoolsPanelContext) => string | Promise<string>)
      title?: string
    }
  | {
      mount: (
        root: HTMLElement,
        context: OneDevtoolsPanelContext,
      ) => void | (() => void) | Promise<void | (() => void)>
    }

export type OneDevtoolsAction = {
  id: string
  label?: string
  category?: string
  run: (context: OneDevtoolsActionContext) => void | Promise<void>
}

export type OneDevtoolsPlugin = {
  name: string
  title?: string
  category?: string
  panel?: OneDevtoolsPanel
  actions?: OneDevtoolsAction[]
}

export function defineDevtoolsPlugin(plugin: OneDevtoolsPlugin): OneDevtoolsPlugin {
  return plugin
}

export type SourceInspectorProps = {
  hotkey?: ('Alt' | 'Control' | 'Meta' | 'Shift' | (string & {}))[]
  enabled?: boolean
}

export function SourceInspector(_props: SourceInspectorProps = {}): null {
  return null
}

export { getLoaderTimingHistory, type LoaderTimingEntry } from './router/loaderStore'
