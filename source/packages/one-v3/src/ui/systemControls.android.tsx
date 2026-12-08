import { Compose } from '../platform/compose.android'
import type { SystemControls } from './systemControls.ts'

export const systemControls: SystemControls = {
  Switch({ checked, disabled, label, press }) {
    return (
      <Compose.Switch
        isOn={checked}
        disabled={disabled}
        accessibilityLabel={label}
        composeStyle={{ width: 64 }}
        onIsOnChange={press}
      />
    )
  },
  Slider({ value, min, max, step, disabled, label, change }) {
    const intervals = (max - min) / step
    const rounded = Math.round(intervals)
    const discrete =
      rounded > 0 &&
      rounded <= 1001 &&
      Math.abs(intervals - rounded) <= Number.EPSILON * Math.max(1, intervals) * 8
    return (
      <Compose.Slider
        value={value}
        minimumValue={min}
        maximumValue={max}
        step={discrete ? step : 0}
        disabled={disabled}
        accessibilityLabel={label}
        composeStyle={{ fillMaxWidth: true }}
        onValueChange={change}
      />
    )
  },
  Progress({ value, label }) {
    return (
      <Compose.LinearProgressIndicator
        progress={value}
        accessibilityLabel={label}
        composeStyle={{ fillMaxWidth: true }}
      />
    )
  },
  Toggle({ pressed, disabled, text, label, change }) {
    return (
      <Compose.ToggleButton
        checked={pressed}
        enabled={!disabled}
        accessibilityLabel={label}
        onCheckedChange={change}
      >
        <Compose.Text text={text} />
      </Compose.ToggleButton>
    )
  },
}
