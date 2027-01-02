import { type AppleAlertResponse } from "../../../one-runtime/src/one/apple-alert.ios.js";
export type AlertAction = {
    id: string;
    label: string;
    role?: 'cancel' | 'destructive';
    preferred?: boolean;
};
export type AlertInput = {
    kind: 'plain-text' | 'secure-text' | 'login-password';
    initialValue?: string;
    keyboardType?: string;
};
export type AlertOptions = {
    title: string;
    message?: string;
    actions?: readonly AlertAction[];
    input?: AlertInput;
};
export declare function presentAlert({ title, message, actions, input, }: AlertOptions): Promise<AppleAlertResponse>;
