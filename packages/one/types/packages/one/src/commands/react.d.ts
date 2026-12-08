import { type CommandOptions } from "./runtime.js";
export declare const CommandWindow: import("react").Context<string>;
export declare function useCommand(id: string, run: () => unknown, options?: CommandOptions): void;
export declare function useCommandState(id: string | undefined, target?: Element | null): {
    id: string;
    label: string;
    role?: import("./definitions.js").CommandRole;
    shortcut?: import("./definitions.js").Shortcut;
    enabled: boolean;
    checked: boolean | undefined;
} | undefined;
export declare function useCommandAction(): (id: string, target?: Element | null) => boolean;
export declare function useCommandShortcut(id: string): string | undefined;
