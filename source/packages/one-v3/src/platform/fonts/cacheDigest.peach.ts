import { createDigestApi } from '../crypto/digestApi'
import { webDigestSource } from '../crypto/web'

export const { digestString: digestFontCacheUrl } = createDigestApi(webDigestSource)
