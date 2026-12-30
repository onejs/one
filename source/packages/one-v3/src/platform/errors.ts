import type { OneErrorCode } from './errorCodes'

// what One's own APIs throw. failures an app acts on have a class of their own below.
export class OneError extends Error {
  readonly code: OneErrorCode

  constructor(code: OneErrorCode, message: string, options?: ErrorOptions) {
    super(message, options)
    this.name = 'OneError'
    this.code = code
  }
}

// each code narrows through an interface: react native's babel preset rejects declare fields
export class PurchaseConnectionError extends OneError {}
export interface PurchaseConnectionError {
  readonly code: 'E_PURCHASE_CONNECTION'
}
export class ProtectedStoreCancelledError extends OneError {}
export interface ProtectedStoreCancelledError {
  readonly code: 'E_PROTECTED_STORE_CANCELLED'
}
export class ProtectedStoreAuthenticationError extends OneError {}
export interface ProtectedStoreAuthenticationError {
  readonly code: 'E_PROTECTED_STORE_AUTH'
}
export class ProtectedStoreNotFoundError extends OneError {}
export interface ProtectedStoreNotFoundError {
  readonly code: 'E_PROTECTED_STORE_NOT_FOUND'
}
export class ProtectedStoreExistsError extends OneError {}
export interface ProtectedStoreExistsError {
  readonly code: 'E_PROTECTED_STORE_EXISTS'
}
export class LocalAuthenticationLockoutError extends OneError {}
export interface LocalAuthenticationLockoutError {
  readonly code: 'E_LOCAL_AUTH_LOCKOUT'
}
export class LocalAuthenticationNotEnrolledError extends OneError {}
export interface LocalAuthenticationNotEnrolledError {
  readonly code: 'E_LOCAL_AUTH_NOT_ENROLLED'
}
export class LocalAuthenticationPasscodeNotSetError extends OneError {}
export interface LocalAuthenticationPasscodeNotSetError {
  readonly code: 'E_LOCAL_AUTH_PASSCODE_NOT_SET'
}
export class FileNotFoundError extends OneError {}
export interface FileNotFoundError {
  readonly code: 'E_FILE_NOT_FOUND'
}
export class FileExistsError extends OneError {}
export interface FileExistsError {
  readonly code: 'E_FILE_EXISTS'
}
export class FilePermissionError extends OneError {}
export interface FilePermissionError {
  readonly code: 'E_FILE_PERMISSION'
}
export class LocationPermissionError extends OneError {}
export interface LocationPermissionError {
  readonly code: 'E_LOCATION_PERMISSION'
}
export class LocationUnavailableError extends OneError {}
export interface LocationUnavailableError {
  readonly code: 'E_LOCATION_UNAVAILABLE'
}
export class AudioPermissionError extends OneError {}
export interface AudioPermissionError {
  readonly code: 'E_AUDIO_PERMISSION'
}
export class AudioBusyError extends OneError {}
export interface AudioBusyError {
  readonly code: 'E_AUDIO_BUSY'
}
export class ContactsPermissionError extends OneError {}
export interface ContactsPermissionError {
  readonly code: 'E_CONTACTS_PERMISSION'
}
export class ContactsNotFoundError extends OneError {}
export interface ContactsNotFoundError {
  readonly code: 'E_CONTACTS_NOT_FOUND'
}
export class PhotoLibraryPermissionError extends OneError {}
export interface PhotoLibraryPermissionError {
  readonly code: 'E_PHOTO_LIBRARY_PERMISSION'
}
export class PhotoLibraryNotFoundError extends OneError {}
export interface PhotoLibraryNotFoundError {
  readonly code: 'E_PHOTO_LIBRARY_NOT_FOUND'
}
export class NotificationsPermissionError extends OneError {}
export interface NotificationsPermissionError {
  readonly code: 'E_NOTIFICATIONS_PERMISSION'
}
export class MotionPermissionError extends OneError {}
export interface MotionPermissionError {
  readonly code: 'E_MOTION_PERMISSION'
}
export class ImagePickerPermissionError extends OneError {}
export interface ImagePickerPermissionError {
  readonly code: 'E_IMAGE_PICKER_PERMISSION'
}
export class BrowserBlockedError extends OneError {}
export interface BrowserBlockedError {
  readonly code: 'E_BROWSER_BLOCKED'
}

const classes: Partial<Record<OneErrorCode, typeof OneError>> = {
  E_PURCHASE_CONNECTION: PurchaseConnectionError,
  E_PROTECTED_STORE_CANCELLED: ProtectedStoreCancelledError,
  E_PROTECTED_STORE_AUTH: ProtectedStoreAuthenticationError,
  E_PROTECTED_STORE_NOT_FOUND: ProtectedStoreNotFoundError,
  E_PROTECTED_STORE_EXISTS: ProtectedStoreExistsError,
  E_LOCAL_AUTH_LOCKOUT: LocalAuthenticationLockoutError,
  E_LOCAL_AUTH_NOT_ENROLLED: LocalAuthenticationNotEnrolledError,
  E_LOCAL_AUTH_PASSCODE_NOT_SET: LocalAuthenticationPasscodeNotSetError,
  E_FILE_NOT_FOUND: FileNotFoundError,
  E_FILE_EXISTS: FileExistsError,
  E_FILE_PERMISSION: FilePermissionError,
  E_LOCATION_PERMISSION: LocationPermissionError,
  E_LOCATION_UNAVAILABLE: LocationUnavailableError,
  E_AUDIO_PERMISSION: AudioPermissionError,
  E_AUDIO_BUSY: AudioBusyError,
  E_CONTACTS_PERMISSION: ContactsPermissionError,
  E_CONTACTS_NOT_FOUND: ContactsNotFoundError,
  E_PHOTO_LIBRARY_PERMISSION: PhotoLibraryPermissionError,
  E_PHOTO_LIBRARY_NOT_FOUND: PhotoLibraryNotFoundError,
  E_NOTIFICATIONS_PERMISSION: NotificationsPermissionError,
  E_MOTION_PERMISSION: MotionPermissionError,
  E_IMAGE_PICKER_PERMISSION: ImagePickerPermissionError,
  E_BROWSER_BLOCKED: BrowserBlockedError,
}

export function oneError(
  code: OneErrorCode,
  message: string,
  options?: ErrorOptions,
): OneError {
  return new (classes[code] ?? OneError)(code, message, options)
}

// native code sends its codes as text
const isOneErrorCode = (code: string): code is OneErrorCode => /^E(?:RR)?_/.test(code)

export function nativeOneError(
  code: string,
  message: string,
  options?: ErrorOptions,
): OneError {
  if (!isOneErrorCode(code)) throw new TypeError(`Unknown One error code: ${code}`)
  return oneError(code, message, options)
}
