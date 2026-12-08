import { style } from 'one'
import { Fragment, type CSSProperties, type ReactNode } from 'react'

const subTitleStyle = style({
  position: 'relative',
  color: 'var(--gray11)',
  fontFamily: 'var(--font-body)',
  fontSize: { default: 21, sm: 19 },
  lineHeight: { default: '30px', sm: '28px' },
  fontWeight: 400,
  marginTop: -7,
  marginBottom: 18,
  maxWidth: { default: '95%', sm: '100%' },
  textWrap: 'pretty',
})

export const SubTitle = ({
  children,
  style: inlineStyle,
}: {
  children?: ReactNode
  style?: CSSProperties
}) => {
  if (!children) {
    return null
  }

  return (
    <p {...subTitleStyle} style={inlineStyle}>
      {children}
    </p>
  )
}

export const nbspLastWord = (sentence: string) => {
  if (typeof sentence !== 'string') {
    return sentence
  }
  const titleWords = sentence.split(' ')
  if (titleWords.length === 1) {
    return sentence
  }
  return titleWords.map((word, i) => {
    return i === titleWords.length - 1 ? (
      <Fragment key={i}>&nbsp;{word}</Fragment>
    ) : (
      <Fragment key={i}>{i === 0 ? '' : ' '}{word}</Fragment>
    )
  })
}
