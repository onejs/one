import type { DataSchema } from "./schema.js";
export declare const typeName: {
    string: string;
    integer: string;
    number: string;
    boolean: string;
    json: string;
    timestamp: string;
};
export declare function identifier(name: string): string;
type TableSnapshot = {
    name: string;
    columns: Record<string, {
        name: string;
        definition: string;
        additive: boolean;
    }>;
    primaryKey: readonly string[];
    indexes: Record<string, string>;
};
export type SchemaSnapshot = {
    version: 1;
    tables: Record<string, TableSnapshot>;
};
export declare function snapshot(schema: DataSchema): SchemaSnapshot;
export declare function localSnapshot(schema: DataSchema): SchemaSnapshot;
export declare function createTable(table: TableSnapshot, name?: string, ifNotExists?: boolean): string;
export declare function diffSchema(before: SchemaSnapshot, after: SchemaSnapshot): string[];
export {};
