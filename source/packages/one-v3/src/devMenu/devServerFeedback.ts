import { AppInfo } from '../platform/app-info/index.native'
import type { DevFeedbackSubmission } from './types'

const DEV_FEEDBACK_PATH = '/__one/feedback'

function base64(bytes: Uint8Array) {
  let binary = ''
  for (let index = 0; index < bytes.length; index += 0x8000)
    binary += String.fromCharCode(...bytes.subarray(index, index + 0x8000))
  return btoa(binary)
}

// the development server that served this bundle, or null in a release build
export function devServerOrigin(): string | null {
  const url = AppInfo.bundleURL
  return url && /^https?:/.test(url) ? new URL(url).origin : null
}

export async function submitToDevServer(
  origin: string,
  { report, screenshot }: DevFeedbackSubmission,
) {
  const response = await fetch(origin + DEV_FEEDBACK_PATH, {
    method: 'POST',
    headers: { 'content-type': 'application/json' },
    body: JSON.stringify({ report, screenshot: screenshot ? base64(screenshot) : null }),
  })
  if (!response.ok) throw new Error(`one dev refused feedback: ${response.status}`)
}
