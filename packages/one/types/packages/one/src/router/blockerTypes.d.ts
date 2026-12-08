export type BlockerState = 'unblocked' | 'blocked' | 'proceeding';
export interface NavigationTransition {
    currentLocation: string;
    nextLocation: string;
    historyAction: 'push' | 'pop' | 'replace';
}
export type BlockerFunction = (transition: NavigationTransition) => boolean;
export type Blocker = {
    state: 'unblocked';
    location?: undefined;
    reset?: undefined;
    proceed?: undefined;
} | {
    state: 'blocked';
    location: string;
    reset(): void;
    proceed(): void;
} | {
    state: 'proceeding';
    location: string;
    reset?: undefined;
    proceed?: undefined;
};
export type TransitionBlocker = (transition: NavigationTransition, proceed: () => Promise<void>) => boolean;
