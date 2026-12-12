import { FileSystem } from '../file-system/plain.android'
import { bunDatabase } from './builtin'
import { createOpenKeyValue } from './keyValue.native'

export class Database extends bunDatabase() {
  constructor(path = ':memory:') {
    if (
      path &&
      path !== ':memory:' &&
      !path.startsWith('/') &&
      !path.startsWith('file:')
    ) {
      const { applicationSupport } = FileSystem.getDirectories()
      path = decodeURIComponent(new URL(applicationSupport).pathname) + path
    }
    super(path || ':memory:')
  }

  static openKeyValue = createOpenKeyValue(Database)
}
