import { compileNativeStylesheet } from '../../source/packages/one-runtime/src/core/web/pcss-compile'

const work = process.argv[2]!
const written = await Bun.file(`${import.meta.dir}/tailwind.css`).text()
const oldSafari = /@supports \(+-webkit-hyphens[^{]+\{/
if (!oldSafari.test(written))
  throw new Error('tailwind.css sets nothing for a browser without @property')

const sheets = {
  written,
  fallback: written.replace(oldSafari, '@supports (display: block){'),
}
for (const [name, sheet] of Object.entries(sheets))
  await Bun.write(`${work}/${name}.sheet`, await compileNativeStylesheet(sheet))

const selectors = written.matchAll(/(?<=[{}(])\.((?:\\.|[A-Za-z_-])(?:\\.|[\w-])*)/g)
const utilities = new Set(
  Array.from(selectors, ([, name]) => name!.replace(/\\(.)/g, '$1')),
)
await Bun.write(`${work}/utilities.txt`, [...utilities].join('\n'))
