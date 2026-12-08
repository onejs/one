export default {
  isFileUploadSupported: async () => true,
  shouldStartLoadWithLockIdentifier(allowed: boolean, identifier: number) {
    __peachCall('webViewPolicy', Number(allowed), identifier)
  },
}
