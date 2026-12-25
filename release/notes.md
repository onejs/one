## What's changed

### Features

- Support Android builds and dev on Windows x64 hosts #1440 by @YevheniiKotyrlo

### Fixes

- Show a sheet whose content is one short line
- Let an id and a class go with their elements by @YevheniiKotyrlo
- A list row scrolled away before its SF Symbol loads keeps the symbol
- Apply CSS ::placeholder and ::selection colors to text inputs #1548
- Skip unchanged Android dev reinstall/restart and align Android OTA docs #1480 #1504
- Harden Windows file paste and build retries, update Windows Android docs #1440 by @YevheniiKotyrlo
- Normalize module paths and cross-drive checks on Windows #1440 by @YevheniiKotyrlo
- Harden CLI processes, command-line batching, and file retries on Windows #1440 by @YevheniiKotyrlo
- Coalesce rapid dev file saves into the waiting update #1639 by @YevheniiKotyrlo
- Read skipEnv from dist/server/serve.json in one serve instead of loading one.config.ts
- Handle exported aliases and destructured server exports in tree-shaking
- Keep host ONE_PUBLIC_ env vars and skip .env files under skipEnv #1637

### Performance

- Share a border's pictures among boxes alike by @YevheniiKotyrlo

### Contributors

- @YevheniiKotyrlo

**Full changelog**: https://github.com/onejs/one/compare/v3.24.0...v3.25.0
