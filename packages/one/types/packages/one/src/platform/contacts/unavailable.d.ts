import { ContactsNotFoundError, ContactsPermissionError } from "../errors.js";
import type { ContactChanges, ContactInfo, ContactInput, ContactPostalAddress, ContactPostalAddressInput, ContactsPermissionStatus } from "./types.js";
export type { ContactChanges, ContactInfo, ContactInput, ContactPostalAddress, ContactPostalAddressInput, ContactsPermissionStatus, };
export declare const Contacts: Readonly<{
    PermissionError: typeof ContactsPermissionError;
    NotFoundError: typeof ContactsNotFoundError;
    getPermissionStatus: () => ContactsPermissionStatus;
    requestPermission: () => Promise<ContactsPermissionStatus>;
    pickContact: () => Promise<ContactInfo | undefined>;
    search: (_name: string, _limit?: number) => Promise<ContactInfo[]>;
    create: (_input: ContactInput) => Promise<string>;
    update: (_identifier: string, _changes: ContactChanges) => Promise<ContactInfo>;
    delete: (_identifier: string) => Promise<void>;
}>;
