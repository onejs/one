export const Linking = Object.freeze({
  async open(href: string) {
    await __peachCall('openURL', href)
  },
})

export function openLink(href: string) {
  void Linking.open(href).catch(console.error)
}
