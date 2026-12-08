import { createManifestRuntime, type AppRuntime, type RootProps } from "./routeRoot.js";
import type { CommandTable } from "../commands/definitions.js";
import type { seedInitialBackStack } from "./initialRoute.js";
import type { WebAppFlags } from "../../../one-bundler/src/projectOptions.js";
import type { ReactNode } from 'react';
export interface CreateAppProps extends Pick<RootProps, 'routes' | 'manifest' | 'routerRoot'> {
    cacheKey?: string;
    flags?: WebAppFlags;
    development?: boolean;
    commands?: () => Promise<{
        default: CommandTable;
    }>;
    getSetupPromise?: () => Promise<unknown>;
    loadRouteStyles?: (file: string, park?: boolean) => Promise<unknown> | undefined;
}
type ManifestAppProps = CreateAppProps & {
    manifest: NonNullable<CreateAppProps['manifest']>;
    seedBackStack?: typeof seedInitialBackStack;
};
export declare function mountManifestApp(options: ManifestAppProps, headless?: {
    path?: string;
}): Promise<void>;
export declare function mount<P extends CreateAppProps>(options: P, headless: {
    path?: string;
} | undefined, createRuntime: (props: P & RootProps, load: <T>(read: () => Promise<T>) => Promise<T>) => ReturnType<typeof createManifestRuntime> | AppRuntime, seedBackStack: typeof seedInitialBackStack | undefined): Promise<void>;
export declare function render(element: ReactNode): void;
export {};
