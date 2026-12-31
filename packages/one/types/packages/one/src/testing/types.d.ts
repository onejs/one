export declare const testTargets: readonly ['headless', 'web', 'ios', 'macos', 'android', 'linux', 'windows'];
export type TestTarget = (typeof testTargets)[number];
export type OpenOptions = {
    path?: string;
    width?: number;
    height?: number;
    appearance?: 'light' | 'dark';
    storage?: Record<string, string>;
    fetch?: Record<string, {
        body?: string;
        status?: number;
        headers?: Record<string, string>;
    }>;
    clipboard?: string;
    confirm?: boolean;
    prompt?: string | null;
};
export type Selector = {
    testId: string;
} | {
    role: string;
    name?: string;
} | {
    text: string;
};
export type AccessibilityNode = {
    role: string;
    name: string;
    id?: string;
    parentId?: string;
};
export type Clock = {
    advance(ms: number): Promise<void>;
    settle(options?: {
        timeoutMs?: number;
    }): Promise<void>;
};
export type TraceCommit = {
    atMs: number;
    commitMs: number;
    operations: string[];
};
export type PerformanceResult = {
    fps: number;
    p95FrameMs: number;
    overRefreshPct: number;
    cpuPct: number;
    frames: number;
    refreshMs: number;
};
export type Locator = {
    tap(): Promise<void>;
    fill(text: string): Promise<void>;
    count(): Promise<number>;
    text(): Promise<string>;
};
export type TestPoint = {
    x: number;
    y: number;
} | {
    locator: Locator;
    x?: number;
    y?: number;
};
export type TouchStep = {
    phase: 'down' | 'move' | 'up' | 'cancel';
    atMs: number;
    point: TestPoint;
};
export type TestRect = {
    x: number;
    y: number;
    width: number;
    height: number;
};
export type NativeState = {
    route: string;
    keyboardFrame: TestRect | null;
    menu: {
        items: string[];
    } | null;
    element: {
        focused: boolean | null;
        selection: {
            start: number;
            end: number;
            rects: TestRect[];
        } | null;
        scrollOffset: {
            x: number;
            y: number;
        } | null;
    } | null;
};
export type TestEvent = {
    type: 'haptic';
    kind: 'selection' | 'impact' | 'notification';
} | {
    type: 'navigation';
    route: string;
};
export type TestApp = {
    clock: Clock;
    screenshot(name: string): Promise<string>;
    record(name: string, run: () => Promise<void>): Promise<string>;
    getByTestId(id: string): Locator;
    getByRole(role: string, options?: {
        name?: string;
    }): Locator;
    getByText(text: string): Locator;
    touch(steps: readonly TouchStep[]): Promise<void>;
    drag(from: TestPoint, to: TestPoint, options?: {
        durationMs?: number;
    }): Promise<void>;
    swipe(from: TestPoint, to: TestPoint, options?: {
        durationMs?: number;
    }): Promise<void>;
    longPress(point: TestPoint, options?: {
        durationMs?: number;
    }): Promise<void>;
    doubleTap(point: TestPoint, options?: {
        intervalMs?: number;
    }): Promise<void>;
    native(testId?: string): Promise<NativeState>;
    events(): Promise<readonly TestEvent[]>;
};
export type TouchSample = {
    pointerId: number;
    phase: TouchStep['phase'];
    atMs: number;
    x: number;
    y: number;
};
export type ListRowPresentation = {
    offset: number;
    opacity: number;
    clip: number;
    horizontal: boolean;
    clipping: boolean;
};
export type Interactions = {
    bounds(selector: Selector): TestRect | Promise<TestRect>;
    listRowPresentation?(selector: Selector): ListRowPresentation;
    touch(samples: readonly TouchSample[]): Promise<void>;
    native?(testId?: string): Promise<NativeState>;
    events?(): Promise<readonly TestEvent[]>;
};
export type Driver = {
    clock: Clock;
    accessibility(): AccessibilityNode[] | Promise<AccessibilityNode[]>;
    tap(selector: Selector): Promise<void>;
    fill(selector: Selector, text: string): Promise<void>;
    count(selector: Selector): Promise<number>;
    text(selector: Selector): Promise<string>;
    interactions?: Interactions;
    performance?(): Promise<PerformanceResult>;
    screenshot?(file: string): Promise<void>;
    record?(file: string): Promise<() => Promise<void>>;
    close(): Promise<void>;
};
export type TestCase = {
    name: string;
    run: () => void | Promise<void>;
    targets?: readonly TestTarget[];
};
export type Expectation = {
    toBe(expected: unknown): void;
    toEqual(expected: unknown): void;
    toExist(options?: {
        timeoutMs?: number;
    }): Promise<void>;
    toHaveCount(expected: number, options?: {
        timeoutMs?: number;
    }): Promise<void>;
    toHaveText(expected: string, options?: {
        timeoutMs?: number;
    }): Promise<void>;
};
