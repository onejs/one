export type ApplicationMigrationStatement = {
    sql: string;
    migrateIfColumnType?: {
        column: string;
        declaredType: string;
        table: string;
    };
    skipIfColumnExists?: {
        column: string;
        table: string;
    };
    skipIfColumnMissing?: {
        column: string;
        table: string;
    };
    skipIfTableMissing?: string;
};
export declare function withoutNotes(source: string): string;
export declare function parseApplicationMigrationStatement(source: string): ApplicationMigrationStatement;
export declare function statements(sql: string): Generator<string, void, unknown>;
export declare function changedColumn(sql: string): {
    table: string;
    main: boolean;
    column: string;
    drop: boolean;
} | undefined;
export declare function droppedTable(sql: string): {
    table: string;
    schema: string | undefined;
    operation: string | undefined;
    next: () => string | undefined;
} | null | undefined;
export declare function renamedTable(sql: string): string | undefined;
export declare function changesMain(sql: string, table: string): boolean;
export declare function requireBreakpoints(sql: string, guarded: boolean): void;
export declare function sqliteMigrationSql(sql: string): string;
