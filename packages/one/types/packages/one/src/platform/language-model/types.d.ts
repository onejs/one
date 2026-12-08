export type LanguageModelAvailability = {
    available: true;
} | {
    available: false;
    reason: 'unsupported' | 'disabled' | 'model-not-ready' | 'unavailable';
};
export interface LanguageModelGenerateOptions {
    instructions?: string;
}
export interface LanguageModelApi {
    getAvailability(): Promise<LanguageModelAvailability>;
    generate(prompt: string, options?: LanguageModelGenerateOptions): Promise<string>;
}
