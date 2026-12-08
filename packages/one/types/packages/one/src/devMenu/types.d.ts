import type { RenderHook, RenderTrigger } from "../react-runtime/renderDiagnostics.js";
export type DevFeedbackRect = {
    x: number;
    y: number;
    width: number;
    height: number;
};
export type DevFeedbackElement = {
    tag: string;
    text?: string;
    label?: string;
    id?: string;
    testId?: string;
    components: string[];
    bounds: DevFeedbackRect;
};
export type DevRenderSummary = {
    name: string;
    hook: RenderHook | null;
    trigger: RenderTrigger;
    kind: 'sync' | 'slow';
    duringInteraction: boolean;
    count: number;
    maxMs: number;
};
export type DevFeedbackReport = {
    schema: 1;
    id: string;
    createdAt: string;
    message: string;
    dictated: boolean;
    route: string;
    marks: {
        points: [number, number][];
    }[];
    elements: DevFeedbackElement[];
    errors: {
        message: string;
        at: string;
    }[];
    renders?: DevRenderSummary[];
    device: {
        platform: string;
        width: number;
        height: number;
        scale: number;
        colorScheme: 'light' | 'dark';
    };
    app: {
        id: string | null;
        version: string | null;
        build: string | null;
    };
    screenshot: {
        width: number;
        height: number;
    } | null;
};
export type DevFeedbackSubmission = {
    report: DevFeedbackReport;
    screenshot: Uint8Array | null;
};
export type DevMenuOptions = {
    enabled?: boolean;
    submitFeedback?: (submission: DevFeedbackSubmission) => Promise<void>;
};
