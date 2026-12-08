---
title: "LanguageModel"
description: "Generate text on the device with Apple Foundation Models on iOS and macOS 26+ and Gemini Nano through AICore on Android."
---

`One.LanguageModel` generates text with the model built into the device.
Nothing leaves the device and no API key is needed.

- **iOS 26+ and macOS 26+**: Apple's Foundation Models framework.
- **Android** uses Gemini Nano through Google AICore in a source build with the language model enabled in `one.config.ts`.
- **Web**: `getAvailability()` resolves to `{ available: false, reason: 'unsupported' }`.
- **Linux**: `One.LanguageModel` is missing; keep calls behind `process.env.ONE_PLATFORM`.

## Configuration

iOS and macOS need no configuration. For an Android source build, enable `native.app.android.languageModel` in `one.config.ts`.

```ts fileName=one.config.ts
import type { OneProjectOptions } from 'one'

export default {
  app: { name: 'Notes' },
  native: {
    app: {
      android: {
        applicationId: 'com.example.notes',
        languageModel: true,
      },
    },
  },
} satisfies OneProjectOptions
```

## Usage

Check `getAvailability()` first and show a fallback when the device has no ready model:

```ts fileName=lib/summarize.ts
import { One } from 'one'

export async function summarizeNote(text: string): Promise<string | null> {
  const status = await One.LanguageModel.getAvailability()
  if (!status.available) {
    return null
  }

  return One.LanguageModel.generate(text, {
    instructions: 'Summarize the note in one short sentence.',
  })
}
```

## API reference

| Method | Signature | Description |
| --- | --- | --- |
| `getAvailability` | `() => Promise<LanguageModelAvailability>` | `{ available: true }`, or `{ available: false, reason }`. |
| `generate` | `(prompt: string, options?: LanguageModelGenerateOptions) => Promise<string>` | Generates a reply. `options.instructions` is the system prompt. Rejects with a `TypeError` for an empty prompt. |

### `LanguageModelAvailability`

```ts
type LanguageModelAvailability =
  | { available: true }
  | {
      available: false
      reason: 'unsupported' | 'disabled' | 'model-not-ready' | 'unavailable'
    }
```

- `'unsupported'`: the device or OS version has no on-device model.
- `'disabled'`: Apple Intelligence or AICore is turned off in Settings.
- `'model-not-ready'`: the model is still downloading or preparing.
- `'unavailable'`: the model is temporarily unavailable, for example under thermal or memory pressure.

## Platform differences

| | iOS 26+ | macOS 26+ | Android | Linux | Web |
| --- | --- | --- | --- | --- | --- |
| Backend | Foundation Models | Foundation Models | Gemini Nano (AICore) | Missing | None |
| Configuration | None | None | `native.app.android.languageModel: true` | | |
| `getAvailability()` | Device status | Device status | Device status | Throws | `unsupported` |
