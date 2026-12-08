import e from"./world-particles.wasm?url";function m(){return WebAssembly.compileStreaming(fetch(e))}export{m as load};
