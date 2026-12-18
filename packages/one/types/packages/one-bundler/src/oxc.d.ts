import type { Comment, EcmaScriptModule, OxcError, ParserOptions, TransformOptions, TransformResult } from "../vendor/oxc/binding.js";
import type { VisitorObject } from "../vendor/oxc/generated/visit/visitor.js";
import type { Program } from "../vendor/oxc/types.js";
export type { Comment, DynamicImport, EcmaScriptModule, ErrorLabel, ExportExportName, ExportImportName, ExportLocalName, ImportName, OxcError, ParserOptions, Span, StaticExport, StaticExportEntry, StaticImport, StaticImportEntry, TransformOptions, TransformResult, ValueSpan, } from "../vendor/oxc/binding.js";
export type * from "../vendor/oxc/types.js";
export type { VisitorObject };
export { default as visitorKeys } from "../vendor/oxc/generated/visit/keys.js";
export declare class Visitor {
    #private;
    constructor(visitor: VisitorObject);
    visit(program: Program): void;
}
type Binding = {
    parseSync(filename: string, source: string, options?: ParserOptions): {
        program: string;
        module: EcmaScriptModule;
        comments: Comment[];
        errors: OxcError[];
    };
    transformSync(filename: string, source: string, options?: TransformOptions): TransformResult;
};
export type ParseResult = {
    readonly program: Program;
    module: EcmaScriptModule;
    comments: Comment[];
    errors: OxcError[];
};
export declare const oxcWasmPath: string;
export declare function getOxcModule(): WebAssembly.Module;
export declare function initializeOxc(module: WebAssembly.Module): void;
export declare function parseSync(filename: string, source: string, options?: ParserOptions): ParseResult;
export declare function transformSync(...args: Parameters<Binding['transformSync']>): TransformResult;
export declare function oxcErrorText(code: string, errors: readonly OxcError[]): string;
