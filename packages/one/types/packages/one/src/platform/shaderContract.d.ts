export type ShaderUniform = number | readonly [number, number] | readonly [number, number, number] | readonly [number, number, number, number];
export type ShaderValue = {
    get(): ShaderUniform;
    subscribe(listener: () => void): () => void;
};
export type ShaderUniforms = Readonly<Record<string, ShaderUniform | ShaderValue>>;
export declare function reactive(value: unknown): value is ShaderValue;
export type ShaderSampling = 'none' | 'backdrop' | 'content';
export type ShaderLiveContent = boolean | 'external';
export declare function shaderProgram(source: string, uniforms: ShaderUniforms | undefined, sampling: ShaderSampling, liveContent?: ShaderLiveContent): {
    wgsl: string;
    data: Float32Array<ArrayBuffer>;
    fields: {
        name: string;
        type: string;
        read: () => ShaderUniform;
        input: ShaderValue | ShaderUniform;
        components: number;
        offset: number;
    }[];
    sample(): void;
    subscribe(invalidate: () => void): () => void;
};
