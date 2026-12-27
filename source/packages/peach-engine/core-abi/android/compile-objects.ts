import { execFile } from 'node:child_process'
import { promisify } from 'node:util'
import { mapLimit } from '../../../../src/helpers/mapLimit'
import { nativeBuildJobs } from '../closure/objectCompiler'

const compile = promisify(execFile)

export async function compileAndroidObjects(
  commands: { compiler: string; args: string[] }[],
) {
  await mapLimit(commands, nativeBuildJobs(), ({ compiler, args }) =>
    compile(compiler, args),
  )
}
