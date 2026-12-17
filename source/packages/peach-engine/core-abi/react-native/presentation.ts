import processColor from 'react-native/Libraries/StyleSheet/processColor'
import {
  dismissActionSheet,
  presentActionSheet,
  presentShare,
} from '../ios/native-presentation'
import type { ActionSheetIOSOptions, ShareContent, ShareOptions } from 'react-native'

export const Share = {
  sharedAction: 'sharedAction',
  dismissedAction: 'dismissedAction',
  async share(content: ShareContent, options: ShareOptions = {}) {
    if (typeof content.message !== 'string' && typeof content.url !== 'string')
      throw new Error('At least one of URL and message is required')
    const result = await presentShare({
      message: content.message,
      url: content.url,
      subject: options.subject,
      anchor: options.anchor,
      excludedActivityTypes: options.excludedActivityTypes,
      tintColor: processColor(options.tintColor),
    })
    return {
      action: result.completed ? 'sharedAction' : 'dismissedAction',
      activityType: result.activityType,
    }
  },
}

export const ActionSheetIOS = {
  showActionSheetWithOptions(
    options: ActionSheetIOSOptions,
    callback: (index: number) => void,
  ) {
    presentActionSheet(
      { ...options, tintColor: processColor(options.tintColor) },
      callback,
    )
  },
  dismissActionSheet,
  showShareActionSheetWithOptions(
    options: ShareContent & ShareOptions,
    failure: (error: Error) => void,
    success: (completed: boolean, activityType: string | null) => void,
  ) {
    void presentShare({ ...options, tintColor: processColor(options.tintColor) }).then(
      (result) => success(result.completed, result.activityType),
      failure,
    )
  },
}
