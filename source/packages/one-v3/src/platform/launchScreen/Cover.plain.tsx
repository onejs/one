import { observeStyleViewport, styleViewport } from '@one/runtime/native/style-viewport'
import { useSyncExternalStore, type CSSProperties } from 'react'
import { readLaunchScreenConfig } from './config'
import type { LaunchScreenCoverProps } from './types'
import type {} from '@one/runtime/native/launchSplashContract'

const nativeConfig = readLaunchScreenConfig()

const fill: CSSProperties = { position: 'absolute', inset: 0 }
const cover: CSSProperties = {
  ...fill,
  width: '100%',
  height: '100%',
  objectFit: 'cover',
}
const center: CSSProperties = {
  ...fill,
  display: 'flex',
  alignItems: 'center',
  justifyContent: 'center',
}

export function Cover({ artwork = true, children }: LaunchScreenCoverProps) {
  const scheme = useSyncExternalStore(observeStyleViewport, () =>
    styleViewport().dark ? 'dark' : 'light',
  )
  const splash =
    globalThis.__peachLaunchSplash?.[scheme] ??
    (nativeConfig
      ? {
          backgroundColor:
            scheme === 'dark'
              ? (nativeConfig.darkBackgroundColor ??
                nativeConfig.backgroundColor ??
                '#000000')
              : (nativeConfig.backgroundColor ?? '#ffffff'),
          backgroundImageUrl: nativeConfig.backgroundImage
            ? 'SplashBackgroundImage'
            : undefined,
          imageUrl: 'Splash',
          imageWidth: nativeConfig.width,
          cover: nativeConfig.cover,
          bounds: undefined,
        }
      : undefined)
  if (!splash) return null
  const { backgroundColor, backgroundImageUrl, imageUrl, imageWidth, bounds } = splash
  const scale = bounds ? imageWidth / bounds.width : 1
  return (
    <div
      aria-hidden
      style={{ ...fill, overflow: 'hidden', pointerEvents: 'none', backgroundColor }}
    >
      {backgroundImageUrl && <img alt="" src={backgroundImageUrl} style={cover} />}
      {artwork &&
        imageUrl &&
        (splash.cover ? (
          <img alt="" src={imageUrl} style={cover} />
        ) : (
          <div style={center}>
            {bounds ? (
              <div
                style={{
                  position: 'relative',
                  overflow: 'hidden',
                  width: imageWidth,
                  height: bounds.height * scale,
                }}
              >
                <img
                  alt=""
                  src={imageUrl}
                  style={{
                    position: 'absolute',
                    left: -bounds.left * scale,
                    top: -bounds.top * scale,
                    width: bounds.sourceWidth * scale,
                    height: bounds.sourceHeight * scale,
                  }}
                />
              </div>
            ) : (
              <img alt="" src={imageUrl} style={{ width: imageWidth }} />
            )}
          </div>
        ))}
      {children}
    </div>
  )
}
