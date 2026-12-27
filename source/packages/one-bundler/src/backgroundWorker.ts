export function backgroundWorkerSource(specifier: string, name: string) {
  return `import { ${name} as calculate } from ${JSON.stringify(specifier)};
// a camera's frame processor: it takes the latest frame each time it is free, and its source drops the rest
async function processFrames(next) {
  for (;;) {
    let frame;
    try {
      frame = await next();
    } catch (error) {
      self.postMessage({ ok: false, error: String(error) });
      return;
    }
    if (!frame) return;
    try {
      const value = await calculate(frame);
      if (value !== undefined) self.postMessage({ ok: true, value });
    } catch (error) {
      self.postMessage({ ok: false, error: String(error) });
    }
  }
}
function videoFrames(read, width) {
  let canvas;
  let context;
  return async () => {
    for (;;) {
      const video = await read();
      if (!video) return;
      try {
        if (!video.displayWidth || !video.displayHeight) continue;
        const height = Math.max(1, Math.round((width * video.displayHeight) / video.displayWidth));
        if (canvas?.width !== width || canvas.height !== height) {
          canvas = new OffscreenCanvas(width, height);
          context = canvas.getContext('2d', { willReadFrequently: true });
        }
        context.drawImage(video, 0, 0, width, height);
        const { timestamp } = video;
        const { data } = context.getImageData(0, 0, width, height);
        return { width, height, format: 'RGBA', bytesPerRow: width * 4, data: new Uint8Array(data.buffer), timestamp };
      } finally {
        video.close();
      }
    }
  };
}
function streamFrames(readable) {
  const reader = readable.getReader();
  return async () => (await reader.read()).value;
}
// without a track processor the page sends a frame each time the worker asks for one
function postedFrames() {
  let take;
  self.onmessage = ({ data }) => take?.(data.frame);
  return () => new Promise((resolve) => {
    take = resolve;
    self.postMessage({ ready: true });
  });
}
self.onmessage = async ({ data: { id, args, frames, track, channel, posted, width } }) => {
  if (channel) return processFrames(() => __peachNextFrame(channel, width));
  if (track) frames = new MediaStreamTrackProcessor({ track, maxBufferSize: 1 }).readable;
  if (frames) return processFrames(videoFrames(streamFrames(frames), width));
  if (posted) return processFrames(videoFrames(postedFrames(), width));
  try {
    const value = await calculate(...args);
    self.postMessage({ id, ok: true, value });
  } catch (error) {
    self.postMessage({ id, ok: false, error: String(error) });
  }
};`
}

export const workerGlobals = new Set(
  `AbortController AbortSignal Array ArrayBuffer BigInt BigInt64Array BigUint64Array Boolean DataView Date Error
   EvalError Float16Array Float32Array Float64Array Infinity Int8Array Int16Array
   Int32Array Intl JSON Map Math NaN Number Object Promise Proxy RangeError
   ReferenceError Reflect RegExp Set String Symbol SyntaxError TextDecoder TextEncoder
   TypeError URIError URL URLSearchParams Uint8Array Uint8ClampedArray Uint16Array
   Uint32Array WeakMap WeakSet arguments atob btoa clearTimeout console crypto
   decodeURI decodeURIComponent fetch globalThis
   encodeURI encodeURIComponent isFinite isNaN parseFloat parseInt performance
   queueMicrotask setTimeout structuredClone undefined`.split(/\s+/),
)

export const backgroundClientSource = `const active = new Map();
export function call(key, args, createWorker) {
  let connection = active.get(key);
  if (!connection) {
    const worker = createWorker(key);
    const pending = new Map();
    const close = () => {
      active.delete(key);
      worker.terminate();
    };
    const fail = (error) => {
      close();
      for (const request of pending.values()) request.reject(error);
      pending.clear();
    };
    worker.onmessage = ({ data }) => {
      const request = pending.get(data.id);
      if (!request) return;
      pending.delete(data.id);
      if (!pending.size) close();
      if (data.ok) request.resolve(data.value);
      else request.reject(new Error(data.error));
    };
    worker.onerror = (event) => {
      event.preventDefault();
      fail(new Error(event.message || 'background worker failed to load'));
    };
    worker.addEventListener('messageerror', () => fail(new Error('background worker response could not be decoded')));
    connection = { worker, pending, close, next: 0 };
    active.set(key, connection);
  }
  const { worker, pending, close } = connection;
  const id = ++connection.next;
  return new Promise((resolve, reject) => {
    pending.set(id, { resolve, reject });
    try {
      worker.postMessage({ id, args });
    } catch (error) {
      pending.delete(id);
      if (!pending.size) close();
      reject(error);
    }
  });
}`
