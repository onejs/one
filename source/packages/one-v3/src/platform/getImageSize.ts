export function getImageSize(source: string): Promise<{ width: number; height: number }> {
  return new Promise((resolve, reject) => {
    const image = new globalThis.Image()
    const fail = () => reject(new Error('Unable to read image dimensions'))
    image.onload = () => {
      const { naturalWidth: width, naturalHeight: height } = image
      if (width > 0 && height > 0) resolve({ width, height })
      else fail()
    }
    image.onerror = fail
    image.src = source
  })
}
