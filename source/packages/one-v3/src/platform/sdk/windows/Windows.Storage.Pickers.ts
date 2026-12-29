// generated from Windows.winmd by one-v3/native/windows
import type { StorageFile } from './Windows.Storage'

declare function __peachDesktop<T>(op: string, ...args: unknown[]): T

export class FileOpenPicker {
  #handle = __peachDesktop('Windows.Storage.Pickers.FileOpenPicker.ctor')
  readonly fileTypeFilter = {
    append: (value: string): void =>
      __peachDesktop(
        'Windows.Storage.Pickers.FileOpenPicker.get_FileTypeFilter.Append',
        this.#handle,
        value,
      ),
  }
  async pickSingleFileAsync(): Promise<StorageFile | null> {
    const handle = await __peachDesktop(
      'Windows.Storage.Pickers.FileOpenPicker.PickSingleFileAsync',
      this.#handle,
    )
    if (handle === null) return null
    return {
      get name(): string {
        return __peachDesktop('Windows.Storage.StorageFile.get_Name', handle)
      },
      get path(): string {
        return __peachDesktop('Windows.Storage.StorageFile.get_Path', handle)
      },
    }
  }
}
