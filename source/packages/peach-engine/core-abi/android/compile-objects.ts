import { execFile } from 'node:child_process'
import { availableParallelism } from 'node:os'
import { promisify } from 'node:util'

const compile = promisify(execFile)

export async function compileAndroidObjects(
  commands: { compiler: string; args: string[] }[],
) {
  const grant = Number(process.env.TM_EXEC_CPU_CORES)
  const cores = Number.isSafeInteger(grant) && grant > 0 ? grant : availableParallelism()
  for (let index = 0; index < commands.length; index += cores) {
    const results = await Promise.allSettled(
      commands
        .slice(index, index + cores)
        .map(({ compiler, args }) => compile(compiler, args)),
    )
    const failure = results.find((result) => result.status === 'rejected')
    if (failure) throw failure.reason
  }
}
