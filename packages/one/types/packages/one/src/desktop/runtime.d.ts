import type { CommandRole } from "../commands/definitions.js";
import type { DesktopDeclaration, OpenWindowOptions, WindowAppearance, WindowKind, WindowLevel, WindowMode, WindowParams, WindowRef, WindowSize, WindowSizeOptions, WindowState } from "./definitions.js";
type Outcome = 'closed' | 'prevented';
type CloseHandler = () => boolean | void | Promise<boolean | void>;
type AppEvent = 'reopen' | 'beforeQuit' | 'openURL';
type AppHandler = (url?: string) => boolean | void | Promise<boolean | void>;
export type OpenRequest = {
    id: string;
    kind: string;
    route: string;
    params: Readonly<Record<string, string>>;
    owner?: string;
    presentation?: OpenWindowOptions['presentation'];
};

export declare const DesktopWindow: import("react").Context<string>;
export declare function configureDesktop(declaration: DesktopDeclaration, platform?: 'macos' | 'linux'): void;
export declare function openWindow<K extends WindowKind>(kind: K, params?: WindowParams<K>, options?: OpenWindowOptions): Promise<WindowRef>;
export declare function windowOpened(id: string): Promise<void>;
export declare function useWindows(): readonly WindowRef[];
export declare function useDesktopWindowState(id: string): WindowState | undefined;
export declare function useDesktopWindowWidthAtLeast(id: string, breakpoint: number, enabled?: boolean): boolean | undefined;
export declare function useWindow(): {
    ref: WindowRef;
    state: WindowState;
    focus: () => Promise<'focused' | 'attention'>;
    close: () => Promise<Outcome>;
    setSize: (size: WindowSize, options?: WindowSizeOptions) => Promise<WindowSize>;
    setLevel: (level: WindowLevel) => void;
    setAppearance: (appearance: WindowAppearance) => void;
    setTitle: (title: string) => void;
    setSubtitle: (subtitle: string) => void;
    setMode(mode: WindowMode): Promise<WindowMode>;
    onCloseRequest(handler: CloseHandler): () => undefined;
};
export declare function useAppEvent(event: AppEvent, handler: AppHandler): void;
export declare function quitApp(): void;
export declare function useDesktopCapabilities(): {
    tray: boolean;
};
export {};
