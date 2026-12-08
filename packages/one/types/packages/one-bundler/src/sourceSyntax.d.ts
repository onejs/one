import { type CallExpression, type ImportDeclaration, type Node, type ObjectExpression } from "./oxc.js";
import { SourceEdits } from "./sourceEdits.js";
import type { LoadedModule } from "./types.js";
type Scope = {
    parent?: Scope;
    functionScope: boolean;
    bindings: Map<string, Binding>;
};
type Binding = {
    declaration: Node;
    scope: Scope;
    identifier: Node & {
        name: string;
    };
    redeclarations?: (Node & {
        name: string;
    })[];
    references: Node[];
    written: boolean;
};
export declare function forEachBinding(node: Node | null, visit: (node: Node & {
    name: string;
}) => void): void;
declare function syntaxFor(file: string, source: string, loader?: LoadedModule['loader']): {
    parsed: import("./oxc.js").ParseResult;
    program: import("./oxc.js").Program;
    top: Scope;
    calls: CallExpression[];
    objects: ObjectExpression[];
    imports: ImportDeclaration[];
    nodes: Node[];
    reads: (Node & {
        name: string;
    })[];
    writes: Set<Node>;
    typeOnly: WeakSet<Node>;
    parent: (node: Node) => Node | undefined;
    binding: (node: Node, name: string) => Binding | undefined;
    uid(base: string): string;
};
export type SourceSyntax = ReturnType<typeof syntaxFor>;
export declare function analyzeSource(module: LoadedModule, file: string, source: string): {
    parsed: import("./oxc.js").ParseResult;
    program: import("./oxc.js").Program;
    top: Scope;
    calls: CallExpression[];
    objects: ObjectExpression[];
    imports: ImportDeclaration[];
    nodes: Node[];
    reads: (Node & {
        name: string;
    })[];
    writes: Set<Node>;
    typeOnly: WeakSet<Node>;
    parent: (node: Node) => Node | undefined;
    binding: (node: Node, name: string) => Binding | undefined;
    uid(base: string): string;
};
export declare function importedName(node: Node): string | undefined;
export declare function prependModuleStatements(edit: SourceEdits, syntax: SourceSyntax, text: string): void;
export declare function replaceModuleSource(module: LoadedModule, contents: string, sourceMap: () => string | undefined): {
    contents: string;
    loader: import("./types.js").ModuleLoader;
    watchFiles: readonly string[] | undefined;
    watchDirectories: readonly string[] | undefined;
    readonly map: string | undefined;
};
export declare function applySourceEdits(module: LoadedModule, file: string, edit: SourceEdits): {
    contents: string;
    loader: import("./types.js").ModuleLoader;
    watchFiles: readonly string[] | undefined;
    watchDirectories: readonly string[] | undefined;
    readonly map: string | undefined;
};
export {};
