import { useEffect, useRef, useState } from 'react'
const long = 'Always start from the beginning'
function Pick({ id, children, ...rest }: any) {
  return <select id={id} aria-label={id} {...rest}>{children ?? <><option value="a">{long}</option><option value="b">Continue</option></>}</select>
}
export default function Selects() {
  const root = useRef<any>(null)
  const [kept] = useState('a')
  const [seen, setSeen] = useState('none')
  useEffect(() => { setTimeout(() => {
    const out: any[] = []
    for (const n of root.current.querySelectorAll('select, [data-m]')) { const r = n.getBoundingClientRect(); out.push([n.id || n.getAttribute('data-m'), r.x, r.y, r.width, r.height]) }
    console.log('|rects|' + JSON.stringify(out))
  }, 1500) }, [])
  const heard = (e: any) => { setSeen(e.target.id + ' ' + e.target.value); console.log('|change| ' + e.target.id + ' ' + e.target.value) }
  return (
    <main ref={root} onChange={heard} style={{ backgroundColor: 'white', color: 'black', padding: 20, fontSize: 16, height: '100vh', boxSizing: 'border-box' }}>
      <style>{`.reset, .reset * { margin: 0; padding: 0; border: 0 solid }  .tall option { line-height: 60px; padding: 20px }`}</style>
      <p data-m="seen" style={{ margin: 0 }}>{`Changed: ${seen}`}</p>
      <p><Pick id="short"><option value="a">Off</option><option value="b">On</option></Pick></p>
      <p><Pick id="long" /></p>
      <p><Pick id="wide" style={{ width: 280, height: 40 }} /></p>
      <p className="reset"><Pick id="reset" /></p>
      <p className="tall">Beside <Pick id="tall" /> text</p>
      <p>Beside <Pick id="plain" /> text</p>
      <p><Pick id="label"><option value="a" label="A very long displayed label">X</option><option value="b">Y</option></Pick></p>
      <p><Pick id="placeholder" defaultValue=""><option value="" hidden>Choose a country first</option><option value="n">Norway</option><option value="p" disabled>Peru</option><optgroup label="Gone" hidden><option value="g">Gone</option></optgroup></Pick></p>
      <p><Pick id="controlled" value={kept} /></p>
      <p dir="rtl"><Pick id="rtl" /></p>
      <p><Pick id="narrow" style={{ width: 120, color: 'crimson', fontSize: 20 }} /></p>
      <p><Pick id="off" disabled /></p>
      <p><Pick id="cleared" ref={(n: any) => { if (n) setTimeout(() => { n.selectedIndex = -1 }, 300) }} /></p>
    </main>
  )
}
