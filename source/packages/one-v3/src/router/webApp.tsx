import { seedInitialBackStack } from './initialRoute'
import { createRouterRuntime } from './routeContext'
import { getWarmState } from './warmState'
import { mount, type CreateAppProps } from './webMount'
export { render, type CreateAppProps } from './webMount'

export function mountWebApp(options: CreateAppProps, headless?: { path?: string }) {
  if (options.flags?.warmStart !== undefined) getWarmState()
  return mount(options, headless, createRouterRuntime, seedInitialBackStack)
}
