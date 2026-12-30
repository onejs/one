import {
  ContactsNotFoundError,
  ContactsPermissionError,
  LocationPermissionError,
  LocationUnavailableError,
  MotionPermissionError,
  PhotoLibraryNotFoundError,
  PhotoLibraryPermissionError,
  PurchaseConnectionError,
} from './errors'
import { unavailableOnMac } from './nativeError'
import { activityContentState } from './widgets/view'
import type { ContactsPermissionStatus } from './contacts/types'
import type { LocationPermissionStatus } from './location/contracts'
import type { PedometerPermissionResponse } from './pedometer/types'
import type { PhotoLibraryPermissionStatus } from './photo-library/contracts'
import type { ScreenOrientationValue } from './screen-orientation/contracts'

function fail(operation: string): () => never {
  return () => {
    throw unavailableOnMac(operation)
  }
}

function reject(operation: string): () => Promise<never> {
  return async () => {
    throw unavailableOnMac(operation)
  }
}

export const AppIntents = Object.freeze({ defineAction: fail('AppIntents.defineAction') })

export const Auth = Object.freeze({
  Apple: Object.freeze({
    isAvailable: false as const,
    signIn: reject('Auth.Apple.signIn'),
    getCredentialState: reject('Auth.Apple.getCredentialState'),
  }),
})

export const BackgroundTasks = Object.freeze({
  defineTask: fail('BackgroundTasks.defineTask'),
  submit: reject('BackgroundTasks.submit'),
  getPending: reject('BackgroundTasks.getPending'),
  cancel: fail('BackgroundTasks.cancel'),
})

export const Barometer = Object.freeze({
  isAvailable: () => false,
  setUpdateInterval: fail('Barometer.setUpdateInterval'),
  addListener: fail('Barometer.addListener'),
})

export const Contacts = Object.freeze({
  PermissionError: ContactsPermissionError,
  NotFoundError: ContactsNotFoundError,
  getPermissionStatus: (): ContactsPermissionStatus => 'denied',
  requestPermission: reject('Contacts.requestPermission'),
  pickContact: reject('Contacts.pickContact'),
  search: reject('Contacts.search'),
  create: reject('Contacts.create'),
  update: reject('Contacts.update'),
  delete: reject('Contacts.delete'),
})

export const ImageManipulator = Object.freeze({
  transform: reject('ImageManipulator.transform'),
})

export const LightSensor = Object.freeze({
  isAvailable: () => false,
  setUpdateInterval: fail('LightSensor.setUpdateInterval'),
  addListener: fail('LightSensor.addListener'),
})

export const Location = Object.freeze({
  PermissionError: LocationPermissionError,
  UnavailableError: LocationUnavailableError,
  getPermissionStatus: (): LocationPermissionStatus => 'denied',
  requestWhenInUsePermission: reject('Location.requestWhenInUsePermission'),
  requestAlwaysAuthorization: reject('Location.requestAlwaysAuthorization'),
  getCurrentPosition: reject('Location.getCurrentPosition'),
  watchPosition: fail('Location.watchPosition'),
  geocodeAddress: reject('Location.geocodeAddress'),
  reverseGeocode: reject('Location.reverseGeocode'),
  startMonitoring: reject('Location.startMonitoring'),
  stopMonitoring: reject('Location.stopMonitoring'),
  monitoredRegions: () => [],
  requestState: reject('Location.requestState'),
  addDidEnterRegionListener: fail('Location.addDidEnterRegionListener'),
  addDidExitRegionListener: fail('Location.addDidExitRegionListener'),
})

export const MapServices = Object.freeze({
  search: reject('MapServices.search'),
  autocomplete: reject('MapServices.autocomplete'),
  resolveSuggestion: reject('MapServices.resolveSuggestion'),
  directions: reject('MapServices.directions'),
})

export const Motion = Object.freeze({
  PermissionError: MotionPermissionError,
  getAvailability: () => ({
    accelerometer: false,
    gyroscope: false,
    magnetometer: false,
    deviceMotion: false,
  }),
  addListener: fail('Motion.addListener'),
})

export const Pedometer = Object.freeze({
  isAvailable: () => false,
  watchStepCount: fail('Pedometer.watchStepCount'),
  getStepCount: reject('Pedometer.getStepCount'),
  async getPermissions(): Promise<PedometerPermissionResponse> {
    return { status: 'denied', granted: false, canAskAgain: false }
  },
  requestPermissions: reject('Pedometer.requestPermissions'),
})

export const PhotoLibrary = Object.freeze({
  PermissionError: PhotoLibraryPermissionError,
  NotFoundError: PhotoLibraryNotFoundError,
  getAddPermissionStatus: (): PhotoLibraryPermissionStatus => 'denied',
  getReadPermissionStatus: (): PhotoLibraryPermissionStatus => 'denied',
  requestAddPermission: reject('PhotoLibrary.requestAddPermission'),
  requestReadPermission: reject('PhotoLibrary.requestReadPermission'),
  presentLimitedLibraryPicker: reject('PhotoLibrary.presentLimitedLibraryPicker'),
  listAssets: reject('PhotoLibrary.listAssets'),
  getAsset: reject('PhotoLibrary.getAsset'),
  listAlbums: reject('PhotoLibrary.listAlbums'),
  getAlbum: reject('PhotoLibrary.getAlbum'),
  createAlbum: reject('PhotoLibrary.createAlbum'),
  renameAlbum: reject('PhotoLibrary.renameAlbum'),
  listAlbumAssets: reject('PhotoLibrary.listAlbumAssets'),
  addAssetToAlbum: reject('PhotoLibrary.addAssetToAlbum'),
  removeAssetFromAlbum: reject('PhotoLibrary.removeAssetFromAlbum'),
  deleteAlbum: reject('PhotoLibrary.deleteAlbum'),
  setFavorite: reject('PhotoLibrary.setFavorite'),
  deleteAsset: reject('PhotoLibrary.deleteAsset'),
  replaceImageContent: reject('PhotoLibrary.replaceImageContent'),
  replaceVideoContent: reject('PhotoLibrary.replaceVideoContent'),
  revertAssetContent: reject('PhotoLibrary.revertAssetContent'),
  exportOriginalAsset: reject('PhotoLibrary.exportOriginalAsset'),
  exportCurrentImage: reject('PhotoLibrary.exportCurrentImage'),
  exportCurrentVideo: reject('PhotoLibrary.exportCurrentVideo'),
  saveImage: reject('PhotoLibrary.saveImage'),
  saveVideo: reject('PhotoLibrary.saveVideo'),
})

export const Purchases = Object.freeze({
  ConnectionError: PurchaseConnectionError,
  getProducts: reject('Purchases.getProducts'),
  purchase: reject('Purchases.purchase'),
  getCurrentEntitlements: reject('Purchases.getCurrentEntitlements'),
  getUnfinishedTransactions: reject('Purchases.getUnfinishedTransactions'),
  finishTransaction: reject('Purchases.finishTransaction'),
  addTransactionListener: fail('Purchases.addTransactionListener'),
  sync: reject('Purchases.sync'),
  showManageSubscriptions: reject('Purchases.showManageSubscriptions'),
})

export const QuickActions = Object.freeze({
  setItems: reject('QuickActions.setItems'),
  getItems: reject('QuickActions.getItems'),
  getInitialAction: () => null,
  clearInitialAction: fail('QuickActions.clearInitialAction'),
  addListener: fail('QuickActions.addListener'),
})

export const ScreenOrientation = Object.freeze({
  async getOrientation(): Promise<ScreenOrientationValue> {
    return 'unknown'
  },
  lock: reject('ScreenOrientation.lock'),
  unlock: reject('ScreenOrientation.unlock'),
  addChangeListener: fail('ScreenOrientation.addChangeListener'),
})

export const ShareTarget = Object.freeze({
  getDrafts: reject('ShareTarget.getDrafts'),
  discardDraft: reject('ShareTarget.discardDraft'),
})

export const StoreReview = Object.freeze({
  requestReview: reject('StoreReview.requestReview'),
})

export const Widgets = Object.freeze({
  write: reject('Widgets.write'),
  writeView: reject('Widgets.writeView'),
  claimActions: reject('Widgets.claimActions'),
  onAction: fail('Widgets.onAction'),
})

export const LiveActivities = Object.freeze({
  contentState: activityContentState,
  start: reject('LiveActivities.start'),
  startView: reject('LiveActivities.startView'),
  update: reject('LiveActivities.update'),
  updateView: reject('LiveActivities.updateView'),
  end: reject('LiveActivities.end'),
  pushToken: reject('LiveActivities.pushToken'),
  onPushToken: fail('LiveActivities.onPushToken'),
})
