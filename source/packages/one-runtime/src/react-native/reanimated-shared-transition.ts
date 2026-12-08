const error = new Error(
  'shared transitions are not supported by the core animation adapter',
)
error.name = 'UnsupportedFeatureError'
throw error

export {}
