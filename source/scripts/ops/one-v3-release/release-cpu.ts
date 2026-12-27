import { ensureHeavyCoreGrant } from '../../lib/heavy-admission'

// leave the shared builders room for landings, including inside a wider parent window
const limit = process.platform === 'linux' ? 4 : 2

export function releaseBuildEnv(grant: number | null = null) {
  const cores = String(
    Math.min(
      limit,
      grant ?? limit,
      ...[
        process.env.TM_EXEC_CPU_CORES,
        process.env.CONTRAST_HEAVY_CPU_CORES,
        process.env.CI_RUNNER_COMMAND_CORES,
        process.env.JOBS,
      ]
        .map(Number)
        .filter((n) => Number.isSafeInteger(n) && n > 0),
    ),
  )
  return {
    TM_EXEC_CPU_CORES: cores,
    JOBS: cores,
    GOMAXPROCS: cores,
    RAYON_NUM_THREADS: cores,
    UV_THREADPOOL_SIZE: cores,
    BINARYEN_CORES: cores,
    EMCC_CORES: cores,
  }
}

export function admitRelease(script: string) {
  const requested = Number(releaseBuildEnv().TM_EXEC_CPU_CORES)
  const grant = ensureHeavyCoreGrant(requested, script, process.argv.slice(2), {
    memoryMib: Math.max(4096, requested * 1536),
    // heavy windows serve the highest number first. normal agent builds start at six.
    priority: 0,
  })
  Object.assign(process.env, releaseBuildEnv(grant))
}

export function androidJavaEnv() {
  const flag = '-XX:ActiveProcessorCount=' + releaseBuildEnv().TM_EXEC_CPU_CORES
  return {
    JAVA_TOOL_OPTIONS: [process.env.JAVA_TOOL_OPTIONS, flag].filter(Boolean).join(' '),
  }
}
