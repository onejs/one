import { type CreateAppProps } from "./webMount.js";
export { render, type CreateAppProps } from "./webMount.js";
export declare function mountWebApp(options: CreateAppProps, headless?: {
    path?: string;
}): Promise<void>;
