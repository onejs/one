'use client'

import { Link as OneLink, useRouter, type LinkProps as OneLinkProps } from 'one'
import { memo, useCallback, useContext, useEffect, useMemo, useState, type ReactNode } from 'react'
import { createPortal } from 'react-dom'
import { SearchContext } from './SearchContext'

const API_KEY = '944bc68c2db83c04ef4785e559c6c573'
const APP_ID = '4XXMYD3SML'
const INDEX = 'one_docs'

export type LinkProps = OneLinkProps

export const Link = ({ className, ...props }: LinkProps) => {
  return (
    <OneLink
      {...props}
      className={['t_Link', className].filter(Boolean).join(' ')}
    />
  )
}

let DocSearchModal: any

export const SearchProvider = memo(({ children }: { children?: ReactNode }) => {
  const router = useRouter()
  const [isOpen, setIsOpen] = useState(false)
  const [initialQuery, setInitialQuery] = useState<string | null>(null)
  const [show, setShow] = useState(false)

  const onInput = useCallback((e: KeyboardEvent) => {
    setIsOpen(true)
    setInitialQuery(e.key)
  }, [])
  const onOpen = useCallback(() => setIsOpen(true), [])
  const onClose = useCallback(() => setIsOpen(false), [])

  useSearchKeyboard({
    isOpen,
    onOpen,
    onClose,
    onInput,
  })

  const contextValue = useMemo(
    () => ({
      isOpen,
      onOpen,
      onClose,
      onInput,
    }),
    [isOpen, onOpen, onClose, onInput]
  )

  useEffect(() => {
    if (!DocSearchModal && isOpen) {
      import('./DocSearch').then((x) => {
        DocSearchModal = x.default
        setShow(true)
      })
    }
  }, [isOpen])

  return (
    <SearchContext.Provider value={contextValue}>
      {children}

      {isOpen &&
        show &&
        DocSearchModal &&
        createPortal(
          <DocSearchModal
            placeholder="Search One docs..."
            hitComponent={ResultItem}
            searchParameters={{
              facetFilters: [],
              distinct: 1,
            }}
            initialQuery={initialQuery || ''}
            initialScrollY={window.scrollY}
            onClose={onClose}
            appId={APP_ID}
            apiKey={API_KEY}
            indexName={INDEX}
            navigator={{
              navigate({ itemUrl }: { itemUrl: string }) {
                setIsOpen(false)
                router.push(itemUrl as any)
              },
            }}
            transformItems={(items: any[]) => {
              return items.map((item) => {
                const url = new URL(item.url)
                return {
                  ...item,
                  url: `${url.pathname}${url.hash}`,
                  content: item.content,
                  highlightedContent:
                    item._highlightResult?.content?.value || item.content,
                  snippet: item._snippetResult?.content?.value || '',
                  objectID: item.objectID,
                  type: item.type || 'content',
                }
              })
            }}
          />,
          document.body
        )}
    </SearchContext.Provider>
  )
})

const ResultItem = ({ hit, children }: { hit: { url: string }; children: ReactNode }) => {
  const { onClose } = useContext(SearchContext)

  return (
    <Link href={hit.url as any} onClick={onClose}>
      <span style={{ color: 'var(--color)' }}>{children}</span>
    </Link>
  )
}

const useSearchKeyboard = ({ isOpen, onOpen, onClose }: any) => {
  useEffect(() => {
    const onKeyDown = (event: KeyboardEvent) => {
      function open() {
        if (!document.body.classList.contains('DocSearch--active')) {
          onOpen()
        }
      }
      if (
        (isOpen && event.key === 'Escape') ||
        (event.key === 'k' && (event.metaKey || event.ctrlKey)) ||
        (!isFocusedSomewhere(event) && event.key === '/' && !isOpen)
      ) {
        event.preventDefault()

        if (isOpen) {
          onClose()
        } else if (!document.body.classList.contains('DocSearch--active')) {
          open()
        }
      }
    }

    window.addEventListener('keydown', onKeyDown)
    return () => {
      window.removeEventListener('keydown', onKeyDown)
    }
  }, [isOpen, onOpen, onClose])
}

const isFocusedSomewhere = (event: KeyboardEvent) => {
  const element = event.target as HTMLElement | null
  if (!element) return false
  const tagName = element.tagName
  return (
    element.isContentEditable ||
    tagName === 'INPUT' ||
    tagName === 'SELECT' ||
    tagName === 'TEXTAREA'
  )
}
