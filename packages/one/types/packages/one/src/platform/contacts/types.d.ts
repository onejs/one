export type ContactsPermissionStatus = 'notDetermined' | 'restricted' | 'denied' | 'authorized' | 'limited';
export interface ContactPostalAddress {
    label: string;
    street: string;
    subLocality: string;
    city: string;
    subAdministrativeArea: string;
    state: string;
    postalCode: string;
    country: string;
    isoCountryCode: string;
}
export interface ContactPostalAddressInput {
    label?: string;
    street?: string;
    subLocality?: string;
    city?: string;
    subAdministrativeArea?: string;
    state?: string;
    postalCode?: string;
    country?: string;
    isoCountryCode?: string;
}
export interface ContactInfo {
    identifier: string;
    givenName: string;
    familyName: string;
    phoneNumbers: string[];
    emailAddresses: string[];
    postalAddresses: ContactPostalAddress[];
}
export interface ContactInput {
    givenName: string;
    familyName: string;
    phoneNumbers: string[];
    emailAddresses: string[];
    postalAddresses?: ContactPostalAddressInput[];
}
export interface ContactChanges {
    givenName?: string;
    familyName?: string;
    phoneNumbers?: string[];
    emailAddresses?: string[];
    postalAddresses?: ContactPostalAddressInput[];
}
