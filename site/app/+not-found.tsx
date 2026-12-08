import { style } from 'one'
import { OneMark } from '~/features/brand/Logo'
import { HeadInfo } from '~/features/site/HeadInfo'
import { col } from '~/features/site/styles'

const container = style(col, {
  flex: 1,
  gap: 28,
  paddingBlock: 80,
  alignItems: 'center',
  justifyContent: 'center',
})

const title = style({
  fontFamily: 'var(--font-heading)',
  fontSize: 48,
  lineHeight: '56px',
  fontWeight: 700,
  margin: 0,
  color: 'var(--color)',
})

const subtitle = style({
  margin: 0,
  fontSize: 16,
  lineHeight: '24px',
  color: 'var(--color10)',
})

export default function NotFound() {
  return (
    <>
      <HeadInfo title="Not found" description="This page does not exist" />
      <div {...container}>
        <OneMark size={120} />

        <div {...col} style={{ alignItems: 'center', gap: 10 }}>
          <h1 {...title}>404</h1>
          <p {...subtitle}>Page not found</p>
        </div>
      </div>
    </>
  )
}
