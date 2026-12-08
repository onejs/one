import e from"./world-environment.wasm?url";function m(){return WebAssembly.compileStreaming(fetch(e))}export{m as load};
