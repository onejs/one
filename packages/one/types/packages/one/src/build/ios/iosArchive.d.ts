export declare function appleToolchainInfo(sdk: 'iphoneos' | 'macosx'): {
    DTPlatformName: "iphoneos" | "macosx";
    DTPlatformVersion: string;
    DTPlatformBuild: string;
    DTSDKName: string;
    DTSDKBuild: string;
    DTXcode: string;
    DTXcodeBuild: string;
    DTCompiler: string;
    BuildMachineOSBuild: string;
};
export declare function assertIOSStoreReady(app: string): void;
export declare function archiveIOSApp(root: string, source: string, output: string, build: string, requestedTeam?: string): Promise<string>;
export declare function archiveBuiltIOSApp(source: string, output: string, build: string, team: string): string;
