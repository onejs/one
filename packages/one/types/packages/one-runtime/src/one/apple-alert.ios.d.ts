export type AppleAlertResponse = readonly [
    id: string,
    value?: string | {
        login: string;
        password: string;
    }
];

export declare function presentAppleAlert(options: object, finish: (response: AppleAlertResponse) => void): boolean;
