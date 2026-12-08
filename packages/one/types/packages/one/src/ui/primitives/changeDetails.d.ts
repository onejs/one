export type ChangeDetails<Reason extends string> = {
    reason: Reason;
    event: Event | undefined;
    cancel: () => void;
    readonly canceled: boolean;
};
export declare function changeDetails<Reason extends string>(reason: Reason, event?: Event): ChangeDetails<Reason>;
