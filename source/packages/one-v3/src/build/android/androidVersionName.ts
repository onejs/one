// the versionName of an app whose config sets no app.version
export const androidVersionName = (app: { version?: string }) => app.version ?? '1.0.0'
