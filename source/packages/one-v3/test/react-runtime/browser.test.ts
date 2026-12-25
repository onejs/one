import { afterAll, beforeAll, describe, expect, test } from 'bun:test'
import { existsSync } from 'node:fs'
import { join } from 'node:path'
import { chromium, firefox, webkit, type Browser, type Page } from 'playwright'
import type { Control, Place, Renderer } from './browserPage'

const places: readonly Place[] = [
  'the page',
  'a shadow root',
  'a closed shadow root',
  'a portal',
]
const selections: Readonly<Record<Control, (number | 'backward')[] | null>> = {
  button: null,
  input: [2, 6, 'backward'],
  textarea: [2, 6, 'backward'],
  p: [6, 2],
}
const controls: readonly Control[] = ['button', 'input', 'textarea', 'p']
const documents: Readonly<Record<string, string>> = {
  // scroll anchoring follows a row that moves
  '/': '<!doctype html><html style="overflow-anchor: none"><body><script src="/page.js"></script>',
  '/around': '<!doctype html><body><input><iframe src="/"></iframe>',
}

async function pageScript() {
  const { outputs, success, logs } = await Bun.build({
    entrypoints: [join(import.meta.dir, 'browserPage.tsx')],
    target: 'browser',
    define: { 'process.env.NODE_ENV': '"production"', 'process.env': '{}' },
  })
  if (!success) throw new AggregateError(logs, 'the page does not build')
  return outputs[0]!.text()
}

for (const engine of [chromium, firefox, webkit])
  describe.skipIf(!existsSync(engine.executablePath()))(engine.name(), () => {
    let browser: Browser
    let page: Page

    beforeAll(async () => {
      const script = await pageScript()
      browser = await engine.launch()
      page = await browser.newPage()
      await page.route('http://page.test/**', (route) => {
        const { pathname } = new URL(route.request().url())
        return pathname === '/page.js'
          ? route.fulfill({ contentType: 'text/javascript', body: script })
          : route.fulfill({ contentType: 'text/html', body: documents[pathname] })
      })
    }, 60_000)
    afterAll(() => browser.close())

    const onPage = (name: string, run: () => Promise<void>, path = '/') =>
      test(name, async () => {
        await page.goto(`http://page.test${path}`)
        await run()
      })
    const focused = () =>
      page.evaluate(() => {
        const element = document.activeElement!
        const { localName, id } = element
        return { localName, id, ring: element.matches(':focus-visible') }
      })

    for (const renderer of ['React DOM', 'One'] satisfies Renderer[]) {
      for (const place of places) {
        const inShadowRoot = place.endsWith('shadow root')
        // react-dom gives back no focus inside a shadow root
        for (const control of renderer === 'One' || !inShadowRoot ? controls : [])
          onPage(`${renderer} keeps the focus in a moved ${control} in ${place}`, async () => {
            const { selected, ...rest } = await page.evaluate(
              ([renderer, place, control]) => scenes.move(renderer, place, control),
              [renderer, place, control] as const,
            )
            expect(rest).toEqual({ focused: true, scrolled: 0, heard: [] })
            // the document's selection shows no caret inside a shadow root
            if (control !== 'p' || !inShadowRoot)
              expect(selected).toEqual(selections[control])
          })

        onPage(
          `${renderer} calls no handler as it removes a focused row in ${place}`,
          async () =>
            expect(
              await page.evaluate(
                ([renderer, place]) => scenes.remove(renderer, place),
                [renderer, place] as const,
              ),
            ).toEqual({ focused: 'third', heard: ['focus'] }),
        )
      }

      onPage(
        `${renderer} keeps the caret of editable text that moves in a parent that moves`,
        async () =>
          expect(
            await page.evaluate(
              (renderer) => scenes.moveInAMovedParent(renderer),
              renderer,
            ),
          ).toEqual({ focused: true, selected: selections.p }),
      )

      onPage(`${renderer} calls no focus handler as a root unmounts`, async () =>
        expect(
          await page.evaluate((renderer) => scenes.unmount(renderer), renderer),
        ).toEqual([]),
      )

      onPage(`${renderer} hears the focus an effect moves, but not its cleanup`, async () =>
        expect(
          await page.evaluate((renderer) => scenes.effects(renderer), renderer),
        ).toEqual({ inCleanup: [], inEffect: ['blur', 'focus'] }),
      )

      onPage(`${renderer} hears the focus in a root a cleanup flushes`, async () =>
        expect(
          await page.evaluate(
            (renderer) => scenes.focusInARootACleanupFlushes(renderer),
            renderer,
          ),
        ).toEqual({ outer: ['blur'], inner: ['focus'] }),
      )

      onPage(`${renderer} moves a row again at the next Enter`, async () => {
        await page.evaluate(
          (renderer) => scenes.open(renderer).show(['first', 'second', 'third']),
          renderer,
        )
        await page.locator('#third').focus()
        await page.keyboard.press('Enter')
        await page.keyboard.press('Enter')
        expect(await page.locator('button').allTextContents()).toEqual([
          'third',
          'first',
          'second',
        ])
      })
    }

    for (const [input, focus] of [
      ['the mouse', () => page.locator('#third').click()],
      [
        'Tab',
        async () => {
          for (let stop = 0; stop < 11; stop++) await page.keyboard.press('Tab')
        },
      ],
    ] as const)
      onPage(`One leaves the ring of a focus ${input} set as it was`, async () => {
        const list = await page.evaluateHandle(() => {
          const list = scenes.open('One')
          list.show(['first', 'second', 'third'])
          return list
        })
        await focus()
        const before = await focused()
        expect(before.id).toBe('third')
        await list.evaluate((list) => list.show(['third', 'first', 'second']))
        expect(await focused()).toEqual(before)
      })

    onPage(
      'One moves a row in a frame without taking the focus from the page around it',
      async () => {
        const frame = page.frames()[1]!
        const list = await frame.evaluateHandle(() => {
          const list = scenes.open('One')
          list.show(['first', 'second', 'third'])
          return list
        })
        await frame.locator('input').last().click()
        await page.locator('input').focus()
        await list.evaluate((list) => list.show(['third', 'first', 'second']))
        expect(await page.evaluate(() => document.activeElement?.localName)).toBe('input')
      },
      '/around',
    )

    for (const [name, takesFocus] of [
      ['keeps the focus in a field of a moved web component', false],
      ['leaves the focus with a web component that takes it as it moves', true],
    ] as const)
      onPage(`One ${name}`, async () =>
        expect(
          await page.evaluate((takesFocus) => scenes.moveComponent(takesFocus), takesFocus),
        ).toEqual({ focused: true, heard: [] }),
      )

    for (const [name, control, row] of [
      ['moves rows beside a focused input', 'input', 1],
      ['moves rows beside focused editable text', 'p', 1],
      ['moves a focused button', 'button', 0],
    ] as const)
      onPage(`One reads no selection as it ${name}`, async () =>
        expect(
          await page.evaluate(
            ([control, row]) => scenes.selectionReads(control, row),
            [control, row] as const,
          ),
        ).toEqual({ focused: true, reads: 0 }),
      )

    onPage('One hears the focus after a commit that threw', async () =>
      expect(await page.evaluate(() => scenes.afterBrokenCommit('One'))).toEqual({
        broke: true,
        heard: ['focus'],
      }),
    )
  })
