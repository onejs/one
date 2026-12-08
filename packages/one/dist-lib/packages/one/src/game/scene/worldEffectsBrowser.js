import e from"./world-effects.wasm?url";function m(){return WebAssembly.compileStreaming(fetch(e))}export{m as load};
