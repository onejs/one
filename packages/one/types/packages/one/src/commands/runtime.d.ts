import { type CommandRole, type CommandTable, type MenuDeclaration, type Shortcut } from "./definitions.js";
type FocusTarget = {
    readonly parentElement: FocusTarget | null;
};
type Scope = 'window' | 'app' | {
    readonly current: object | null;
};
export type CommandOptions = {
    scope?: Scope;
    enabled?: boolean;
    checked?: boolean;
};
type CommandState = {
    id: string;
    label: string;
    role?: CommandRole;
    shortcut?: Shortcut;
    enabled: boolean;
    checked?: boolean;
};
type Handler = CommandOptions & {
    run(): unknown;
};
type RoleHandler = (role: CommandRole, perform: boolean, target?: FocusTarget | null) => boolean;
type Listener = () => void;

export declare const readCommandRevision: () => number;
export declare function subscribeCommands(listener: Listener): () => undefined;
export declare function commandsChanged(structure?: boolean): void;
export declare function attachCommandFocus(id: string, root: {
    readonly activeElement: FocusTarget | null;
    subscribeFocus(listener: Listener): () => void;
}): () => void;
export declare function setCommandHandler(id: string, token: object, window: string, handler: Handler): void;
export declare function removeCommandHandler(id: string, token: object): void;
export declare function readCommand(id: string, window: string, target?: FocusTarget | null): {
    id: string;
    label: string;
    role?: CommandRole;
    shortcut?: Shortcut;
    enabled: boolean;
    checked: boolean | undefined;
} | undefined;
export declare const readShortcutText: (shortcut: Shortcut) => string;
export declare function runCommand(id: string, window: string, target?: FocusTarget | null): boolean;
export declare function configureCommands(commands: CommandTable, menu: MenuDeclaration, appleKeys: boolean, windowMenus?: Readonly<Record<string, MenuDeclaration>>): void;
export declare function runShortcut(key: string, modifiers: number): boolean;
export declare function installNativeCommands(platform: 'ios' | 'macos' | 'android' | 'linux' | 'windows'): void;
export declare function configureWebCommands(commands: CommandTable, readFocus: () => FocusTarget | null, appleKeys: boolean, roles: RoleHandler): () => void;
export {};
