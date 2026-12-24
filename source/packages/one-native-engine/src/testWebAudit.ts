import { describeAccessibility } from '../../one-v3/src/testing/accessibility'
import type { AccessibilityNode, PerformanceResult } from '../../one-v3/src/testing/types'
import type { openWebSuite } from './testWebDriver'

type WebApp = Awaited<ReturnType<Awaited<ReturnType<typeof openWebSuite>>['open']>>

type Overflow = {
  kind: 'page-overflow' | 'clipped-text'
  selector: string
  component: string
  scrollWidth: number
  clientWidth: number
  widthDelta: number
  heightDelta: number
}

export type WebAudit = {
  path: string
  appearance: 'light' | 'dark'
  width: number
  accessibility: AccessibilityNode[]
  unnamedControls: string[]
  overflow: Overflow[]
  dynamicTypeOverflow: Overflow[]
  pageErrors: string[]
  scroll: { status: 'pass' | 'fail' | 'not-applicable'; performance?: PerformanceResult }
  passed: boolean
}

const SETTLE_MS = 3000

async function settle(page: WebApp['page'], limit: number) {
  await page.evaluate(async (limit) => {
    await document.fonts.ready
    // css animations have a timeline, while motion writes the element's inline style.
    let quiet = 0
    const changes = new MutationObserver(() => {
      quiet = 0
    })
    changes.observe(document.body, {
      subtree: true,
      attributes: true,
      childList: true,
      attributeFilter: ['style', 'class'],
    })
    const deadline = performance.now() + limit
    while (quiet < 2 && performance.now() < deadline) {
      await new Promise(requestAnimationFrame)
      const animating = document
        .getAnimations()
        .some(
          (animation) =>
            animation.playState === 'running' &&
            Number.isFinite(animation.effect?.getComputedTiming().endTime),
        )
      quiet = animating ? 0 : quiet + 1
    }
    changes.disconnect()
  }, limit)
}

export async function auditWeb(
  app: WebApp,
  path: string,
  width: number,
  appearance: WebAudit['appearance'],
): Promise<WebAudit> {
  const { page } = app
  // a page whose first content arrives after load is quiet while it is still empty
  const deadline = performance.now() + SETTLE_MS
  let accessibility: AccessibilityNode[]
  let hasContent: boolean
  do {
    await settle(page, deadline - performance.now())
    accessibility = await app.accessibility()
    hasContent = accessibility.some(
      ({ role }) => !['RootWebArea', 'generic', 'none', ''].includes(role),
    )
  } while (!hasContent && performance.now() < deadline)
  const requiredNames = new Set([
    'button',
    'checkbox',
    'combobox',
    'link',
    'radio',
    'slider',
    'switch',
    'tab',
    'textbox',
  ])
  const unnamedControls = accessibility
    .filter(({ role, name }) => requiredNames.has(role) && !name.trim())
    .map((node) => {
      const nearby = describeAccessibility(accessibility, node)
      return `${node.role} #${node.id} has no accessible name. Nearby roles and names: ${nearby.join(', ') || '(none)'}`
    })

  const layout = async (scale: number) =>
    page.evaluate((factor) => {
      const elements = [...document.querySelectorAll<HTMLElement>('body *')].filter(
        (element) =>
          element instanceof HTMLElement &&
          element.getClientRects().length > 0 &&
          !element.closest('[data-one-stage-mirror]'),
      )
      if (factor !== 1) {
        const sizes = elements.map((element) =>
          Number.parseFloat(getComputedStyle(element).fontSize),
        )
        for (const [i, element] of elements.entries())
          if (Number.isFinite(sizes[i]))
            element.style.setProperty('font-size', `${sizes[i] * factor}px`, 'important')
      }
      function selector(element: HTMLElement) {
        const parts: string[] = []
        for (let node: HTMLElement | null = element; node; node = node.parentElement) {
          if (node.id) {
            parts.unshift('#' + CSS.escape(node.id))
            break
          }
          const testId = node.getAttribute('data-testid')
          if (testId !== null) {
            parts.unshift(`[data-testid="${CSS.escape(testId)}"]`)
            break
          }
          let index = 1
          for (
            let sibling = node.previousElementSibling;
            sibling;
            sibling = sibling.previousElementSibling
          )
            if (sibling.localName === node.localName) index++
          parts.unshift(
            node.localName + (node.parentElement ? `:nth-of-type(${index})` : ''),
          )
        }
        return parts.join(' > ')
      }
      const components = new Map<Node, Map<HTMLElement, string> | undefined>()
      function component(element: HTMLElement) {
        for (
          let container: Node | null = element;
          container;
          container = container.parentNode
        ) {
          if (!components.has(container)) {
            const lookup: unknown = Reflect.get(container, '__oneVerifyComponents')
            const names: unknown = typeof lookup === 'function' && lookup()
            components.set(container, names instanceof Map ? names : undefined)
          }
          const name = components.get(container)?.get(element)
          if (name) return name
        }
        // the test build preserves function names so the host fiber can name its owner
        const key = Object.keys(element).find((key) => key.startsWith('__reactFiber$'))
        let fiber: unknown = key && Reflect.get(element, key)
        while (fiber && typeof fiber === 'object') {
          const type: unknown = Reflect.get(fiber, 'type')
          if (typeof type === 'function' || (type && typeof type === 'object')) {
            const name = Reflect.get(type, 'displayName') ?? Reflect.get(type, 'name')
            if (typeof name === 'string' && name) return name
          }
          fiber = Reflect.get(fiber, 'return')
        }
        return element.localName
      }
      function overflow(
        kind: Overflow['kind'],
        element: HTMLElement,
        measured = element,
      ): Overflow {
        const { scrollWidth, clientWidth } = measured
        return {
          kind,
          selector: selector(element),
          component: component(element),
          scrollWidth,
          clientWidth,
          widthDelta: Math.max(0, scrollWidth - clientWidth),
          heightDelta:
            kind === 'page-overflow'
              ? 0
              : Math.max(0, measured.scrollHeight - measured.clientHeight),
        }
      }
      const overflows: Overflow[] = []
      const root = document.documentElement
      if (root.scrollWidth > root.clientWidth + 1) {
        const rtl = getComputedStyle(root).direction === 'rtl'
        let offender = root
        for (const element of elements) {
          const { right, left } = element.getBoundingClientRect()
          const style = getComputedStyle(element)
          const visibleTextOverflow =
            style.overflowX === 'visible' &&
            [...element.childNodes].some(
              (node) => node.nodeType === Node.TEXT_NODE && node.textContent?.trim(),
            )
              ? element.scrollWidth - element.clientWidth
              : 0
          if (
            rtl
              ? left - visibleTextOverflow >= -1
              : right + visibleTextOverflow <= root.clientWidth + 1
          )
            continue
          let container = element.parentElement
          while (
            container &&
            container !== root &&
            getComputedStyle(container).overflowX === 'visible'
          )
            container = container.parentElement
          if (container !== root) continue
          offender = element
          break
        }
        overflows.push(overflow('page-overflow', offender, root))
      }
      for (const element of elements) {
        const horizontal =
          element.clientWidth > 0 && element.scrollWidth > element.clientWidth + 1
        const vertical =
          element.clientHeight > 0 && element.scrollHeight > element.clientHeight + 1
        if (!horizontal && !vertical) continue
        const style = getComputedStyle(element)
        const clips = (overflow: string) => overflow === 'hidden' || overflow === 'clip'
        if (
          ((horizontal && clips(style.overflowX)) ||
            (vertical && clips(style.overflowY))) &&
          element.textContent?.trim()
        )
          overflows.push(overflow('clipped-text', element))
      }
      return overflows
    }, scale)

  const overflow = await layout(1)
  const scrollable = await page.evaluate(() => {
    const root = document.scrollingElement
    if (root && root.scrollHeight - root.clientHeight > 24) return 'page'
    let best: HTMLElement | undefined
    for (const node of document.querySelectorAll<HTMLElement>(
      'main, section, article, div, ul, ol',
    )) {
      if (
        node.clientWidth === 0 ||
        node.clientHeight < 80 ||
        node.scrollHeight - node.clientHeight <= 24
      )
        continue
      if (!['auto', 'scroll'].includes(getComputedStyle(node).overflowY)) continue
      if (
        !best ||
        best.clientHeight * best.clientWidth < node.clientHeight * node.clientWidth
      )
        best = node
    }
    if (!best) return null
    best.setAttribute('data-one-verify-scroll', '')
    return 'element'
  })
  let scroll: WebAudit['scroll'] = { status: 'not-applicable' }
  if (scrollable) {
    const measure = await app.startFrames?.()
    const position = () =>
      page.evaluate(
        (target) =>
          (target === 'page'
            ? document.scrollingElement
            : document.querySelector('[data-one-verify-scroll]')
          )?.scrollTop ?? 0,
        scrollable,
      )
    const before = await position()
    const { x, y } = await page.evaluate((target) => {
      const element =
        target === 'element' ? document.querySelector('[data-one-verify-scroll]') : null
      element?.scrollIntoView({ block: 'nearest', inline: 'nearest' })
      const bounds = element?.getClientRects()[0]
      return bounds
        ? {
            x: (Math.max(0, bounds.left) + Math.min(innerWidth, bounds.right)) / 2,
            y: (Math.max(0, bounds.top) + Math.min(innerHeight, bounds.bottom)) / 2,
          }
        : { x: innerWidth / 2, y: innerHeight / 2 }
    }, scrollable)
    await page.mouse.move(x, y)
    for (let step = 0; step < 8; step++) {
      await page.mouse.wheel(x, y, before > 24 ? -48 : 48)
      await app.clock.settle()
    }
    const moved = Math.abs((await position()) - before) > 12
    const performance = await measure?.()
    scroll = {
      status: moved && performance && performance.overRefreshPct <= 10 ? 'pass' : 'fail',
      performance,
    }
  }
  const dynamicTypeOverflow = await layout(2)
  const pageErrors = [...app.errors]
  if (!hasContent)
    pageErrors.push(`page has no accessible content after ${SETTLE_MS / 1000} s`)
  return {
    path,
    appearance,
    width,
    accessibility,
    unnamedControls,
    overflow,
    dynamicTypeOverflow,
    pageErrors,
    scroll,
    passed:
      !unnamedControls.length &&
      !overflow.length &&
      !dynamicTypeOverflow.length &&
      !pageErrors.length &&
      scroll.status !== 'fail',
  }
}
