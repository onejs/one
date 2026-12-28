import type { Driver, Expectation, OpenOptions, TestApp, TestCase, TestTarget } from "./types.js";
export type { Clock, Locator, NativeState, OpenOptions, TestApp, TestEvent, TestPoint, TestRect, TestTarget, TouchStep, } from "./types.js";
type TestSession = {
    tests: TestCase[];
    target?: TestTarget;
    open?: (options: OpenOptions) => Promise<Driver>;
    capture?: (name: string) => Promise<string>;
};
export declare function testSession(session?: TestSession): TestSession;
export declare function test(name: string, run: TestCase['run'], { targets }?: {
    targets?: readonly TestTarget[];
}): void;
export declare function open(options?: OpenOptions | string): Promise<TestApp>;
export declare function expect(actual: unknown): Expectation;
