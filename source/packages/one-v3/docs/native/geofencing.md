---
title: Geofencing
description: Monitor circular regions for enter and exit events
---

`One.Location` watches circular regions and tells you when the device
enters or leaves one: alert when the user reaches the office, silence
notifications at home, or log a store visit. A region is an identifier, a
center, and a radius in meters. For one-off positions and address lookup,
see [Location](location.md).

On iOS regions run on `CLLocationManager` with `CLCircularRegion`, keeping
Core Location's names and inputs. On Android they are `LocationManager`
proximity alerts, which need the precise location grant, and
`requestState` compares a fresh fix with the region. macOS has no region
monitoring. On web the calls validate their arguments and do nothing:
`startMonitoring` resolves, `monitoredRegions` is empty, `requestState`
resolves `unknown`, listeners never fire, and `requestAlwaysAuthorization`
resolves `denied`.

## Usage

```tsx
import { One } from 'one'

const permission = await One.Location.requestAlwaysAuthorization()
if (permission === 'always' || permission === 'whenInUse') {
  await One.Location.startMonitoring({
    identifier: 'office',
    center: { latitude: 37.7749, longitude: -122.4194 },
    radius: 100,
  })
  const entered = One.Location.addDidEnterRegionListener((region) => {
    console.log('entered', region.identifier)
  })
  const exited = One.Location.addDidExitRegionListener((region) => {
    console.log('exited', region.identifier)
  })
}
```

The listeners replace the location manager delegate and receive the region
that changed. Every listener hears every region, so check
`region.identifier`. Remove listeners when the screen no longer needs them,
and stop each region when tracking ends to save battery.

## How it works

Request the always grant while the app is active, usually after a tap. It
resolves with the resulting status: `notDetermined`, `restricted`,
`denied`, `whenInUse`, or `always`. An existing decision resolves without
another prompt. The request rejects when the usage text is missing or the
app is not active.

Add the prompt strings and background flag to the app config:

```ts fileName=one.config.ts
import type { OneProjectOptions } from 'one'

export default {
  app: { name: 'MyApp' },
  native: {
    app: {
      location: {
        whenInUse: 'Show places near you.',
        alwaysAndWhenInUse: 'Alert when you arrive or leave saved places.',
        background: true,
      },
    },
  },
} satisfies OneProjectOptions
```

`whenInUse` sets the in-use usage description. `alwaysAndWhenInUse` sets
the always description, which the always request needs on iOS.
`background: true` adds `location` to the iOS background modes and the
background location permissions to the Android manifest.

Each `startMonitoring` call adds one region, up to 20; the 21st rejects.
Starting a region again with the same values resolves without restarting
it, and changed values replace it. Stopping an identifier that is not
monitored resolves without effect. Invalid regions throw a `TypeError`
before reaching native. Starting without permission rejects, and so does
starting where the hardware cannot monitor regions, such as the iOS
Simulator; test delivery on a device.

A region's state is `unknown`, `inside`, or `outside`. No event fires for
the first determination, so call `requestState` for the current state; it
rejects for an identifier that is not monitored. A region with
`notifyOnEntry` or `notifyOnExit` off never emits that event, but its state
still updates.

Monitored regions belong to the running process. iOS can relaunch a
terminated app for a region event, but events reach your listeners only
for regions started since launch, so call `startMonitoring` again on every
launch.

## API reference

<PropsTable
  title="Methods"
  data={[
    {
      "name": "requestAlwaysAuthorization",
      "type": "() => Promise<LocationPermissionStatus>",
      "description": "Ask for the always grant. Resolves with the result."
    },
    {
      "name": "startMonitoring",
      "type": "(region: LocationRegion) => Promise<void>",
      "description": "Start watching one circular region."
    },
    {
      "name": "stopMonitoring",
      "type": "(identifier: string) => Promise<void>",
      "description": "Stop watching one region."
    },
    {
      "name": "monitoredRegions",
      "type": "() => LocationRegion[]",
      "description": "The regions watched right now."
    },
    {
      "name": "requestState",
      "type": "(identifier: string) => Promise<RegionState>",
      "description": "Ask for the current state once."
    },
    {
      "name": "addDidEnterRegionListener",
      "type": "(listener: (region: LocationRegion) => void) => RegionSubscription",
      "description": "Call the listener when the device enters any monitored region."
    },
    {
      "name": "addDidExitRegionListener",
      "type": "(listener: (region: LocationRegion) => void) => RegionSubscription",
      "description": "Call the listener when the device leaves any monitored region."
    }
  ]}
/>

<PropsTable
  title="Region"
  source="location/contracts.ts#LocationRegion"
  data={[
    {
      "name": "identifier",
      "type": "string",
      "description": "Required, non-empty. Unique per region."
    },
    {
      "name": "center",
      "type": "RegionCenter",
      "description": "Latitude and longitude of the middle."
    },
    {
      "name": "radius",
      "type": "number",
      "description": "Radius in meters."
    },
    {
      "name": "notifyOnEntry",
      "type": "boolean",
      "description": "Emit enter events. Default true."
    },
    {
      "name": "notifyOnExit",
      "type": "boolean",
      "description": "Emit exit events. Default true."
    },
    {
      "name": "state",
      "type": "RegionState",
      "description": "unknown, inside, or outside, as last determined. Set on reads; ignored on start."
    }
  ]}
/>

<PropsTable
  title="Center"
  source="location/contracts.ts#RegionCenter"
  data={[
    {
      "name": "latitude",
      "type": "number",
      "description": "Degrees north of the equator."
    },
    {
      "name": "longitude",
      "type": "number",
      "description": "Degrees east of Greenwich."
    }
  ]}
/>

## Platform differences

| | iOS | Android | macOS | Web |
| --- | --- | --- | --- | --- |
| Region monitoring | Core Location | Not yet | Not yet | No-op |
| Limit | 20 regions | | | |

## Limits and gotchas

- **Monitoring costs battery.** Regions keep location hardware active.
  Stop every region when tracking ends.
- **No event for the starting state.** Listeners fire on crossings only.
  Call `requestState` for the current inside or outside.
- **Restarting an unchanged region is free.** Call `startMonitoring` on
  every launch; an unchanged region is not restarted.
- **The simulator cannot monitor regions.** iOS region calls reject there.
  Test enter and exit delivery on a device.
- **Flags gate events, not state.** A region with entry off still tracks
  inside and outside; it never emits the entry event.

## Examples

### Alert on arriving at the office

```tsx examples/native/useOfficeArrival.tsx
import { useEffect } from 'react'
import { One } from 'one'

const OFFICE = {
  identifier: 'office',
  center: { latitude: 37.7749, longitude: -122.4194 },
  radius: 100,
}

export function useOfficeArrival(onArrive: (at: number) => void) {
  useEffect(() => {
    async function monitor() {
      const permission = await One.Location.requestAlwaysAuthorization()
      if (permission !== 'always' && permission !== 'whenInUse') return
      await One.Location.startMonitoring(OFFICE)
      const state = await One.Location.requestState(OFFICE.identifier)
      if (state === 'inside') onArrive(Date.now())
      return One.Location.addDidEnterRegionListener((region) => {
        if (region.identifier === OFFICE.identifier) onArrive(Date.now())
      })
    }
    const subscription = monitor()
    return () => {
      void subscription.then((sub) => sub?.remove())
      void One.Location.stopMonitoring(OFFICE.identifier)
    }
  }, [onArrive])
}
```

The state check covers a user who opens the app already inside, since no
enter event fires for them. Cleanup removes the listener and the region
together.

### Silence notifications at home

```tsx examples/native/useAtHome.tsx
import { useEffect, useState } from 'react'
import { One } from 'one'

const HOME = {
  identifier: 'home',
  center: { latitude: 37.3382, longitude: -121.8863 },
  radius: 150,
}

export function useAtHome() {
  const [atHome, setAtHome] = useState(false)

  useEffect(() => {
    async function monitor() {
      const permission = await One.Location.requestAlwaysAuthorization()
      if (permission !== 'always' && permission !== 'whenInUse') return
      await One.Location.startMonitoring(HOME)
      setAtHome((await One.Location.requestState(HOME.identifier)) === 'inside')
      const entered = One.Location.addDidEnterRegionListener((region) => {
        if (region.identifier === HOME.identifier) setAtHome(true)
      })
      const exited = One.Location.addDidExitRegionListener((region) => {
        if (region.identifier === HOME.identifier) setAtHome(false)
      })
      return () => {
        entered.remove()
        exited.remove()
      }
    }
    const cleanup = monitor()
    return () => {
      void cleanup.then((remove) => remove?.())
      void One.Location.stopMonitoring(HOME.identifier)
    }
  }, [])

  return atHome
}
```

Both crossings drive one boolean, seeded from the current state so the
first render is already right. Screens read the boolean instead of
touching regions.
