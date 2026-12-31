// the simulator's compositor and the phone's host build an app's pipelines in parallel themselves.
export const pipelinesInFlight = () => 8

export function compilePipelinesInWorkers(_device: GPUDevice) {}
