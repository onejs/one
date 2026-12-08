import { style } from 'one'
import { nbspLastWord, SubTitle } from '~/features/site/SubTitle'
import { pageTitle, row } from '~/features/site/styles'
import { CopyPageButton } from './CopyPageButton'
import { getPageLocation, getPlatformBadges, type PlatformBadge } from './sections'

const topRow = style(row, {
  alignItems: 'center',
  justifyContent: 'space-between',
  gap: 12,
  flexWrap: 'wrap',
  marginBottom: 8,
})

const breadcrumb = style(row, {
  alignItems: 'center',
  gap: 6,
  fontSize: 13,
  lineHeight: '18px',
  fontWeight: 500,
  color: 'var(--color10)',
})

const sep = style({
  opacity: 0.45,
  fontWeight: 400,
})

const titleRow = style(row, {
  alignItems: 'flex-start',
  justifyContent: 'space-between',
  gap: 16,
  flexWrap: 'wrap',
  marginBottom: 14,
})

const badgeRow = style(row, {
  alignItems: 'center',
  gap: 6,
  flexWrap: 'wrap',
  marginTop: -4,
  marginBottom: 22,
})

const badge = style({
  display: 'inline-flex',
  alignItems: 'center',
  fontSize: 11.5,
  lineHeight: '16px',
  fontWeight: 500,
  paddingInline: 9,
  paddingBlock: 2,
  borderRadius: 999,
  color: 'var(--color11)',
  backgroundColor: 'var(--color2)',
  borderWidth: 0,
})

export function DocsPageHeader({
  pathname,
  title,
  description,
  rawMarkdown,
  platforms = getPlatformBadges(pathname),
}: {
  pathname: string
  title?: string
  description?: string
  rawMarkdown?: string
  platforms?: PlatformBadge[] | null
}) {
  const { section, groupTitle } = getPageLocation(pathname)
  const showBreadcrumb =
    Boolean(groupTitle) ||
    !title ||
    section.label.trim().toLowerCase() !== title.trim().toLowerCase()

  return (
    <>
      {showBreadcrumb && (
        <div {...topRow}>
          <div {...breadcrumb}>
            <span>{section.label}</span>
            {groupTitle && (
              <>
                <span {...sep}>/</span>
                <span>{groupTitle}</span>
              </>
            )}
          </div>
          {rawMarkdown && <CopyPageButton markdown={rawMarkdown} />}
        </div>
      )}
      {!!title && (
        <div {...titleRow}>
          <h1 {...pageTitle}>{nbspLastWord(title)}</h1>
          {!showBreadcrumb && rawMarkdown && <CopyPageButton markdown={rawMarkdown} />}
        </div>
      )}
      {!!description && <SubTitle>{nbspLastWord(description)}</SubTitle>}
      {platforms && platforms.length > 0 && (
        <div {...badgeRow} aria-label="Supported platforms">
          {platforms.map((platform) => (
            <span key={platform} {...badge}>
              {platform}
            </span>
          ))}
        </div>
      )}
    </>
  )
}
