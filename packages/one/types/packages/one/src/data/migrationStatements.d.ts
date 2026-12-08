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
export declare function parseApplicationMigrationStatement(source: string): ApplicationMigrationStatement;
export declare function changedColumn(sql: string): {
    table: string;
    column: string;
    drop: boolean;
} | undefined;
export declare function droppedTable(sql: string): string | undefined;
export declare function sqliteMigrationSql(sql: string): string;
