import { scanCodeLines } from './scanner'

export const loadCodeHighlighter = async () => scanCodeLines
export const subscribeCodeHighlighter = (_listener: () => void) => () => {}
export const getCodeHighlighter = () => scanCodeLines
export const getInitialCodeHighlighter = getCodeHighlighter
