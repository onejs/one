import {
  spawnSync,
  type SpawnSyncOptionsWithStringEncoding,
  type SpawnSyncReturns,
} from 'node:child_process'
import fs from 'node:fs'
import os from 'node:os'
import path from 'node:path'

// the one place shipped Peach code names Team Machine's `tm` (lint
// peach-engine/no-team-machine-command). a released CLI runs on machines
// without Team Machine, so a host with no ~/.team-machine never spawns it.
export const TEAM_MACHINE_CLI = 'tm'

// `tm <args>` on a Team Machine host; undefined anywhere else.
export function runTeamMachine(
  args: string[],
  options: Omit<SpawnSyncOptionsWithStringEncoding, 'encoding'> = {},
): SpawnSyncReturns<string> | undefined {
  if (!fs.existsSync(path.join(os.homedir(), '.team-machine'))) return undefined
  return spawnSync(TEAM_MACHINE_CLI, args, {
    ...options,
    encoding: 'utf8',
    windowsHide: true,
  })
}
