export type CommandRole = 'undo' | 'redo' | 'cut' | 'copy' | 'paste' | 'pasteAndMatchStyle' | 'delete' | 'selectAll' | 'close' | 'minimize' | 'zoom' | 'toggleFullScreen' | 'bringAllToFront' | 'about' | 'settings' | 'hide' | 'hideOthers' | 'showAll' | 'quit';
export type Command = {
    label?: string;
    shortcut?: string;
    role?: CommandRole;
};
export type CommandTable = Readonly<Record<string, Command>>;
export type MenuItem = string | {
    readonly label: string;
    readonly items: readonly MenuItem[];
};
export type MenuDeclaration = readonly {
    label: string;
    items: readonly MenuItem[];
}[];
export declare function defineCommands<const T extends CommandTable>(commands: T): T;
export declare function defineMenu<const T extends MenuDeclaration>(menu: T): T;
export declare const roles: {
    undo: {
        label: string;
        shortcut: string;
    };
    redo: {
        label: string;
        shortcut: string;
    };
    cut: {
        label: string;
        shortcut: string;
    };
    copy: {
        label: string;
        shortcut: string;
    };
    paste: {
        label: string;
        shortcut: string;
    };
    pasteAndMatchStyle: {
        label: string;
        shortcut: string;
    };
    delete: {
        label: string;
    };
    selectAll: {
        label: string;
        shortcut: string;
    };
    close: {
        label: string;
        shortcut: string;
    };
    minimize: {
        label: string;
        shortcut: string;
    };
    zoom: {
        label: string;
    };
    toggleFullScreen: {
        label: string;
        shortcut: string;
    };
    bringAllToFront: {
        label: string;
    };
    about: {
        label: string;
    };
    settings: {
        label: string;
        shortcut: string;
    };
    hide: {
        label: string;
        shortcut: string;
    };
    hideOthers: {
        label: string;
        shortcut: string;
    };
    showAll: {
        label: string;
    };
    quit: {
        label: string;
        shortcut: string;
    };
};
export declare const standardMenus: Record<string, readonly CommandRole[]>;
export type Shortcut = {
    key: string;
    modifiers: number;
};
export declare function appleKeyboard(): boolean;
export declare function shortcutLabel({ key, modifiers }: Shortcut): string;
export declare function shortcutText({ key, modifiers }: Shortcut, apple: boolean): string;
export declare function parseShortcut(spec: string, appleKeys: boolean): Shortcut;
