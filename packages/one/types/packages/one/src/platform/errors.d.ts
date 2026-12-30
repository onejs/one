import type { OneErrorCode } from "./errorCodes.js";
export declare class OneError extends Error {
    readonly code: OneErrorCode;
    constructor(code: OneErrorCode, message: string, options?: ErrorOptions);
}
export declare class PurchaseConnectionError extends OneError {
}
export interface PurchaseConnectionError {
    readonly code: 'E_PURCHASE_CONNECTION';
}
export declare class ProtectedStoreCancelledError extends OneError {
}
export interface ProtectedStoreCancelledError {
    readonly code: 'E_PROTECTED_STORE_CANCELLED';
}
export declare class ProtectedStoreAuthenticationError extends OneError {
}
export interface ProtectedStoreAuthenticationError {
    readonly code: 'E_PROTECTED_STORE_AUTH';
}
export declare class ProtectedStoreNotFoundError extends OneError {
}
export interface ProtectedStoreNotFoundError {
    readonly code: 'E_PROTECTED_STORE_NOT_FOUND';
}
export declare class ProtectedStoreExistsError extends OneError {
}
export interface ProtectedStoreExistsError {
    readonly code: 'E_PROTECTED_STORE_EXISTS';
}
export declare class LocalAuthenticationLockoutError extends OneError {
}
export interface LocalAuthenticationLockoutError {
    readonly code: 'E_LOCAL_AUTH_LOCKOUT';
}
export declare class LocalAuthenticationNotEnrolledError extends OneError {
}
export interface LocalAuthenticationNotEnrolledError {
    readonly code: 'E_LOCAL_AUTH_NOT_ENROLLED';
}
export declare class LocalAuthenticationPasscodeNotSetError extends OneError {
}
export interface LocalAuthenticationPasscodeNotSetError {
    readonly code: 'E_LOCAL_AUTH_PASSCODE_NOT_SET';
}
export declare class FileNotFoundError extends OneError {
}
export interface FileNotFoundError {
    readonly code: 'E_FILE_NOT_FOUND';
}
export declare class FileExistsError extends OneError {
}
export interface FileExistsError {
    readonly code: 'E_FILE_EXISTS';
}
export declare class FilePermissionError extends OneError {
}
export interface FilePermissionError {
    readonly code: 'E_FILE_PERMISSION';
}
export declare class LocationPermissionError extends OneError {
}
export interface LocationPermissionError {
    readonly code: 'E_LOCATION_PERMISSION';
}
export declare class LocationUnavailableError extends OneError {
}
export interface LocationUnavailableError {
    readonly code: 'E_LOCATION_UNAVAILABLE';
}
export declare class AudioPermissionError extends OneError {
}
export interface AudioPermissionError {
    readonly code: 'E_AUDIO_PERMISSION';
}
export declare class AudioBusyError extends OneError {
}
export interface AudioBusyError {
    readonly code: 'E_AUDIO_BUSY';
}
export declare class ContactsPermissionError extends OneError {
}
export interface ContactsPermissionError {
    readonly code: 'E_CONTACTS_PERMISSION';
}
export declare class ContactsNotFoundError extends OneError {
}
export interface ContactsNotFoundError {
    readonly code: 'E_CONTACTS_NOT_FOUND';
}
export declare class PhotoLibraryPermissionError extends OneError {
}
export interface PhotoLibraryPermissionError {
    readonly code: 'E_PHOTO_LIBRARY_PERMISSION';
}
export declare class PhotoLibraryNotFoundError extends OneError {
}
export interface PhotoLibraryNotFoundError {
    readonly code: 'E_PHOTO_LIBRARY_NOT_FOUND';
}
export declare class NotificationsPermissionError extends OneError {
}
export interface NotificationsPermissionError {
    readonly code: 'E_NOTIFICATIONS_PERMISSION';
}
export declare class MotionPermissionError extends OneError {
}
export interface MotionPermissionError {
    readonly code: 'E_MOTION_PERMISSION';
}
export declare class ImagePickerPermissionError extends OneError {
}
export interface ImagePickerPermissionError {
    readonly code: 'E_IMAGE_PICKER_PERMISSION';
}
export declare class BrowserBlockedError extends OneError {
}
export interface BrowserBlockedError {
    readonly code: 'E_BROWSER_BLOCKED';
}
export declare function oneError(code: OneErrorCode, message: string, options?: ErrorOptions): OneError;
export declare function nativeOneError(code: string, message: string, options?: ErrorOptions): OneError;
