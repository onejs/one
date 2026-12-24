export interface AppIntentInvocation {
    executionId: string;
    identifier: string;
    text?: string;
    deadline: number;
}
export interface AppIntentContext {
    deadline: number;
    signal: AbortSignal;
}
export type AppIntentHandler = (text: string | null, context: AppIntentContext) => string | Promise<string>;
