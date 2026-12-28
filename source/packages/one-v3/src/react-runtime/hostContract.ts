export type HostProps = Readonly<Record<string, unknown>>

export type HostPreparation = Generator<'native' | void, void>

export type DetachedHostTree = {
  prepare(): HostPreparation
  isCurrent?(): boolean
  discard(): void
}

export interface MutationHost<Instance, Container, Context> {
  isContainer(input: unknown): input is Container
  getRootHostContext(container: Container): Context
  getChildHostContext(context: Context, type: string, container: Container): Context
  // the container an element lives in wherever it is rendered, such as a title's document head
  hoistContainer?(type: string, props: HostProps, context: Context): Container | null
  createInstance(
    type: string,
    props: HostProps,
    container: Container,
    context: Context,
  ): Instance
  createTextInstance(text: string, container: Container, context: Context): Instance
  prepareInitialInstance?(
    type: string,
    props: HostProps,
    container: Container,
    context: Context,
  ): Instance | null
  prepareDetachedTree?(
    instance: Instance,
    parent: Instance | null,
    kind: 'hidden' | 'transition' | 'speculative-list-row',
  ): DetachedHostTree | undefined
  isBindableText?(input: unknown): boolean
  commitBindableText?(instance: Instance, value: unknown): void
  disposeInstance?(instance: Instance): void
  shouldSetTextContent(type: string, props: HostProps): boolean
  resetTextContent(instance: Instance): void
  getPublicInstance(instance: Instance): unknown
  commitMount(instance: Instance, type: string, props: HostProps): void
  commitUpdate(
    instance: Instance,
    type: string,
    previous: HostProps,
    next: HostProps,
  ): void
  commitTextUpdate(instance: Instance, previous: string, next: string): void
  appendInitialChild(parent: Instance, instance: Instance): void
  appendChild(parent: Instance, instance: Instance): void
  insertBefore(parent: Instance, instance: Instance, before: Instance): void
  removeChild(parent: Instance, instance: Instance): void
  // every child React placed in parent, in order, once a commit leaves it none
  removeChildren(parent: Instance, children: readonly Instance[]): void
  appendChildToContainer(container: Container, instance: Instance): void
  insertInContainerBefore(
    container: Container,
    instance: Instance,
    before: Instance,
  ): void
  removeChildFromContainer(container: Container, instance: Instance): void
  mountPortalChild?(child: Instance, ancestors: Instance[], root: Container): void
  prepareForCommit(container: Container): unknown
  resetAfterCommit(container: Container): void
  hideInstance(instance: Instance): void
  unhideInstance(instance: Instance, props: HostProps): void
  hideTextInstance(instance: Instance): void
  unhideTextInstance(instance: Instance, text: string): void
}

export interface HydrationHost<Instance, Container, Context> {
  firstInContainer(container: Container): Instance | null
  firstChild(parent: Instance, hasChildren: boolean): Instance | null
  nextSibling(instance: Instance): Instance | null
  matchesElement(
    instance: Instance,
    type: string,
    context: Context,
    props: HostProps,
  ): boolean
  matchesText(instance: Instance, text: string | null): boolean
  hydrateElement(instance: Instance, props: HostProps): void
  recover(container: Container): void
}

export type Work = (timedOut: boolean) => Work | void

export interface RuntimeScheduler {
  schedule(work: Work): () => void
  // the app's code can take any time, so the clock is read after it. a renderer's own work shares a read.
  shouldYield(ranAppCode: boolean): boolean
}
