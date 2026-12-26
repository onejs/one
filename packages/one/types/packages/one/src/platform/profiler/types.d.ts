import type { ComponentType } from 'react';
export type OneProfilerOverlayPosition = 'top-right' | 'top-left' | 'bottom-right' | 'bottom-left';
export type OneProfilerInteractions = 'auto' | 'explicit' | 'off';
export type OneInteractionTargetProps = {
    'data-one-id'?: string;
    'data-one-ignore'?: boolean | 'true' | 'false';
};
export type OneProfilerStartOptions = {
    interactions?: OneProfilerInteractions;
    durationMs?: number;
    sampleJs?: boolean;
    react?: boolean;
    telemetry?: boolean;
    outputDir?: string;
    prefix?: string;
};
export type OneProfilerOverlayOptions = {
    position?: OneProfilerOverlayPosition;
    expanded?: boolean;
};
export type OneProfilerOverlayProps = OneProfilerOverlayOptions & {
    enabled?: boolean;
};
export type OneProfilerPhases = {
    jsTaskMs: number;
    reactCommitMs: number;
    mountMs: number;
    layoutMs: number;
    cssMs: number;
    textMs: number;
    markdownMs: number;
    imageMs: number;
    caCommitMs: number;
    tableMs: number;
    scrollMs: number;
    inputMs: number;
    drawingMs: number;
    otherMs: number;
};
export type OneProfilerJsTier = 'aot' | 'interpreter' | 'baseline' | 'dfg' | 'ftl' | 'host' | 'native' | 'regexp' | 'wasm' | 'unknown';
export type OneProfilerJsTiers = {
    aot: number;
    interpreter: number;
    interpreterBuiltin: number;
    jit: number;
    host: number;
    native: number;
    regexp: number;
    wasm: number;
    unknown: number;
};
export type OneProfilerFunctionEntry = {
    name: string;
    url: string;
    line: number;
    column: number;
    tier?: OneProfilerJsTier;
    builtin?: boolean;
    selfMs: number;
    totalMs: number;
    selfSamples: number;
    totalSamples: number;
    selfPct: number;
};
export type OneProfilerTelemetryFunctionEntry = {
    name: string;
    url: string;
    line: number;
    column: number;
    samples: number;
    selfSamples?: number;
    tier?: OneProfilerJsTier;
    builtin?: boolean;
};
export type OneProfilerReactComponentEntry = {
    name: string;
    commits: number;
    renders: number;
    totalMs: number;
    maxMs: number;
};
type OneProfilerNativeEntry = {
    name: string;
    samples: number;
};
export type OneProfilerStall = {
    startWallMs?: number;
    durationMs: number;
    phase: string;
    phases: OneProfilerPhases;
    route: string;
    idle: boolean;
    nativeStack: string[];
    mainCpuShare?: number;
    jsSamples?: number;
    topJsFunctions?: OneProfilerTelemetryFunctionEntry[];
};
export type OneProfilerBridgeCall = {
    wallMs?: number;
    op: string;
    bytes: number;
    durationMs: number;
    route: string;
    idle: boolean;
    nativeStack: string[];
};
export type OneProfilerInteraction = {
    idle: boolean;
    touching: boolean;
    scrolling: boolean;
    sinceInputMs: number | null;
};
export type OneProfilerStateBudget = {
    seconds: number;
    busyMsPerSec: number;
    droppedFrames: number;
    commitsPerSec: number;
};
export type OneProfilerBudgetAlarmKind = 'idleBurn' | 'bridgePayload' | 'renderStorm' | 'swiftUIHostBloat';
export type OneProfilerBudgetAlarm = {
    kind: OneProfilerBudgetAlarmKind;
    title: string;
    detail: string;
};
export type OneProfilerBudget = {
    idle: OneProfilerStateBudget;
    interaction: OneProfilerStateBudget;
    alarms: OneProfilerBudgetAlarm[];
};
export type OnePerfSpanKind = 'scroll' | 'navigate' | 'tap' | 'type' | 'sheet' | 'idle';
export type OnePerfSpanTargetSource = 'data-one-id' | 'id' | 'testID' | 'route';
export type OnePerfSpan = {
    kind: OnePerfSpanKind;
    route: string;
    target?: string;
    targetSource?: OnePerfSpanTargetSource;
    startWallMs: number;
    durationMs: number;
    frames: number;
    fps: number;
    droppedFrames: number;
    longestFrameMs: number;
    mainThreadBusyMs: number;
    phases: OneProfilerPhases;
    worstStall: (Pick<OneProfilerStall, 'durationMs' | 'phase'> & Partial<OneProfilerStall>) | null;
};
export type OneProfilerStallFields = {
    turnsOver4ms: number;
    turnsOver8ms: number;
    turnsOver16ms: number;
    otherCauses: {
        cause: string;
        ms: number;
        turns: number;
        nativeStack: string[];
    }[];
    worstStall: OneProfilerStall | null;
    slowBridgeCalls: OneProfilerBridgeCall[];
    slowBridgeTotal: number;
    budget: OneProfilerBudget;
};
export type OneProfileReport = OneProfilerStallFields & {
    spans: OnePerfSpan[];
    schema: number;
    bundleId: string;
    build: string;
    executableUUID: string;
    route: string;
    startWallMs: number;
    durationMs: number;
    frames: number;
    droppedFrames: number;
    fps: number;
    longestFrameMs: number;
    mainThreadBusyMs: number;
    mainThreadBusyPct: number;
    jsMs: number;
    nativeMs: number;
    phases: OneProfilerPhases;
    jsSamples: number;
    jsTiers?: OneProfilerJsTiers;
    topJsFunctions: OneProfilerFunctionEntry[];
    topJsCallers?: OneProfilerFunctionEntry[];
    topInterpretedJsFunctions?: OneProfilerFunctionEntry[];
    reactCommits: number;
    topReactComponents: OneProfilerReactComponentEntry[];
    nativeSamples: number;
    topNativeSelf: OneProfilerNativeEntry[];
    topNativeInclusive: OneProfilerNativeEntry[];
    topNativeStacks: OneProfilerNativeEntry[];
    files: {
        cpuprofile: string;
        trace: string;
        summary: string;
    };
};
export type OneProfilerSnapshot = {
    active: boolean;
    overlayVisible: boolean;
    fps: number;
    droppedFrames: number;
    mainThreadBusyMs: number;
    mainThreadBusyPct: number;
    jsMs: number;
    nativeMs: number;
    phases: OneProfilerPhases;
    topOffender: string;
    route: string;
    topReactComponents: OneProfilerReactComponentEntry[];
    interaction: OneProfilerInteraction;
    budget: OneProfilerBudget;
    lastSpan: OnePerfSpan | null;
};
type DeviceConditions = {
    thermalState: 'nominal' | 'fair' | 'serious' | 'critical' | 'unknown';
    isLowPowerModeEnabled: boolean;
};
export type OneProfilerTelemetrySnapshot = Pick<OneProfileReport, 'executableUUID' | 'route' | 'startWallMs' | 'durationMs' | 'fps' | 'droppedFrames' | 'longestFrameMs' | 'jsMs' | 'nativeMs' | 'phases' | 'jsSamples' | 'jsTiers' | 'reactCommits' | 'topReactComponents' | 'nativeSamples' | 'topNativeSelf' | 'topNativeInclusive' | 'topNativeStacks' | 'spans'> & OneProfilerStallFields & {
    stalledTurns: number;
    longestTurnMs: number;
    interaction: OneProfilerInteraction;
    deviceConditions?: DeviceConditions & {
        changes: (DeviceConditions & {
            offsetMs: number;
        })[];
    };
    topJsFunctions: OneProfilerTelemetryFunctionEntry[];
    topInterpretedJsFunctions?: OneProfilerTelemetryFunctionEntry[];
};
export type OneProfilerApi = {
    start(options?: OneProfilerStartOptions): boolean;
    stop(options?: Pick<OneProfilerStartOptions, 'outputDir' | 'prefix'>): OneProfileReport | null;
    isActive(): boolean;
    snapshot(): OneProfilerSnapshot;
    takeTelemetrySnapshot(): Promise<OneProfilerTelemetrySnapshot | null>;
    showOverlay(options?: OneProfilerOverlayOptions): boolean;
    hideOverlay(): boolean;
    toggleOverlay(options?: OneProfilerOverlayOptions): boolean;
    Overlay: ComponentType<OneProfilerOverlayProps>;
};
export {};
