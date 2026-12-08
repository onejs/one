import { usePathname } from 'one'

// the home hero paints its own yellow, so only secondary pages get the gradient
export const TopGradient = () => {
  const pathname = usePathname()
  if (pathname === '/') return null
  return <div className="top-gradient" />
}
