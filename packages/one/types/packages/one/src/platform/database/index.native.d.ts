import { Database as SQLiteDatabase } from "./database.native.js";
export type Database = SQLiteDatabase;
export declare const Database: typeof SQLiteDatabase & {
    openKeyValue: (options: {
        name: string;
    }) => import("./keyValueValidate.js").DatabaseKeyValue;
};
