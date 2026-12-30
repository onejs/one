import type { ContactInfo } from "./types.js";
export type * from "./unavailable.js";
export declare const Contacts: Readonly<{
    PermissionError: typeof import("../errors.js").ContactsPermissionError;
    NotFoundError: typeof import("../errors.js").ContactsNotFoundError;
    getPermissionStatus: () => import("./types.js").ContactsPermissionStatus;
    requestPermission: () => Promise<import("./types.js").ContactsPermissionStatus>;
    search: (_name: string, _limit?: number) => Promise<ContactInfo[]>;
    create: (_input: import("./types.js").ContactInput) => Promise<string>;
    update: (_identifier: string, _changes: import("./types.js").ContactChanges) => Promise<ContactInfo>;
    delete: (_identifier: string) => Promise<void>;
    pickContact: () => Promise<ContactInfo | undefined>;
}>;
