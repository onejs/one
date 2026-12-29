// generated from Windows.winmd by one-v3/native/windows
declare function __peachDesktop<T>(op: string, ...args: unknown[]): T

export interface DataPackageView {
  contains(formatId: string): boolean
  getTextAsync(): Promise<string>
}

export const Clipboard = {
  getContent(): DataPackageView {
    const handle = __peachDesktop(
      'Windows.ApplicationModel.DataTransfer.Clipboard.GetContent',
    )
    return {
      contains(formatId: string): boolean {
        return __peachDesktop(
          'Windows.ApplicationModel.DataTransfer.DataPackageView.Contains',
          handle,
          formatId,
        )
      },
      async getTextAsync(): Promise<string> {
        return __peachDesktop(
          'Windows.ApplicationModel.DataTransfer.DataPackageView.GetTextAsync',
          handle,
        )
      },
    }
  },
}

export const StandardDataFormats = {
  get text(): string {
    return __peachDesktop(
      'Windows.ApplicationModel.DataTransfer.StandardDataFormats.get_Text',
    )
  },
}
