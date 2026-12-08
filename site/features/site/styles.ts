import { style } from 'one'

export const stack = style({
  display: 'flex',
  position: 'relative',
  minWidth: 0,
  minHeight: 0,
})

export const row = style(stack, {
  flexDirection: 'row',
})

export const col = style(stack, {
  flexDirection: 'column',
})

export const visuallyHidden = style({
  position: 'absolute',
  width: 1,
  height: 1,
  margin: -1,
  padding: 0,
  overflow: 'hidden',
  clipPath: 'inset(50%)',
  whiteSpace: 'nowrap',
  borderWidth: 0,
})

export const separator = style({
  width: '100%',
  height: 1,
  borderWidth: 0,
  borderBottomWidth: 1,
  borderBottomStyle: 'solid',
  borderBottomColor: 'var(--color5)',
  marginBlock: 18,
})

// every page title outside the home hero
export const pageTitle = style({
  fontFamily: 'var(--font-display)',
  fontSize: { default: 34, sm: 27 },
  lineHeight: { default: '40px', sm: '32px' },
  letterSpacing: { default: -0.7, sm: -0.5 },
  fontWeight: 700,
  color: 'var(--color12)',
  margin: 0,
  textWrap: 'balance',
})
