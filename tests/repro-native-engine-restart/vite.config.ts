import { appendFileSync } from 'node:fs'
import { randomUUID } from 'node:crypto'
import { join } from 'node:path'
import { one } from 'one/vite'
import { defineConfig, type Plugin } from 'vite'

// Each load of this file draws its own id, which tags every call its native plugin's hooks get for app/index.tsx.
const instance = randomUUID().slice(0, 8)
const record = (event: string) => appendFileSync(join(process.cwd(), 'hooks.log'), `${instance} ${event}\n`)
const isIndex = (id: string) => /[\\/]app[\\/]index\.tsx$/.test(id)
record('config-loaded')

const configInstance: Plugin = {
  name: 'repro:config-instance',
  api: {
    vxrnNative: () => ({
      name: 'repro:config-instance-native',
      transform(_code: string, id: string) {
        if (isIndex(id)) record('transform')
      },
      watchChange(id: string) {
        if (isIndex(id)) record('watchChange')
      },
      closeWatcher() {
        record('closeWatcher')
      },
    }),
  },
}

export default defineConfig({
  plugins: [one(), configInstance],
})
// restart
// restart
// restart
// restart
// restart
// restart
