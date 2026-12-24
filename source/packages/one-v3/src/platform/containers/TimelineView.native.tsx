import { useRef, useState } from 'react'
import {
  InsideContainer,
  assertOneNativeChildren,
  swiftStyleProps,
} from '../containerShared.native'
import {
  timelineCadences,
  type TimelineViewContext,
  type TimelineViewProps,
} from '../groupTypes'
import NativeTimelineView from '../specs/OneNativeTimelineViewNativeComponent.native'

function validDate(value: unknown): value is Date {
  return value instanceof Date && Number.isFinite(value.getTime())
}

// the schedule as the native view's private props. dates travel as ms since the epoch.
function timelineScheduleProps(schedule: TimelineViewProps['schedule']) {
  if (schedule === 'everyMinute')
    return { schedule: 'everyMinute', startDate: 0, interval: 0, dates: '[]' }
  if (schedule !== null && typeof schedule === 'object') {
    if (schedule.type === 'periodic') {
      if (!validDate(schedule.from))
        throw new Error('iOS.TimelineView periodic schedule from must be a valid Date')
      if (
        typeof schedule.by !== 'number' ||
        !Number.isFinite(schedule.by) ||
        schedule.by <= 0
      )
        throw new Error(
          'iOS.TimelineView periodic schedule by must be a positive number of seconds',
        )
      return {
        schedule: 'periodic',
        startDate: schedule.from.getTime(),
        interval: schedule.by,
        dates: '[]',
      }
    }
    if (schedule.type === 'explicit') {
      if (!Array.isArray(schedule.dates) || !schedule.dates.every(validDate))
        throw new Error(
          'iOS.TimelineView explicit schedule dates must be an array of valid Dates',
        )
      return {
        schedule: 'explicit',
        startDate: 0,
        interval: 0,
        dates: JSON.stringify(schedule.dates.map((date) => date.getTime())),
      }
    }
  }
  throw new Error(
    "iOS.TimelineView schedule must be 'everyMinute', { type: 'periodic', from, by } or { type: 'explicit', dates }",
  )
}

// native runs the schedule and reports each entry's date and cadence; the content
// closure runs in JavaScript with that context. no placeholder context is delivered,
// so nothing renders until the first entry, which SwiftUI reports as the view appears.
export function TimelineView({
  schedule,
  children,
  style,
  swiftStyle,
  ...props
}: TimelineViewProps) {
  const [context, setContext] = useState<TimelineViewContext | null>(null)
  const latest = useRef<TimelineViewContext | null>(null)
  if (typeof children !== 'function')
    throw new Error(
      'iOS.TimelineView takes a render function of its context; pass (context) => content',
    )
  const scheduleProps = timelineScheduleProps(schedule)
  const content = context === null ? null : children(context)
  assertOneNativeChildren(content, 'iOS.TimelineView')
  return (
    <NativeTimelineView
      {...props}
      {...swiftStyleProps(swiftStyle)}
      {...scheduleProps}
      style={[{ alignSelf: 'stretch' }, style]}
      onNativeTimelineViewTick={({ nativeEvent }) => {
        const time = nativeEvent?.time
        const cadence = timelineCadences.find((value) => value === nativeEvent?.cadence)
        if (typeof time !== 'number' || !Number.isFinite(time) || cadence === undefined)
          throw new Error('iOS.TimelineView emitted an invalid context')
        if (latest.current?.date.getTime() === time && latest.current.cadence === cadence)
          return
        latest.current = { date: new Date(time), cadence }
        setContext(latest.current)
      }}
    >
      <InsideContainer value={true}>{content}</InsideContainer>
    </NativeTimelineView>
  )
}
