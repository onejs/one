'use client'

import { style } from 'one'
import { Accordion } from 'one/ui'
import * as React from 'react'
import { ChevronDown } from '~/components/icons'
import { col, row } from '~/features/site/styles'
import { DocsRouteNavItem } from './DocsRouteNavItem'
import type { DocNavGroup } from './sections'
import { useDocsMenu } from './useDocsMenu'

const topList = style(col, {
  paddingInline: 8,
  paddingBlock: 2,
  marginBottom: 14,
  gap: 1,
})

const railedList = style(col, {
  paddingInline: 8,
  paddingBlock: 2,
  marginBottom: 14,
  gap: 1,
})

const menuList = style(col, {
  paddingInline: 8,
  paddingBlock: 2,
  marginBottom: 12,
  gap: 1,
})

const triggerBtn = style(row, {
  width: '100%',
  paddingBlock: 6,
  paddingInline: 19,
  justifyContent: 'space-between',
  alignItems: 'center',
  backgroundColor: { default: 'transparent', hover: 'var(--background02)' },
  borderWidth: 0,
  borderRadius: 8,
  cursor: 'pointer',
  textAlign: 'left',
})

const triggerTitle = style({
  fontSize: 13.5,
  lineHeight: '18px',
  color: 'var(--color12)',
  fontWeight: 600,
  letterSpacing: -0.1,
})

const headerReset = style({
  margin: 0,
  padding: 0,
})

export const DocsMenuContents = React.memo(function DocsMenuContents({
  inMenu,
}: {
  inMenu?: boolean
}) {
  const { currentPath, section } = useDocsMenu()

  const titledGroups = section.groups.filter((g): g is DocNavGroup & { title: string } =>
    Boolean(g.title),
  )

  const defaultOpen = React.useMemo(() => {
    if (section.defaultOpenGroups === 'all') {
      return titledGroups.map((g) => g.title)
    }
    const count = section.defaultOpenGroups ?? 2
    const open = new Set(titledGroups.slice(0, count).map((g) => g.title))
    const activeGroup = titledGroups.find((g) => g.pages.some((p) => p.route === currentPath))
    if (activeGroup) open.add(activeGroup.title)
    return [...open]
  }, [section.id, currentPath])

  return (
    <div style={{ width: '100%' }}>
      {section.groups
        .filter((g) => !g.title)
        .map((group, idx) => (
          <div key={`top-${idx}`} {...topList}>
            {group.pages.map((page, index) => (
              <DocsRouteNavItem
                key={page.route}
                inMenu={inMenu}
                href={page.route}
                active={currentPath === page.route}
                pending={page.pending}
                index={index}
              >
                {page.title}
              </DocsRouteNavItem>
            ))}
          </div>
        ))}

      <Accordion.Root
        key={`${section.id}-${defaultOpen.join('|')}`}
        multiple
        defaultValue={defaultOpen}
      >
        {titledGroups.map((group) => (
          <Accordion.Item key={group.title} value={group.title}>
            <Accordion.Header {...headerReset}>
              <Accordion.Trigger
                className={`${triggerBtn.className} docs-acc-trigger`}
              >
                <span {...triggerTitle}>{group.title}</span>
                <span className="docs-acc-chevron">
                  <ChevronDown color="var(--color8)" size="1" />
                </span>
              </Accordion.Trigger>
            </Accordion.Header>

            <Accordion.Panel>
              <div {...(inMenu ? menuList : railedList)}>
                {group.pages.map((page, index) => (
                  <DocsRouteNavItem
                    key={page.route}
                    inMenu={inMenu}
                    railed={!inMenu}
                    href={page.route}
                    active={currentPath === page.route}
                    pending={page.pending}
                    index={index}
                  >
                    {page.title}
                  </DocsRouteNavItem>
                ))}
              </div>
            </Accordion.Panel>
          </Accordion.Item>
        ))}
      </Accordion.Root>
    </div>
  )
})
