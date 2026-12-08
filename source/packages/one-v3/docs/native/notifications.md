---
title: Notifications
description: Local notifications, action buttons, Android channels, and push tokens on iOS, macOS and Android
---

`One.Notifications` shows notifications from your app, schedules them for
later, adds action buttons, and gets the device's push token. On iOS and
macOS it uses the UserNotifications framework. On Android it uses
`NotificationManager` to post, `AlarmManager` to schedule, and Firebase
Cloud Messaging for push tokens; Android has no action buttons or badge
count. On web it shows browser notifications immediately and cannot
schedule. Linux has no implementation: `One.Notifications` is missing
there.

It covers the whole local path: permission, scheduling, how a notification
shows while the app is open, and the tap that brings people back. Remote
push delivery itself comes from your server through APNs or FCM; One hands
you the token to send it to.

## Usage

Turn notifications on in `one.config.ts`, then rebuild your native binary:

```ts fileName=one.config.ts
import type { OneProjectOptions } from 'one'

export default {
  native: { app: { notifications: {} } },
} satisfies OneProjectOptions
```

Then ask for permission and schedule:

```tsx
import { One } from 'one'

async function remindInFiveMinutes() {
  const { granted } = await One.Notifications.requestPermissions()
  if (!granted) return
  await One.Notifications.schedule({
    identifier: 'tea',
    content: { title: 'Tea', body: 'Your tea is ready' },
    trigger: { type: 'timeInterval', seconds: 300 },
  })
}
```

The identifier names the request, so scheduling `tea` again replaces it
rather than adding a second reminder.

## How it works

**Config.** `notifications: {}` makes prebuild mark the app as using One's
notifications: on iOS it adds an Info.plist flag that installs One's
notification delegate at launch; on Android it adds the notification
permission and the receiver that delivers alarms and taps. Without it, One
installs nothing, so an app that uses another push library keeps that
library's delegate.

**Permission.** `requestPermissions` shows the system prompt on iOS and, on
Android 13 and later, asks for the notification permission. Older Android
versions have no runtime prompt, so it resolves the current status.

**Scheduling.** A `null` trigger posts at once. `timeInterval` waits a
number of seconds and can repeat; `date` fires at a time, and a past date
posts at once. iOS hands the request to the system. Android stores it and
sets an alarm: exact when the app may schedule exact alarms (always below
Android 12), otherwise inexact through `setAndAllowWhileIdle`. It posts
when the alarm fires;
the schedule survives restarts, and after a reboot future alarms are set
again, repeats start over from boot, and one-time reminders that expired
while the device was off are dropped.

**While the app is open.** When a notification arrives in the foreground,
native code asks JavaScript how to show it. `setHandler` answers with a
banner, list, sound, and badge choice. With no handler set, it shows in
full; with the handler set to `null`, it stays hidden. If the handler throws
or takes more than 3 seconds, native shows it in full rather than dropping
it. If nothing in JavaScript listens yet, it shows at once. Every foreground
arrival also fires `addReceivedListener`.

**Taps.** A tap fires `addResponseReceivedListener` with the notification and
the action identifier: the action's own identifier for a button, or
`DEFAULT_ACTION_IDENTIFIER` for the body. A tap that launches the app lands
before JavaScript is running, so native keeps it, and `getLastResponse`
returns it synchronously on start. `getPendingResponses` lists taps
native has delivered that you have not yet passed to
`acknowledgeResponse`. On iOS, One's delegate installs as the app
finishes launching, before that tap can arrive.

**Push tokens.** With `notifications: { push: true }`, iOS gets the APNs
entitlement and calls `registerForRemoteNotifications`, and the token comes
back as lowercase hex. On Android, push requires a source build to compile in
Firebase Messaging and return the FCM registration token. Without `push`, Firebase stays out of the Android
app and `getDevicePushToken` rejects on both platforms.

## API reference

**Permission and badge**

| Method | Resolves |
| --- | --- |
| getPermissions() | The current permission, without a prompt |
| requestPermissions(request?) | The permission after the prompt |
| getBadgeCount() | The app icon badge |
| setBadgeCount(count) | Whether it was set |

**Scheduling**

| Method | Resolves |
| --- | --- |
| schedule(request) | The request's identifier |
| cancelScheduled(id) | Once that request is removed |
| cancelAllScheduled() | Once every pending request is removed |
| getAllScheduled() | The pending requests |
| getPresented() | Notifications on screen now |
| dismiss(id), dismissAll() | Once removed from the screen |

**Events**

| Method | Returns |
| --- | --- |
| setHandler | Nothing |
| addReceivedListener | A subscription |
| addResponseReceivedListener | A subscription |
| getLastResponse | The launching tap, or null |
| clearLastResponse | Nothing |
| getPendingResponses | Taps not yet acknowledged |
| acknowledgeResponse(id) | Nothing |

**Categories, channels, and push**

| Method | Resolves |
| --- | --- |
| setCategory(id, actions, options?) | The registered category |
| getCategories(), deleteCategory(id) | The list, or whether it existed |
| setChannel(id, channel) | The channel, on Android |
| getChannel(id), getChannels() | Channels, on Android |
| deleteChannel(id) | Once removed |
| isPushAvailable() | Whether this build has push enabled (synchronous) |
| getDevicePushToken() | The push token |
| addPushTokenListener(listener) | A subscription, on refresh |

<PropsTable
  title="NotificationContentInput"
  source="notifications/types.ts#NotificationContentInput"
  data={[
    {
      "name": "title",
      "type": "string",
      "description": "The bold first line."
    },
    {
      "name": "subtitle",
      "type": "string",
      "description": "A second line."
    },
    {
      "name": "body",
      "type": "string",
      "description": "The message."
    },
    {
      "name": "data",
      "type": "Record<string, unknown>",
      "description": "Your own values, returned with the notification."
    },
    {
      "name": "sound",
      "type": "boolean",
      "description": "Play the default sound."
    },
    {
      "name": "badge",
      "type": "number",
      "description": "The app icon badge to set on iOS."
    },
    {
      "name": "categoryIdentifier",
      "type": "string",
      "description": "A category registered with setCategory, for its buttons."
    }
  ]}
/>

<PropsTable
  title="NotificationBehavior"
  source="notifications/types.ts#NotificationBehavior"
  data={[
    {
      "name": "shouldShowBanner",
      "type": "boolean",
      "description": "Slide in a banner."
    },
    {
      "name": "shouldShowList",
      "type": "boolean",
      "description": "Keep it in Notification Center or the shade."
    },
    {
      "name": "shouldPlaySound",
      "type": "boolean",
      "description": "Play its sound."
    },
    {
      "name": "shouldSetBadge",
      "type": "boolean",
      "description": "Apply its badge, on iOS."
    }
  ]}
/>

<PropsTable
  title="NotificationResponse"
  source="notifications/types.ts#NotificationResponse"
  data={[
    {
      "name": "notification",
      "type": "Notification",
      "description": "What was tapped."
    },
    {
      "name": "actionIdentifier",
      "type": "string",
      "description": "The button, or DEFAULT_ACTION_IDENTIFIER for the body."
    },
    {
      "name": "userText",
      "type": "string",
      "description": "Text typed into a text action."
    }
  ]}
/>

<PropsTable
  title="NotificationAction"
  source="notifications/types.ts#NotificationAction"
  data={[
    {
      "name": "identifier",
      "type": "string",
      "description": "Comes back as actionIdentifier."
    },
    {
      "name": "buttonTitle",
      "type": "string",
      "description": "The button text."
    },
    {
      "name": "options",
      "type": "NotificationActionOptions",
      "description": "Authentication, destructive, and foreground flags."
    },
    {
      "name": "textInput",
      "type": "NotificationTextInput",
      "description": "Turns the button into a text field."
    }
  ]}
/>

<PropsTable
  title="NotificationActionOptions"
  source="notifications/types.ts#NotificationActionOptions"
  data={[
    {
      "name": "isAuthenticationRequired",
      "type": "boolean",
      "default": "false",
      "description": "Unlock the device first."
    },
    {
      "name": "isDestructive",
      "type": "boolean",
      "default": "false",
      "description": "Show the button in red, on iOS."
    },
    {
      "name": "opensAppToForeground",
      "type": "boolean",
      "default": "true",
      "description": "Open the app when tapped."
    }
  ]}
/>

<PropsTable
  title="NotificationChannelInput"
  source="notifications/types.ts#NotificationChannelInput"
  data={[
    {
      "name": "name",
      "type": "string",
      "description": "Shown in Android settings."
    },
    {
      "name": "importance",
      "type": "NotificationImportance",
      "description": "none, min, low, default, high, or max."
    },
    {
      "name": "description",
      "type": "string",
      "description": "Shown under the name in settings."
    },
    {
      "name": "sound",
      "type": "boolean",
      "description": "Play a sound."
    },
    {
      "name": "vibrationPattern",
      "type": "number[]",
      "description": "Off and on durations in milliseconds."
    },
    {
      "name": "showBadge",
      "type": "boolean",
      "description": "Allow a launcher dot."
    }
  ]}
/>

<PropsTable
  title="NotificationPermissionResponse"
  source="notifications/types.ts#NotificationPermissionResponse"
  data={[
    {
      "name": "status",
      "type": "NotificationPermissionStatus",
      "description": "granted, denied, or undetermined."
    },
    {
      "name": "granted",
      "type": "boolean",
      "description": "Whether notifications can show."
    },
    {
      "name": "canAskAgain",
      "type": "boolean",
      "description": "Whether a prompt can still appear."
    },
    {
      "name": "ios",
      "type": "{ status: IosAuthorizationStatus }",
      "description": "The iOS status, including provisional."
    }
  ]}
/>

## Platform differences

| | iOS, macOS | Android | Web |
| --- | --- | --- | --- |
| Scheduling | The system | Alarms, exact when allowed | Immediate only (`trigger: null`) |
| Badge count | Set and read | `getBadgeCount` 0, `setBadgeCount` false | Same as Android |
| Action buttons | Yes | No (categories are not registered) | No |
| Channels | None | Required | None |
| Push token | APNs | FCM | Rejects |

## Limits and gotchas

- **Android alarms can be inexact.** From Android 12, without the exact
  alarm permission One falls back to `setAndAllowWhileIdle`, and doze can
  delay a reminder by minutes. Do not use it for alarm clock timing.
- **Repeating intervals on iOS are at least 60 seconds.** A shorter
  repeating interval rejects with `E_NOTIFICATIONS_TRIGGER`.
- **Create Android channels first.** Android shows notifications only in
  channels. Scheduling onto a `channelId` that does not exist creates it
  with default importance, named after the id; with no `channelId` it
  uses a default channel named after your app. A channel's settings apply when it is created;
  after that people own them in system settings, and `setChannel` cannot
  change them.
- **On Android the channel decides.** `shouldShowBanner` raises the
  notification's priority, but the channel's importance controls whether a
  banner appears. `shouldSetBadge` does nothing there.
- **Read the launching tap on start.** A tap that opens the app never reaches
  a listener. Call `getLastResponse` once JavaScript starts, then
  `clearLastResponse` so you do not handle it twice.
- **Category identifiers are strict.** They must be non-empty and contain no
  `:` or `-`; anything else throws, the same on every platform. A
  notification whose category is unknown posts without buttons.
- **`data` carries plain JSON.** Strings, numbers, booleans, null, arrays,
  and objects pass through. Functions and `undefined` are dropped, and a
  `Date` arrives as an empty object, so send timestamps as numbers.
- **Set the APNs environment for release.** iOS uses the `development`
  environment unless `apsEnvironment` is `production`, which builds for
  TestFlight and the App Store need.
- **Web shows notifications now or not at all.** Permissions follow the
  browser's `Notification.permission`. `schedule` posts a browser
  notification when permission is granted and the trigger is `null`, and
  rejects otherwise. Listeners never fire and nothing is stored.

## Examples

### Hide banners for the chat on screen

```tsx
import { useEffect } from 'react'
import { One } from 'one'

function useQuietChat(openChatId: string | null) {
  useEffect(() => {
    One.Notifications.setHandler({
      handleNotification: (notification) => {
        const chatId = notification.request.content.data.chatId
        const visible = chatId !== undefined && chatId === openChatId
        return {
          shouldShowBanner: !visible,
          shouldShowList: true,
          shouldPlaySound: !visible,
          shouldSetBadge: false,
        }
      },
    })
  }, [openChatId])
}
```

Messages for the open chat still land in the list but make no banner or
sound. The handler answers synchronously, well inside the 3 second limit.

### Reply from the notification

```tsx
import { useEffect } from 'react'
import { One } from 'one'

async function registerReply() {
  await One.Notifications.setCategory('message', [
    { identifier: 'reply', buttonTitle: 'Reply', textInput: { placeholder: 'Message' } },
    { identifier: 'read', buttonTitle: 'Mark as read', options: { opensAppToForeground: false } },
  ])
}

function useReplies(send: (chatId: string, text: string) => void) {
  useEffect(() => {
    const subscription = One.Notifications.addResponseReceivedListener((response) => {
      const chatId = response.notification.request.content.data.chatId
      if (response.actionIdentifier === 'reply' && typeof chatId === 'string' && response.userText) {
        send(chatId, response.userText)
      }
    })
    return () => subscription.remove()
  }, [send])
}
```

On iOS and macOS, notifications with `categoryIdentifier: 'message'` get
both buttons. Mark as read does not open the app, and the typed reply
arrives as `userText`.

### Open the right screen from a launching tap

```tsx
import { useEffect } from 'react'
import { One, useRouter } from 'one'

function useNotificationLinks() {
  const router = useRouter()
  useEffect(() => {
    const open = (url: unknown) => {
      if (typeof url === 'string') router.push(url)
    }
    const launch = One.Notifications.getLastResponse()
    if (launch) {
      open(launch.notification.request.content.data.url)
      One.Notifications.clearLastResponse()
    }
    const subscription = One.Notifications.addResponseReceivedListener((response) => {
      open(response.notification.request.content.data.url)
    })
    return () => subscription.remove()
  }, [router])
}
```

The launching tap and later taps take the same path. Clearing the stored
response keeps a remount from opening the screen again.

### Send the push token to your server

```tsx
import { One } from 'one'

async function registerForPush(upload: (token: { type: string; data: string }) => Promise<void>) {
  const { granted } = await One.Notifications.requestPermissions()
  if (!granted) return
  await upload(await One.Notifications.getDevicePushToken())
  One.Notifications.addPushTokenListener(upload)
}
```

The listener fires only when the token changes later, so read the current one
first. This needs `notifications: { push: true }` in the app config, and on
Android your Firebase project file set with `android.googleServicesFile`.
