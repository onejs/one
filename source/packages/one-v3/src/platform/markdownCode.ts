export function shouldHighlightMarkdownCode(source: string, language?: string) {
  return !!(source && language && !/^(?:text|plain|plaintext|txt)$/i.test(language))
}
