// one/ios where SwiftUI is absent: each control raises the unsupported error
import { iosColor } from '../platform/color/unavailableColors'
import {
  CNContactStore,
  CNContactViewController,
  CNMutableContact,
} from '../platform/contact-ui/index'
import { DataScannerViewController } from '../platform/data-scanner/index'
import {
  MFMailComposeViewController,
  MFMessageComposeViewController,
} from '../platform/message-ui/index'
import { Swift } from '../platform/unsupported'
import { VNDocumentCameraViewController } from '../platform/vision-kit/index'
import type { presentAlert as nativePresentAlert } from '../platform/alert.ios'

const presentAlert: typeof nativePresentAlert = () =>
  Promise.reject(new Error('iOS.presentAlert requires an iOS native build'))

export const iOS = /* @__PURE__ */ (() =>
  Object.freeze({
    ...Swift,
    Color: iosColor,
    CNContactStore,
    CNContactViewController,
    CNMutableContact,
    DataScannerViewController,
    MFMailComposeViewController,
    MFMessageComposeViewController,
    VNDocumentCameraViewController,
    presentAlert,
  }))()
