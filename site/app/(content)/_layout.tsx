import '../syntax-highlight.css'
import '~/features/docs/docs-markdown.css'
import { Slot } from 'one'
import { SearchProvider } from '~/features/search/SearchProvider'

export default function DocsGroupLayout() {
  return (
    <SearchProvider>
      <Slot />
    </SearchProvider>
  )
}
