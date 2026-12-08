import { Link, style } from 'one'
import { DiscordIcon } from '~/features/icons/DiscordIcon'
import { GithubIcon } from '~/features/icons/GithubIcon'
import { col } from './styles'

const hoverLink = style({
  display: 'inline-flex',
  alignItems: 'center',
  justifyContent: 'center',
  cursor: 'pointer',
  paddingTop: 7,
  paddingBottom: 7,
  paddingInline: 13,
  opacity: { default: 0.75, hover: 1 },
  textDecoration: 'none',
})

const itemCol = style(col, {
  gap: 18,
  marginInline: -5,
  alignItems: 'center',
})

const discordWrapCompact = style({
  display: { default: 'none', gtXs: 'inline-flex' },
})

export const SocialLinksRow = ({ showDiscord }: { showDiscord?: boolean }) => {
  return (
    <>
      <Link
        target="_blank"
        rel="noopener noreferrer"
        href="https://x.com/one__js"
        aria-label="X (formerly Twitter)"
        className={`${hoverLink.className} text-underline-none`}
        style={{ marginRight: -3 }}
      >
        <div {...itemCol} style={{ minWidth: 38 }}>
          <svg
            style={{
              width: 34,
              height: 34,
              marginBottom: -8,
              marginTop: -5,
              marginLeft: -8,
              marginRight: -8,
            }}
            fillRule="evenodd"
            clipRule="evenodd"
            viewBox="0 0 512 509.64"
            aria-hidden="true"
          >
            <path
              fill="var(--logoColor)"
              fillRule="nonzero"
              d="M323.74 148.35h36.12l-78.91 90.2 92.83 122.73h-72.69l-56.93-74.43-65.15 74.43h-36.14l84.4-96.47-89.05-116.46h74.53l51.46 68.04 59.53-68.04zm-12.68 191.31h20.02l-129.2-170.82H180.4l130.66 170.82z"
            />
          </svg>
        </div>
      </Link>

      <Link
        target="_blank"
        rel="noopener noreferrer"
        href="https://github.com/onejs/one"
        aria-label="GitHub"
        className={`${hoverLink.className} text-underline-none`}
      >
        <div {...itemCol} style={{ minWidth: 38 }}>
          <GithubIcon width={21} height={21} aria-hidden="true" />
        </div>
      </Link>

      {showDiscord && (
        <div {...discordWrapCompact}>
          <Link
            target="_blank"
            rel="noopener noreferrer"
            href="https://discord.gg/YpUKRqaFtm"
            aria-label="Discord"
            className={`${hoverLink.className} text-underline-none`}
          >
            <div {...itemCol} style={{ minWidth: 38 }}>
              <DiscordIcon width={21} height={21} aria-hidden="true" />
            </div>
          </Link>
        </div>
      )}
    </>
  )
}
