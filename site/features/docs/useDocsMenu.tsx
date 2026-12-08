import React, { startTransition, useEffect } from 'react'
import { usePathname, useRouter } from 'one'
import { getSectionForPath, getSectionPages } from './sections'

export const useDocsMenu = () => {
  const [open, setOpen] = React.useState(false)
  const pathname = usePathname()
  const router = useRouter()
  const currentPath = pathname.replace(/\/+$/, '') || '/'
  const section = getSectionForPath(currentPath)
  const pages = getSectionPages(section)
  const currentPageIndex = pages.findIndex((page) => page.route === currentPath)
  const previous = currentPageIndex > 0 ? pages[currentPageIndex - 1] : undefined
  let nextIndex = currentPageIndex >= 0 ? currentPageIndex + 1 : -1
  let next = nextIndex >= 0 ? pages[nextIndex] : undefined
  while (next && next.route.startsWith('http')) {
    next = pages[++nextIndex]
  }

  useEffect(() => {
    return router.subscribe(() => {
      startTransition(() => {
        setOpen(false)
      })
    })
  }, [])

  return {
    open,
    setOpen,
    currentPath,
    section,
    next,
    previous,
  }
}
